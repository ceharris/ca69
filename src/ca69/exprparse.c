#include "ca69/exprparse.h"

#include <string.h>

#include "common/diag.h"
#include "common/strbuf.h"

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
    case TOK_INT:
    case TOK_CHAR: {
        int32_t v = expr_wrap(t->value); /* e.g. $FFFFFFFF is -1 */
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
