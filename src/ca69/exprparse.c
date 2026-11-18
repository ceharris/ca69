#include "ca69/exprparse.h"

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "common/diag.h"
#include "common/mem.h"
#include "common/strbuf.h"
#include "version.h"

static Expr *parse_not(ExprParser *p);

static const Token *cur(ExprParser *p)
{
    return &p->in->cur;
}

static void advance(ExprParser *p)
{
    tokreader_advance(p->in);
}

/* Report "expected X, found Y" at the current token, unless it is invalid. */
static void expected(ExprParser *p, const char *what)
{
    const Token *t = cur(p);
    if (t->kind == TOK_INVALID)
        return; /* already reported by the scanner */
    StrBuf sb = STRBUF_INIT;
    token_describe(&sb, p->pool, t);
    diag_error(&t->pos, "expected %s, found %s", what, sb_cstr(&sb));
    sb_free(&sb);
}

static bool expect(ExprParser *p, TokenKind kind)
{
    if (cur(p)->kind == kind) {
        advance(p);
        return true;
    }
    expected(p, token_kind_name(kind));
    return false;
}

static bool ieq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        int ca = (*a >= 'A' && *a <= 'Z') ? *a - 'A' + 'a' : *a;
        int cb = (*b >= 'A' && *b <= 'Z') ? *b - 'A' + 'a' : *b;
        if (ca != cb)
            return false;
    }
    return *a == *b;
}

static Expr *symbol_node(ExprParser *p, const SymRefSyntax *ref, SrcPos pos)
{
    uint32_t sym = p->ref_symbol ? p->ref_symbol(p->ctx, ref, &pos) : 0;
    if (sym == 0) {
        if (!p->ref_symbol)
            diag_error(&pos, "symbols are not allowed here");
        return NULL;
    }
    return expr_symbol(pos, sym);
}

bool expr_parse_name(ExprParser *p, SymRefSyntax *ref)
{
    memset(ref, 0, sizeof *ref);
    if (cur(p)->kind == TOK_LOCAL_IDENT) {
        ref->kind = SYMREF_CHEAP_LOCAL;
        ref->nparts = 1;
        ref->parts[0] = cur(p)->str;
        advance(p);
        return true;
    }
    ref->kind = SYMREF_NAME;
    if (cur(p)->kind == TOK_DCOLON) {
        ref->rooted = true;
        advance(p);
    }
    for (;;) {
        if (cur(p)->kind != TOK_IDENT) {
            expected(p, ref->nparts || ref->rooted ? "identifier" : "symbol name");
            return false;
        }
        if (ref->nparts == SYMREF_MAX_PARTS) {
            diag_error(&cur(p)->pos, "too many scope levels in symbol name");
            return false;
        }
        ref->parts[ref->nparts++] = cur(p)->str;
        advance(p);
        if (cur(p)->kind != TOK_DCOLON)
            return true;
        advance(p);
    }
}

/* name, scope::name, ::name (the current token is TOK_IDENT or TOK_DCOLON) */
static Expr *parse_name(ExprParser *p)
{
    SymRefSyntax ref;
    SrcPos pos = cur(p)->pos;
    if (!expr_parse_name(p, &ref))
        return NULL;
    return symbol_node(p, &ref, pos);
}

/* :+ :++ :- :-- (the current token is TOK_COLON) */
static Expr *parse_unnamed_ref(ExprParser *p)
{
    SymRefSyntax ref = { 0 };
    ref.kind = SYMREF_UNNAMED;
    SrcPos pos = cur(p)->pos;
    advance(p);

    TokenKind sign = cur(p)->kind;
    if ((sign != TOK_PLUS && sign != TOK_MINUS) || cur(p)->space_before) {
        diag_error(&pos, "expected '+' or '-' immediately after ':' in an unnamed label reference");
        return NULL;
    }
    int count = 0;
    while (cur(p)->kind == sign && !cur(p)->space_before) {
        count++;
        advance(p);
    }
    ref.unnamed = sign == TOK_PLUS ? count : -count;
    return symbol_node(p, &ref, pos);
}

typedef struct FuncInfo {
    const char *name;
    ExprOp op;
    int nargs;
} FuncInfo;

static const FuncInfo functions[] = {
    { ".lobyte", OP_LOBYTE, 1 },     { ".hibyte", OP_HIBYTE, 1 },
    { ".bankbyte", OP_BANKBYTE, 1 }, { ".loword", OP_LOWORD, 1 },
    { ".hiword", OP_HIWORD, 1 },     { ".min", OP_MIN, 2 },
    { ".max", OP_MAX, 2 },
};

/* .strlen("text"): a constant. */
static Expr *parse_strlen(ExprParser *p, SrcPos pos)
{
    if (!expect(p, TOK_LPAREN))
        return NULL;
    if (cur(p)->kind != TOK_STRING) {
        expected(p, "string");
        return NULL;
    }
    int32_t len = (int32_t)strpool_len(p->pool, cur(p)->str);
    advance(p);
    if (!expect(p, TOK_RPAREN))
        return NULL;
    return expr_const(pos, len);
}

/* .defined(name) or .def(name): a constant 0 or 1. */
static Expr *parse_defined(ExprParser *p, SrcPos pos,
                           bool (*test)(void *ctx, const SymRefSyntax *ref, const SrcPos *pos))
{
    if (!expect(p, TOK_LPAREN))
        return NULL;
    SrcPos at = cur(p)->pos;
    SymRefSyntax ref;
    if (!expr_parse_name(p, &ref) || !expect(p, TOK_RPAREN))
        return NULL;
    if (!test) {
        diag_error(&pos, "symbols are not allowed here");
        return NULL;
    }
    return expr_const(pos, test(p->ctx, &ref, &at) ? 1 : 0);
}

/* .definedmacro(name): a constant 0 or 1. */
static Expr *parse_definedmacro(ExprParser *p, SrcPos pos)
{
    if (!expect(p, TOK_LPAREN))
        return NULL;
    if (cur(p)->kind != TOK_IDENT) {
        expected(p, "the name of a macro");
        return NULL;
    }
    StrId name = cur(p)->str;
    advance(p);
    if (!expect(p, TOK_RPAREN))
        return NULL;
    return expr_const(pos, p->is_macro && p->is_macro(p->ctx, name) ? 1 : 0);
}

/* .sizeof(scope): the scope's size, a hidden constant. */
static Expr *parse_sizeof(ExprParser *p, SrcPos pos)
{
    if (!expect(p, TOK_LPAREN))
        return NULL;
    SrcPos at = cur(p)->pos;
    SymRefSyntax ref;
    if (!expr_parse_name(p, &ref) || !expect(p, TOK_RPAREN))
        return NULL;
    if (!p->size_of) {
        diag_error(&pos, "symbols are not allowed here");
        return NULL;
    }
    uint32_t sym = p->size_of(p->ctx, &ref, &at);
    return sym ? expr_symbol(pos, sym) : NULL;
}

/* .addrsize(name): a constant 0, 1 or 2. */
static Expr *parse_addrsize(ExprParser *p, SrcPos pos)
{
    if (!expect(p, TOK_LPAREN))
        return NULL;
    SrcPos at = cur(p)->pos;
    SymRefSyntax ref;
    if (!expr_parse_name(p, &ref) || !expect(p, TOK_RPAREN))
        return NULL;
    if (!p->addr_size) {
        diag_error(&pos, "symbols are not allowed here");
        return NULL;
    }
    int size = p->addr_size(p->ctx, &ref, &at);
    return size < 0 ? NULL : expr_const(pos, size);
}

/* .const(expr): a constant 0 or 1. */
static Expr *parse_const(ExprParser *p, SrcPos pos)
{
    if (!expect(p, TOK_LPAREN))
        return NULL;
    Expr *e = parse_not(p);
    if (!e)
        return NULL;
    if (!expect(p, TOK_RPAREN)) {
        expr_free(e);
        return NULL;
    }
    if (!p->is_const) {
        diag_error(&pos, "'.const' is not allowed here");
        expr_free(e);
        return NULL;
    }
    bool c = p->is_const(p->ctx, e);
    expr_free(e);
    return expr_const(pos, c ? 1 : 0);
}

/*
 * .blank(tokens): 1 if there are none between the parentheses (or only
 * "{}"), as ca65 does; the tokens aren't otherwise read.
 */
static Expr *parse_blank(ExprParser *p, SrcPos pos)
{
    if (!expect(p, TOK_LPAREN))
        return NULL;
    bool blank = cur(p)->kind == TOK_RPAREN ||
                 (cur(p)->kind == TOK_LBRACE && tokreader_peek(p->in)->kind == TOK_RBRACE);
    int depth = 0;
    for (;;) {
        TokenKind k = cur(p)->kind;
        if (k == TOK_EOL || k == TOK_EOF) {
            expected(p, "')'");
            return NULL;
        }
        if (k == TOK_RPAREN && depth == 0)
            break;
        if (k == TOK_LPAREN)
            depth++;
        else if (k == TOK_RPAREN)
            depth--;
        advance(p);
    }
    advance(p);
    return expr_const(pos, blank ? 1 : 0);
}

static bool ends_line(const Token *t)
{
    return t->kind == TOK_EOL || t->kind == TOK_EOF;
}

/* .ismnemonic(name) or .ismnem(name): a constant 0 or 1. */
static Expr *parse_ismnemonic(ExprParser *p, SrcPos pos)
{
    if (!expect(p, TOK_LPAREN))
        return NULL;
    if (cur(p)->kind != TOK_IDENT) {
        expected(p, "an instruction name");
        return NULL;
    }
    StrId name = cur(p)->str;
    advance(p);
    if (!expect(p, TOK_RPAREN))
        return NULL;
    return expr_const(pos, p->is_mnemonic && p->is_mnemonic(p->ctx, name) ? 1 : 0);
}

/* The code of character `c` in the character map. */
static int32_t char_code(const ExprParser *p, unsigned c)
{
    return p->charmap ? p->charmap[c & 0xFF] : (int32_t)c;
}

/* .strat(string, index): the character at `index`, from 0, put through the map. */
static Expr *parse_strat(ExprParser *p, SrcPos pos)
{
    if (!expect(p, TOK_LPAREN))
        return NULL;
    if (cur(p)->kind != TOK_STRING) {
        expected(p, "a string");
        return NULL;
    }
    StrId str = cur(p)->str;
    advance(p);
    if (!expect(p, TOK_COMMA))
        return NULL;
    SrcPos at = cur(p)->pos;
    Expr *e = parse_not(p);
    if (!e)
        return NULL;
    int32_t index = 0;
    bool known = p->value_of && p->value_of(p->ctx, e, &index);
    expr_free(e);
    if (!known) {
        diag_error(&at, "the index must be a constant known at this point");
        return NULL;
    }
    if (!expect(p, TOK_RPAREN))
        return NULL;
    size_t len = strpool_len(p->pool, str);
    if (index < 0 || (size_t)index >= len) {
        diag_error(&at, "the index %ld is outside the string, whose length is %lu", (long)index,
                   (unsigned long)len);
        return NULL;
    }
    return expr_const(pos, char_code(p, (unsigned char)strpool_str(p->pool, str)[index]));
}

/*
 * Start reading a list of tokens that ends at `term`, or if it starts
 * with '{', at '}' (which is skipped). Returns the token that ends it.
 */
static TokenKind list_start(ExprParser *p, TokenKind term)
{
    if (cur(p)->kind == TOK_LBRACE) {
        advance(p);
        return TOK_RBRACE;
    }
    return term;
}

/* .tcount(tokens): how many tokens there are (in '{}' if they include ')'). */
static Expr *parse_tcount(ExprParser *p, SrcPos pos)
{
    if (!expect(p, TOK_LPAREN))
        return NULL;
    TokenKind term = list_start(p, TOK_RPAREN);
    int32_t count = 0;
    while (cur(p)->kind != term && !ends_line(cur(p))) {
        if (cur(p)->kind == TOK_INVALID)
            return NULL;
        count++;
        advance(p);
    }
    if (term == TOK_RBRACE && !expect(p, TOK_RBRACE))
        return NULL;
    if (!expect(p, TOK_RPAREN))
        return NULL;
    return expr_const(pos, count);
}

/* A directive's or function's name in lower case, its aliases as one, for .match. */
static const char *dot_name(ExprParser *p, StrId str, char *buf, size_t size)
{
    static const char *const aliases[][2] = {
        { ".byt", ".byte" },         { ".def", ".defined" },     { ".delmac", ".delmacro" },
        { ".endmac", ".endmacro" },  { ".endrep", ".endrepeat" }, { ".exitmac", ".exitmacro" },
        { ".fopt", ".fileopt" },     { ".ismnem", ".ismnemonic" }, { ".mac", ".macro" },
        { ".pagelen", ".pagelength" }, { ".ref", ".referenced" }, { ".refto", ".referto" },
        { ".undef", ".undefine" },
    };
    const char *name = strpool_str(p->pool, str);
    size_t i = 0;
    for (; name[i] && i + 1 < size; i++)
        buf[i] = (name[i] >= 'A' && name[i] <= 'Z') ? (char)(name[i] - 'A' + 'a') : name[i];
    buf[i] = '\0';
    for (size_t j = 0; j < sizeof aliases / sizeof aliases[0]; j++) {
        if (strcmp(buf, aliases[j][0]) == 0)
            return aliases[j][1];
    }
    return buf;
}

/*
 * Whether tokens `x` and `y` match: they are the same kind of token (as
 * ca65 has them: each directive is its own), and if `exact`, have the
 * same name or value as well.
 */
static bool tokens_match(ExprParser *p, const Token *x, const Token *y, bool exact)
{
    if (x->kind != y->kind)
        return false;
    switch (x->kind) {
    case TOK_DOT_IDENT: {
        char bx[32], by[32];
        return strcmp(dot_name(p, x->str, bx, sizeof bx), dot_name(p, y->str, by, sizeof by)) ==
               0;
    }
    case TOK_IDENT:
    case TOK_LOCAL_IDENT:
    case TOK_STRING:
        return !exact || x->str == y->str;
    case TOK_INT:
    case TOK_CHAR:
        return !exact || x->value == y->value;
    default:
        return true;
    }
}

/*
 * .match(tokens, tokens) and .xmatch: 1 if the two lists of tokens match
 * (tokens_match). Each list may be in '{}'; the first must be if it
 * includes a comma, and the second if it includes ')'.
 */
static Expr *parse_match(ExprParser *p, SrcPos pos, bool exact)
{
    if (!expect(p, TOK_LPAREN))
        return NULL;
    Token *first = NULL;
    size_t n = 0, cap = 0;
    TokenKind term = list_start(p, TOK_COMMA);
    while (cur(p)->kind != term) {
        if (cur(p)->kind == TOK_INVALID || ends_line(cur(p))) {
            expected(p, term == TOK_RBRACE ? "'}'" : "','");
            free(first);
            return NULL;
        }
        first = xgrow(first, &cap, n + 1, sizeof *first);
        first[n++] = *cur(p);
        advance(p);
    }
    advance(p);
    if (term == TOK_RBRACE && !expect(p, TOK_COMMA)) {
        free(first);
        return NULL;
    }
    bool match = true;
    size_t i = 0;
    term = list_start(p, TOK_RPAREN);
    while (cur(p)->kind != term) {
        if (cur(p)->kind == TOK_INVALID || ends_line(cur(p))) {
            expected(p, term == TOK_RBRACE ? "'}'" : "')'");
            free(first);
            return NULL;
        }
        if (i >= n || !tokens_match(p, &first[i], cur(p), exact))
            match = false;
        i++;
        advance(p);
    }
    free(first);
    if (term == TOK_RBRACE)
        advance(p);
    if (!expect(p, TOK_RPAREN))
        return NULL;
    return expr_const(pos, match && i == n ? 1 : 0);
}

/* A function call (the current token is TOK_DOT_IDENT). */
static Expr *parse_function(ExprParser *p)
{
    const Token *t = cur(p);
    SrcPos pos = t->pos;
    const char *name = strpool_str(p->pool, t->str);

    if (ieq(name, ".strlen")) {
        advance(p);
        return parse_strlen(p, pos);
    }
    if (ieq(name, ".time")) {
        advance(p);
        return expr_const(pos, expr_wrap((uint32_t)(long long)time(NULL)));
    }
    if (ieq(name, ".version")) {
        advance(p);
        return expr_const(pos, CA69_VERSION_MAJOR * 0x100 + CA69_VERSION_MINOR);
    }
    if (ieq(name, ".addrsize")) {
        advance(p);
        return parse_addrsize(p, pos);
    }
    if (ieq(name, ".defined") || ieq(name, ".def")) {
        advance(p);
        return parse_defined(p, pos, p->is_defined);
    }
    if (ieq(name, ".referenced") || ieq(name, ".ref")) {
        advance(p);
        return parse_defined(p, pos, p->is_referenced);
    }
    if (ieq(name, ".definedmacro")) {
        advance(p);
        return parse_definedmacro(p, pos);
    }
    if (ieq(name, ".ismnemonic") || ieq(name, ".ismnem")) {
        advance(p);
        return parse_ismnemonic(p, pos);
    }
    if (ieq(name, ".strat")) {
        advance(p);
        return parse_strat(p, pos);
    }
    if (ieq(name, ".tcount")) {
        advance(p);
        return parse_tcount(p, pos);
    }
    if (ieq(name, ".match") || ieq(name, ".xmatch")) {
        bool exact = ieq(name, ".xmatch");
        advance(p);
        return parse_match(p, pos, exact);
    }
    if (ieq(name, ".sizeof")) {
        advance(p);
        return parse_sizeof(p, pos);
    }
    if (ieq(name, ".const")) {
        advance(p);
        return parse_const(p, pos);
    }
    if (ieq(name, ".blank")) {
        advance(p);
        return parse_blank(p, pos);
    }
    if (ieq(name, ".paramcount")) {
        diag_error(&pos, "'.paramcount' can only be used in a macro body");
        return NULL;
    }

    const FuncInfo *fn = NULL;
    for (size_t i = 0; i < sizeof functions / sizeof functions[0]; i++) {
        if (ieq(name, functions[i].name)) {
            fn = &functions[i];
            break;
        }
    }
    if (!fn) {
        diag_error(&pos, "'%s' is not a function that can be used in an expression", name);
        return NULL;
    }
    advance(p);

    Expr *args[2] = { NULL, NULL };
    if (!expect(p, TOK_LPAREN))
        return NULL;
    for (int i = 0; i < fn->nargs; i++) {
        if (i > 0 && !expect(p, TOK_COMMA))
            goto fail;
        args[i] = parse_not(p);
        if (!args[i])
            goto fail;
    }
    if (!expect(p, TOK_RPAREN))
        goto fail;
    return fn->nargs == 1 ? expr_unary(pos, fn->op, args[0])
                          : expr_binary(pos, fn->op, args[0], args[1]);
fail:
    expr_free(args[0]);
    expr_free(args[1]);
    return NULL;
}

static Expr *parse_primary(ExprParser *p)
{
    const Token *t = cur(p);
    SrcPos pos = t->pos;
    switch (t->kind) {
    case TOK_INT: {
        int32_t v = expr_wrap(t->value); /* e.g. $FFFFFFFF is -1 */
        advance(p);
        return expr_const(pos, v);
    }
    case TOK_CHAR: {
        int32_t v = char_code(p, t->value);
        advance(p);
        return expr_const(pos, v);
    }
    case TOK_IDENT:
    case TOK_DCOLON:
        return parse_name(p);
    case TOK_LOCAL_IDENT: {
        SymRefSyntax ref = { 0 };
        ref.kind = SYMREF_CHEAP_LOCAL;
        ref.nparts = 1;
        ref.parts[0] = t->str;
        advance(p);
        return symbol_node(p, &ref, pos);
    }
    case TOK_COLON:
        return parse_unnamed_ref(p);
    case TOK_STAR:
        advance(p);
        return expr_pc(pos);
    case TOK_DOT_IDENT:
        return parse_function(p);
    case TOK_LPAREN: {
        advance(p);
        Expr *e = parse_not(p);
        if (e && !expect(p, TOK_RPAREN)) {
            expr_free(e);
            return NULL;
        }
        return e;
    }
    case TOK_STRING:
        if (p->loose_char_term && strpool_len(p->pool, t->str) == 1) {
            int32_t v = char_code(p, (unsigned char)strpool_str(p->pool, t->str)[0]);
            advance(p);
            return expr_const(pos, v);
        }
        diag_error(&pos, "a string can't be used as a number here");
        advance(p);
        return NULL;
    default:
        expected(p, "expression");
        return NULL;
    }
}

static Expr *parse_unary(ExprParser *p)
{
    const Token *t = cur(p);
    SrcPos pos = t->pos;
    ExprOp op;
    switch (t->kind) {
    case TOK_PLUS:
        advance(p);
        return parse_unary(p);
    case TOK_MINUS: op = OP_NEG; break;
    case TOK_TILDE: op = OP_BITNOT; break;
    case TOK_CARET: op = OP_BANKBYTE; break;
    case TOK_LT:
    case TOK_GT:
    case TOK_SHL:
        if (p->lt_gt_bytes && t->kind == TOK_SHL) {
            diag_error(&pos, "'<<' can't start an expression; with lt_gt_bytes, use 'b5:' to "
                             "force a 5-bit offset");
            return NULL;
        }
        if (!p->lt_gt_bytes) {
            diag_error(&pos,
                       "'%s' forces an operand size and is allowed only at the start of an "
                       "operand; use .lobyte() or .hibyte() for byte extraction",
                       t->kind == TOK_LT ? "<" : t->kind == TOK_GT ? ">" : "<<");
            return NULL;
        }
        op = t->kind == TOK_LT ? OP_LOBYTE : OP_HIBYTE;
        break;
    default:
        return parse_primary(p);
    }
    advance(p);
    Expr *operand = parse_unary(p);
    return operand ? expr_unary(pos, op, operand) : NULL;
}

/* One level of left-associative binary operators. */
typedef struct BinOp {
    TokenKind tok;
    ExprOp op;
} BinOp;

typedef Expr *(*ParseFn)(ExprParser *p);

static Expr *parse_binary_level(ExprParser *p, ParseFn operand, const BinOp *ops, size_t nops)
{
    Expr *left = operand(p);
    while (left) {
        const BinOp *match = NULL;
        for (size_t i = 0; i < nops; i++) {
            if (cur(p)->kind == ops[i].tok) {
                match = &ops[i];
                break;
            }
        }
        if (!match)
            break;
        SrcPos pos = cur(p)->pos;
        advance(p);
        Expr *right = operand(p);
        if (!right) {
            expr_free(left);
            return NULL;
        }
        left = expr_binary(pos, match->op, left, right);
    }
    return left;
}

#define LEVEL(fn, operand, ...)                                                   \
    static Expr *fn(ExprParser *p)                                                \
    {                                                                             \
        static const BinOp ops[] = { __VA_ARGS__ };                               \
        return parse_binary_level(p, operand, ops, sizeof ops / sizeof ops[0]);   \
    }

LEVEL(parse_mul, parse_unary,
      { TOK_STAR, OP_MUL }, { TOK_SLASH, OP_DIV }, { TOK_MOD, OP_MOD },
      { TOK_AMP, OP_BITAND }, { TOK_CARET, OP_BITXOR }, { TOK_SHL, OP_SHL },
      { TOK_SHR, OP_SHR })
LEVEL(parse_add, parse_mul,
      { TOK_PLUS, OP_ADD }, { TOK_MINUS, OP_SUB }, { TOK_BAR, OP_BITOR })
LEVEL(parse_compare, parse_add,
      { TOK_EQ, OP_EQ }, { TOK_NE, OP_NE }, { TOK_LT, OP_LT }, { TOK_GT, OP_GT },
      { TOK_LE, OP_LE }, { TOK_GE, OP_GE })
LEVEL(parse_and, parse_compare,
      { TOK_AND, OP_AND }, { TOK_XOR, OP_XOR })
LEVEL(parse_or, parse_and,
      { TOK_OR, OP_OR })

static Expr *parse_not(ExprParser *p)
{
    if (cur(p)->kind == TOK_BANG) {
        SrcPos pos = cur(p)->pos;
        advance(p);
        Expr *operand = parse_not(p);
        return operand ? expr_unary(pos, OP_NOT, operand) : NULL;
    }
    return parse_or(p);
}

Expr *expr_parse(ExprParser *p)
{
    return parse_not(p);
}
