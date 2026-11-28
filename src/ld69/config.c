#include "ld69/config.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/fileio.h"
#include "common/mem.h"
#include "common/strbuf.h"

/* ------------------------------------------------------------------ */
/* Tokens                                                              */

typedef enum TokKind {
    T_EOF,
    T_ERROR,  /* already reported */
    T_IDENT,
    T_NUMBER,
    T_STRING, /* text and len exclude the quotes */
    T_OUTPUT, /* %O */
    T_START,  /* %S */
    T_LBRACE,
    T_RBRACE,
    T_COLON,
    T_EQUALS,
    T_COMMA,
    T_SEMI,
    T_PLUS,
    T_MINUS,
    T_STAR,
    T_SLASH,
    T_LPAREN,
    T_RPAREN
} TokKind;

typedef struct Tok {
    TokKind kind;
    SrcPos pos;
    const char *text;
    size_t len;
    uint32_t value; /* T_NUMBER */
} Tok;

typedef enum ItemKind { ITEM_MEMORY, ITEM_SEGMENT } ItemKind;

typedef struct Parser {
    Config *cfg;
    const char *text;
    size_t len;
    size_t pos;
    size_t line_start;
    uint32_t file;
    uint32_t line;
    Tok tok;
    bool failed;
    bool start_feature;  /* STARTADDRESS was given */
    /* per segment: the memory areas it names, until they are resolved */
    struct SegAreas {
        StrId load, run;     /* 0 if not given */
        SrcPos load_pos, run_pos;
        bool align_load;     /* given */
    } *areas;
} Parser;

static char lower(char c)
{
    return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static bool is_alpha(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

static bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

/* The value of a digit in base 2, 10 or 16, or -1. */
static int digit_value(char c, unsigned base)
{
    int d = -1;
    if (is_digit(c))
        d = c - '0';
    else if (lower(c) >= 'a' && lower(c) <= 'f')
        d = lower(c) - 'a' + 10;
    return (d >= 0 && (unsigned)d < base) ? d : -1;
}

/* Whether a token's text is `word` (lower case), ignoring case. */
static bool tok_is(const Tok *t, const char *word)
{
    if (t->kind != T_IDENT || strlen(word) != t->len)
        return false;
    for (size_t i = 0; i < t->len; i++) {
        if (lower(t->text[i]) != word[i])
            return false;
    }
    return true;
}

static SrcPos pos_at(const Parser *p, size_t offset)
{
    SrcPos pos = { p->file, p->line, (uint32_t)(offset - p->line_start + 1) };
    return pos;
}

/* Scan the digits of a number in `base` starting at p->pos. */
static void scan_number(Parser *p, Tok *t, unsigned base)
{
    uint64_t v = 0;
    size_t start = p->pos;
    bool too_large = false;
    while (p->pos < p->len && (is_alpha(p->text[p->pos]) || is_digit(p->text[p->pos]))) {
        int d = digit_value(p->text[p->pos], base);
        if (d < 0) {
            SrcPos at = pos_at(p, p->pos);
            diag_error(&at, "invalid digit '%c' in a number", p->text[p->pos]);
            t->kind = T_ERROR;
            return;
        }
        v = v * base + (unsigned)d;
        if (v > UINT32_MAX)
            too_large = true;
        p->pos++;
    }
    if (p->pos == start) {
        diag_error(&t->pos, "expected digits after '%c'", t->text[0]);
        t->kind = T_ERROR;
    } else if (too_large) {
        diag_error(&t->pos, "number is too large");
        t->kind = T_ERROR;
    } else {
        t->kind = T_NUMBER;
        t->value = (uint32_t)v;
    }
}

static void next(Parser *p)
{
    Tok *t = &p->tok;
    for (;;) {
        if (p->pos >= p->len)
            break;
        char c = p->text[p->pos];
        if (c == '\n') {
            p->pos++;
            p->line++;
            p->line_start = p->pos;
        } else if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
            p->pos++;
        } else if (c == '#') {
            while (p->pos < p->len && p->text[p->pos] != '\n')
                p->pos++;
        } else {
            break;
        }
    }

    memset(t, 0, sizeof *t);
    t->pos = pos_at(p, p->pos);
    t->text = p->text + p->pos;
    if (p->pos >= p->len) {
        t->kind = T_EOF;
        return;
    }

    size_t start = p->pos;
    char c = p->text[p->pos++];
    switch (c) {
    case '{': t->kind = T_LBRACE; break;
    case '}': t->kind = T_RBRACE; break;
    case ':': t->kind = T_COLON; break;
    case '=': t->kind = T_EQUALS; break;
    case ',': t->kind = T_COMMA; break;
    case ';': t->kind = T_SEMI; break;
    case '+': t->kind = T_PLUS; break;
    case '-': t->kind = T_MINUS; break;
    case '*': t->kind = T_STAR; break;
    case '/': t->kind = T_SLASH; break;
    case '(': t->kind = T_LPAREN; break;
    case ')': t->kind = T_RPAREN; break;
    case '$':
        scan_number(p, t, 16);
        break;
    case '%':
        if (p->pos < p->len && (p->text[p->pos] == 'O' || p->text[p->pos] == 'S') &&
            !(p->pos + 1 < p->len && (is_alpha(p->text[p->pos + 1]) || is_digit(p->text[p->pos + 1])))) {
            t->kind = p->text[p->pos] == 'O' ? T_OUTPUT : T_START;
            p->pos++;
        } else {
            scan_number(p, t, 2);
        }
        break;
    case '"':
        t->text = p->text + p->pos;
        while (p->pos < p->len && p->text[p->pos] != '"' && p->text[p->pos] != '\n')
            p->pos++;
        if (p->pos >= p->len || p->text[p->pos] != '"') {
            diag_error(&t->pos, "unterminated string");
            t->kind = T_ERROR;
            return;
        }
        t->len = (size_t)(p->text + p->pos - t->text);
        p->pos++;
        t->kind = T_STRING;
        return;
    default:
        if (is_alpha(c)) {
            while (p->pos < p->len && (is_alpha(p->text[p->pos]) || is_digit(p->text[p->pos])))
                p->pos++;
            t->kind = T_IDENT;
        } else if (is_digit(c)) {
            p->pos = start;
            scan_number(p, t, 10);
        } else if (c >= ' ' && c <= '~') {
            diag_error(&t->pos, "unexpected character '%c'", c);
            t->kind = T_ERROR;
        } else {
            diag_error(&t->pos, "unexpected character (byte $%02X)", (unsigned char)c);
            t->kind = T_ERROR;
        }
        break;
    }
    if (t->kind != T_ERROR)
        t->len = p->pos - start;
}

/* Report that the current token isn't `what`; false. */
static bool expected(Parser *p, const char *what)
{
    const Tok *t = &p->tok;
    if (t->kind == T_ERROR)
        return false;
    if (t->kind == T_EOF)
        diag_error(&t->pos, "expected %s, found the end of the file", what);
    else if (t->kind == T_STRING)
        diag_error(&t->pos, "expected %s, found a string", what);
    else
        diag_error(&t->pos, "expected %s, found '%.*s'", what, (int)t->len, t->text);
    return false;
}

/* Consume a token of `kind`, or report that `what` was expected. */
static bool expect(Parser *p, TokKind kind, const char *what)
{
    if (p->tok.kind != kind)
        return expected(p, what);
    next(p);
    return true;
}

/* ------------------------------------------------------------------ */
/* Attributes                                                          */

typedef enum AttrId {
    A_START,
    A_SIZE,
    A_FILE,
    A_FILL,
    A_FILLVAL,
    A_TYPE,
    A_LOAD,
    A_ALIGN,
    A_OPTIONAL,
    A_DEFINE,
    A_RUN,
    A_OFFSET,
    A_ALIGN_LOAD,
    A_COUNT
} AttrId;

typedef struct AttrName {
    const char *name;
    AttrId id;
} AttrName;

static const AttrName memory_attrs[] = {
    { "start", A_START }, { "size", A_SIZE },       { "file", A_FILE },
    { "fill", A_FILL },   { "fillval", A_FILLVAL }, { "type", A_TYPE },
    { "define", A_DEFINE },
};
static const AttrName segment_attrs[] = {
    { "load", A_LOAD },     { "run", A_RUN },         { "type", A_TYPE },
    { "align", A_ALIGN },   { "align_load", A_ALIGN_LOAD }, { "start", A_START },
    { "offset", A_OFFSET }, { "fillval", A_FILLVAL }, { "optional", A_OPTIONAL },
    { "define", A_DEFINE },
};

/* ld65 attributes that ld69 doesn't have. */
static const char *const memory_later[] = { "bank" };

typedef struct Value {
    SrcPos pos;
    uint32_t num;  /* booleans and types */
    StrId name;    /* load, run; file */
    CfgFile file;
    Expr *expr;    /* numbers: start, size, fillval, align, offset, align_load */
} Value;

static const char *attr_name(AttrId id)
{
    for (size_t i = 0; i < sizeof segment_attrs / sizeof segment_attrs[0]; i++) {
        if (segment_attrs[i].id == id)
            return segment_attrs[i].name;
    }
    for (size_t i = 0; i < sizeof memory_attrs / sizeof memory_attrs[0]; i++) {
        if (memory_attrs[i].id == id)
            return memory_attrs[i].name;
    }
    return "?";
}

/* ---- Expressions ---- */

static Expr *parse_expr(Parser *p);

/* A number, a name, %S, a parenthesized expression, or one after unary + or -. */
static Expr *parse_factor(Parser *p)
{
    Tok t = p->tok;
    switch (t.kind) {
    case T_NUMBER:
        next(p);
        return expr_const(t.pos, expr_wrap(t.value));
    case T_START:
        /* Its value where it is read, as in ld65: a later STARTADDRESS doesn't change it. */
        next(p);
        return expr_const(t.pos, (int32_t)p->cfg->start_address);
    case T_IDENT:
        next(p);
        return expr_symbol(t.pos, strpool_intern_n(&p->cfg->pool, t.text, t.len));
    case T_LPAREN: {
        next(p);
        Expr *e = parse_expr(p);
        if (e && !expect(p, T_RPAREN, "')'")) {
            expr_free(e);
            return NULL;
        }
        return e;
    }
    case T_PLUS:
        next(p);
        return parse_factor(p);
    case T_MINUS: {
        next(p);
        Expr *e = parse_factor(p);
        return e ? expr_unary(t.pos, OP_NEG, e) : NULL;
    }
    default:
        expected(p, "a number");
        return NULL;
    }
}

/* * and / */
static Expr *parse_term(Parser *p)
{
    Expr *e = parse_factor(p);
    while (e && (p->tok.kind == T_STAR || p->tok.kind == T_SLASH)) {
        Tok op = p->tok;
        next(p);
        Expr *right = parse_factor(p);
        if (!right) {
            expr_free(e);
            return NULL;
        }
        e = expr_binary(op.pos, op.kind == T_STAR ? OP_MUL : OP_DIV, e, right);
    }
    return e;
}

/* + and -; NULL after reporting a syntax error. */
static Expr *parse_expr(Parser *p)
{
    Expr *e = parse_term(p);
    while (e && (p->tok.kind == T_PLUS || p->tok.kind == T_MINUS)) {
        Tok op = p->tok;
        next(p);
        Expr *right = parse_term(p);
        if (!right) {
            expr_free(e);
            return NULL;
        }
        e = expr_binary(op.pos, op.kind == T_PLUS ? OP_ADD : OP_SUB, e, right);
    }
    return e;
}

/* Where config_eval finds values. */
typedef struct EvalCtx {
    const Config *cfg;
    CfgLookupFn lookup;
    void *ctx;
} EvalCtx;

static EvalStatus symbol_value(void *ctx, uint32_t sym, ExprValue *value)
{
    const EvalCtx *c = ctx;
    int32_t v;
    if (c->lookup(c->ctx, strpool_str(&c->cfg->pool, sym), &v) != CFG_LOOKUP_OK)
        return EVAL_UNKNOWN;
    *value = expr_value_const(v);
    return EVAL_OK;
}

/* Look up each name in `e`, reporting those that are undefined (and, with `what`, not constant). */
static CfgLookup check_names(const EvalCtx *c, const Expr *e, const char *what)
{
    if (!e)
        return CFG_LOOKUP_OK;
    CfgLookup worst = CFG_LOOKUP_OK;
    if (e->kind == EXPR_SYMBOL) {
        const char *name = strpool_str(&c->cfg->pool, e->sym);
        int32_t v;
        worst = c->lookup(c->ctx, name, &v);
        if (worst == CFG_LOOKUP_UNDEFINED) {
            diag_error(&e->pos, "'%s' is used in the linker configuration, but nothing defines it",
                       name);
            worst = CFG_LOOKUP_ERROR;
        } else if (worst == CFG_LOOKUP_NOT_CONSTANT && what) {
            diag_error(&e->pos, "the %s can't depend on '%s', which isn't known until the "
                       "segments are placed", what, name);
            worst = CFG_LOOKUP_ERROR;
        }
    }
    CfgLookup l = check_names(c, e->left, what);
    if (l > worst)
        worst = l;
    l = check_names(c, e->right, what);
    return l > worst ? l : worst;
}

CfgLookup config_eval(const Config *cfg, const Expr *e, CfgLookupFn lookup, void *ctx,
                      const char *what, int32_t *value)
{
    EvalCtx c = { cfg, lookup, ctx };
    CfgLookup st = check_names(&c, e, what);
    if (st != CFG_LOOKUP_OK)
        return st;
    ExprEnv env = { symbol_value, NULL, NULL, &c };
    switch (expr_eval(e, &env, true, value)) {
    case EVAL_OK:
        return CFG_LOOKUP_OK;
    case EVAL_ERROR:
        return CFG_LOOKUP_ERROR;
    default:
        return CFG_LOOKUP_NOT_CONSTANT;
    }
}

/*
 * Check a number for attribute `id` of a memory area or segment, and
 * set it; false after reporting that it's out of range. A negative
 * value is taken as its 32 bits, so it's too large.
 */
static bool set_number(Config *cfg, bool segment, size_t index, AttrId id, int32_t value,
                       SrcPos pos)
{
    uint32_t v = (uint32_t)value;
    uint32_t max = id == A_START || id == A_OFFSET ? 0xFFFF : id == A_FILLVAL ? 0xFF : 0x10000;
    if (v > max) {
        diag_error(&pos, "%s must be at most $%X", attr_name(id), (unsigned)max);
        return false;
    }
    if ((id == A_ALIGN || id == A_ALIGN_LOAD) && (v == 0 || (v & (v - 1)) != 0)) {
        diag_error(&pos, "%s must be a power of two", attr_name(id));
        return false;
    }
    if (segment) {
        CfgSegment *sg = &cfg->segs[index];
        if (id == A_ALIGN)
            sg->align = v;
        else if (id == A_ALIGN_LOAD)
            sg->align_load = v;
        else if (id == A_START)
            sg->start = v;
        else if (id == A_OFFSET)
            sg->offset = v;
        else if (id == A_FILLVAL)
            sg->fillval = (uint8_t)v;
    } else {
        CfgMemory *m = &cfg->mems[index];
        if (id == A_START)
            m->start = v;
        else if (id == A_SIZE)
            m->size = v;
        else if (id == A_FILLVAL)
            m->fillval = (uint8_t)v;
    }
    return true;
}

/* Whether a value of memory area or segment `index` is still pending. */
static bool is_pending(const Config *cfg, bool segment, size_t index)
{
    for (size_t i = 0; i < cfg->npending; i++) {
        if (cfg->pending[i].segment == segment && cfg->pending[i].index == index)
            return true;
    }
    return false;
}

/* Check that memory area `m`, its start and size known, ends by $FFFF. */
static bool check_memory_end(const Config *cfg, size_t m)
{
    const CfgMemory *mem = &cfg->mems[m];
    if (mem->start + mem->size > 0x10000) {
        diag_error(&mem->pos, "memory area '%s' ends past $FFFF", strpool_str(&cfg->pool, mem->name));
        return false;
    }
    return true;
}

/* Compute the pending values, reporting those that can't be. False after reporting a problem. */
bool config_resolve(Config *cfg, CfgLookupFn lookup, void *ctx)
{
    bool ok = true;
    size_t kept = 0;
    bool *mem_done = xcalloc(cfg->nmems ? cfg->nmems : 1, sizeof *mem_done);
    for (size_t i = 0; i < cfg->npending; i++) {
        CfgPending *pd = &cfg->pending[i];
        StrBuf what = STRBUF_INIT;
        sb_printf(&what, "%s of %s '%s'", attr_name((AttrId)pd->attr),
                  pd->segment ? "segment" : "memory area",
                  strpool_str(&cfg->pool, pd->segment ? cfg->segs[pd->index].name
                                                      : cfg->mems[pd->index].name));
        int32_t v;
        CfgLookup st = config_eval(cfg, pd->expr, lookup, ctx, sb_cstr(&what), &v);
        sb_free(&what);
        if (st == CFG_LOOKUP_OK)
            ok = set_number(cfg, pd->segment, pd->index, (AttrId)pd->attr, v, pd->pos) && ok;
        else
            ok = false;
        if (!pd->segment)
            mem_done[pd->index] = true;
        expr_free(pd->expr);
    }
    cfg->npending = kept;
    for (size_t m = 0; m < cfg->nmems && ok; m++) {
        if (mem_done[m] && !is_pending(cfg, false, m))
            ok = check_memory_end(cfg, m);
    }
    free(mem_done);
    return ok;
}

/* ---- Other values ---- */

/* yes or no (also true or false). */
static bool parse_bool(Parser *p, Value *v)
{
    if (tok_is(&p->tok, "yes") || tok_is(&p->tok, "true"))
        v->num = 1;
    else if (tok_is(&p->tok, "no") || tok_is(&p->tok, "false"))
        v->num = 0;
    else
        return expected(p, "yes or no");
    next(p);
    return true;
}

/* ro, rw, or for a segment bss: v->num is 0, 1 or 2. */
static bool parse_type(Parser *p, ItemKind kind, Value *v)
{
    if (tok_is(&p->tok, "ro")) {
        v->num = 0;
    } else if (tok_is(&p->tok, "rw")) {
        v->num = 1;
    } else if (kind == ITEM_SEGMENT && tok_is(&p->tok, "bss")) {
        v->num = 2;
    } else {
        return expected(p, kind == ITEM_SEGMENT ? "ro, rw or bss" : "ro or rw");
    }
    next(p);
    return true;
}

static bool parse_value(Parser *p, AttrId id, ItemKind kind, Value *v)
{
    memset(v, 0, sizeof *v);
    v->pos = p->tok.pos;
    switch (id) {
    case A_START:
    case A_SIZE:
    case A_FILLVAL:
    case A_ALIGN:
    case A_OFFSET:
    case A_ALIGN_LOAD:
        v->expr = parse_expr(p);
        return v->expr != NULL;
    case A_FILL:
    case A_OPTIONAL:
    case A_DEFINE:
        return parse_bool(p, v);
    case A_TYPE:
        return parse_type(p, kind, v);
    case A_LOAD:
    case A_RUN:
        if (p->tok.kind != T_IDENT)
            return expected(p, "a memory area name");
        v->name = strpool_intern_n(&p->cfg->pool, p->tok.text, p->tok.len);
        next(p);
        return true;
    case A_FILE:
        if (p->tok.kind == T_OUTPUT) {
            v->file = CFG_FILE_OUTPUT;
        } else if (p->tok.kind == T_STRING) {
            v->file = p->tok.len ? CFG_FILE_NAMED : CFG_FILE_NONE;
            v->name = strpool_intern_n(&p->cfg->pool, p->tok.text, p->tok.len);
        } else {
            return expected(p, "a file name or %O");
        }
        next(p);
        return true;
    case A_COUNT:
        break;
    }
    return false;
}

static void set_memory_attr(CfgMemory *m, AttrId id, const Value *v)
{
    switch (id) {
    case A_FILE: m->file = v->file; m->file_name = v->name; break;
    case A_FILL: m->fill = v->num != 0; break;
    case A_TYPE: m->writable = v->num != 0; break;
    case A_DEFINE: m->define = v->num != 0; break;
    default: break;
    }
}

/*
 * Set a numeric attribute from its expression: now, if it names no
 * symbol, or else later (Config.pending). Takes the expression.
 */
static void set_numeric(Parser *p, ItemKind kind, size_t index, AttrId id, Value *v)
{
    Config *cfg = p->cfg;
    bool segment = kind == ITEM_SEGMENT;
    /* Without an environment, a name is unknown: it waits for config_resolve. */
    int32_t value;
    EvalStatus st = expr_eval(v->expr, NULL, true, &value);
    if (st == EVAL_OK) {
        if (!set_number(cfg, segment, index, id, value, v->pos))
            p->failed = true;
        expr_free(v->expr);
    } else if (st == EVAL_UNKNOWN) {
        cfg->pending = xgrow(cfg->pending, &cfg->pending_cap, cfg->npending + 1,
                             sizeof *cfg->pending);
        cfg->pending[cfg->npending++] = (CfgPending){ segment, index, (int)id, v->expr, v->pos };
    } else {
        p->failed = true;
        expr_free(v->expr);
    }
    v->expr = NULL;
}

static void set_segment_attr(Parser *p, size_t index, AttrId id, const Value *v)
{
    CfgSegment *s = &p->cfg->segs[index];
    switch (id) {
    case A_LOAD: p->areas[index].load = v->name; p->areas[index].load_pos = v->pos; break;
    case A_RUN: p->areas[index].run = v->name; p->areas[index].run_pos = v->pos; break;
    case A_TYPE:
        s->writable = v->num != 0;
        s->bss = v->num == 2;
        break;
    case A_START: s->has_start = true; break;
    case A_OFFSET: s->has_offset = true; break;
    case A_ALIGN_LOAD: p->areas[index].align_load = true; break;
    case A_FILLVAL: s->has_fillval = true; break;
    case A_OPTIONAL: s->optional = v->num != 0; break;
    case A_DEFINE: s->define = v->num != 0; break;
    default: break;
    }
}

/* ------------------------------------------------------------------ */
/* Sections                                                            */

/* Add a memory area or segment with its defaults; returns its index. */
static size_t add_item(Parser *p, ItemKind kind, StrId name, SrcPos pos)
{
    Config *cfg = p->cfg;
    const char *what = kind == ITEM_MEMORY ? "memory area" : "segment";
    long earlier = kind == ITEM_MEMORY ? config_find_memory(cfg, strpool_str(&cfg->pool, name))
                                       : config_find_segment(cfg, strpool_str(&cfg->pool, name));
    if (earlier >= 0) {
        diag_error(&pos, "%s '%s' is defined twice", what, strpool_str(&cfg->pool, name));
        diag_note(kind == ITEM_MEMORY ? &cfg->mems[earlier].pos : &cfg->segs[earlier].pos,
                  "the first definition is here");
        p->failed = true;
    }
    if (kind == ITEM_MEMORY) {
        cfg->mems = xgrow(cfg->mems, &cfg->mems_cap, cfg->nmems + 1, sizeof *cfg->mems);
        CfgMemory *m = &cfg->mems[cfg->nmems];
        memset(m, 0, sizeof *m);
        m->name = name;
        m->pos = pos;
        m->file = CFG_FILE_OUTPUT;
        return cfg->nmems++;
    }
    size_t cap = cfg->segs_cap;
    cfg->segs = xgrow(cfg->segs, &cfg->segs_cap, cfg->nsegs + 1, sizeof *cfg->segs);
    if (cfg->segs_cap != cap)
        p->areas = xrealloc(p->areas, cfg->segs_cap * sizeof *p->areas);
    CfgSegment *s = &cfg->segs[cfg->nsegs];
    memset(s, 0, sizeof *s);
    s->name = name;
    s->pos = pos;
    s->writable = true; /* without a type, as in ld65 */
    s->align = 1;
    s->align_load = 1;
    p->areas[cfg->nsegs] = (struct SegAreas){ 0, 0, SRCPOS_NONE, SRCPOS_NONE, false };
    return cfg->nsegs++;
}

static bool in_list(const Tok *t, const char *const *list, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (tok_is(t, list[i]))
            return true;
    }
    return false;
}

/* Skip `= value` after an attribute that has been reported. */
static bool skip_value(Parser *p)
{
    if (!expect(p, T_EQUALS, "'='"))
        return false;
    switch (p->tok.kind) {
    case T_STRING:
    case T_OUTPUT:
        next(p);
        return true;
    case T_IDENT:
    case T_NUMBER:
    case T_START:
    case T_LPAREN:
    case T_PLUS:
    case T_MINUS: {
        Expr *e = parse_expr(p);
        expr_free(e);
        return e != NULL;
    }
    default:
        return expected(p, "a value");
    }
}

/* `name: attr = value, ...;` */
static bool parse_item(Parser *p, ItemKind kind)
{
    Config *cfg = p->cfg;
    const char *what = kind == ITEM_MEMORY ? "memory area" : "segment";
    if (p->tok.kind != T_IDENT)
        return expected(p, kind == ITEM_MEMORY ? "a memory area name or '}'" : "a segment name or '}'");
    StrId name = strpool_intern_n(&cfg->pool, p->tok.text, p->tok.len);
    SrcPos pos = p->tok.pos;
    next(p);
    if (!expect(p, T_COLON, "':'"))
        return false;
    size_t index = add_item(p, kind, name, pos);

    const AttrName *attrs = kind == ITEM_MEMORY ? memory_attrs : segment_attrs;
    size_t nattrs = kind == ITEM_MEMORY ? sizeof memory_attrs / sizeof memory_attrs[0]
                                        : sizeof segment_attrs / sizeof segment_attrs[0];
    bool given[A_COUNT] = { false };
    while (p->tok.kind != T_SEMI) {
        if (p->tok.kind != T_IDENT)
            return expected(p, "an attribute or ';'");
        Tok attr = p->tok;
        size_t a = 0;
        while (a < nattrs && !tok_is(&attr, attrs[a].name))
            a++;
        next(p);
        if (a == nattrs) {
            bool later = kind == ITEM_MEMORY
                && in_list(&attr, memory_later, sizeof memory_later / sizeof memory_later[0]);
            diag_error(&attr.pos, later ? "%s attribute '%.*s' is not supported"
                                        : "unknown %s attribute '%.*s'",
                       what, (int)attr.len, attr.text);
            p->failed = true;
            if (!skip_value(p))
                return false;
        } else {
            AttrId id = attrs[a].id;
            if (given[id]) {
                diag_error(&attr.pos, "'%s' is given twice", attrs[a].name);
                p->failed = true;
            }
            given[id] = true;
            Value v;
            if (!expect(p, T_EQUALS, "'='") || !parse_value(p, id, kind, &v))
                return false;
            if (kind == ITEM_MEMORY)
                set_memory_attr(&cfg->mems[index], id, &v);
            else
                set_segment_attr(p, index, id, &v);
            if (v.expr)
                set_numeric(p, kind, index, id, &v);
        }
        if (p->tok.kind == T_COMMA)
            next(p);
    }
    next(p);

    const char *name_str = strpool_str(&cfg->pool, name);
    if (kind == ITEM_MEMORY) {
        /* (A start or size out of range has been reported already.) */
        if (!given[A_START] || !given[A_SIZE]) {
            diag_error(&pos, "memory area '%s' needs %s", name_str,
                       !given[A_START] && !given[A_SIZE] ? "a start and a size"
                       : !given[A_START]                 ? "a start"
                                                         : "a size");
            p->failed = true;
        } else if (!is_pending(cfg, false, index) && !check_memory_end(cfg, index)) {
            p->failed = true;
        }
    } else {
        if (!given[A_LOAD]) {
            diag_error(&pos, "segment '%s' needs a load area (load = ...)", name_str);
            p->failed = true;
        }
        if (given[A_START] && given[A_OFFSET]) {
            diag_error(&pos, "segment '%s' has both a start and an offset", name_str);
            p->failed = true;
        }
    }
    return true;
}

/* Whether entry `f` of FILES is the file memory area `m` is written to. */
static bool same_file(const Config *cfg, const CfgFileFormat *f, const CfgMemory *m)
{
    if (f->file != m->file)
        return false;
    return f->file != CFG_FILE_NAMED ||
           strcmp(strpool_str(&cfg->pool, f->name), strpool_str(&cfg->pool, m->file_name)) == 0;
}

/* A file in messages: %O or 'name'. */
static void describe_file(const Config *cfg, const CfgFileFormat *f, char *buf, size_t size)
{
    if (f->file == CFG_FILE_OUTPUT)
        snprintf(buf, size, "%%O");
    else
        snprintf(buf, size, "'%s'", strpool_str(&cfg->pool, f->name));
}

/* `%O: format = ihex;` or `"name": format = bin;` in FILES. */
static bool parse_file(Parser *p)
{
    Config *cfg = p->cfg;
    CfgFileFormat f;
    memset(&f, 0, sizeof f);
    f.pos = p->tok.pos;
    if (p->tok.kind == T_OUTPUT) {
        f.file = CFG_FILE_OUTPUT;
    } else if (p->tok.kind == T_STRING) {
        f.file = p->tok.len ? CFG_FILE_NAMED : CFG_FILE_NONE;
        f.name = strpool_intern_n(&cfg->pool, p->tok.text, p->tok.len);
    } else {
        return expected(p, "a file name, %O or '}'");
    }
    next(p);
    if (!expect(p, T_COLON, "':'"))
        return false;

    /* A file named again adds to its entry. */
    size_t index = 0;
    while (index < cfg->nfiles && !(cfg->files[index].file == f.file &&
                                     cfg->files[index].name == f.name))
        index++;
    if (index == cfg->nfiles) {
        cfg->files = xgrow(cfg->files, &cfg->files_cap, cfg->nfiles + 1, sizeof *cfg->files);
        cfg->files[cfg->nfiles++] = f;
    }

    while (p->tok.kind != T_SEMI) {
        if (p->tok.kind != T_IDENT)
            return expected(p, "an attribute or ';'");
        Tok attr = p->tok;
        next(p);
        if (!tok_is(&attr, "format")) {
            diag_error(&attr.pos, "unknown file attribute '%.*s'", (int)attr.len, attr.text);
            p->failed = true;
            if (!skip_value(p))
                return false;
        } else {
            if (!expect(p, T_EQUALS, "'='"))
                return false;
            CfgFormat format;
            if (tok_is(&p->tok, "bin") || tok_is(&p->tok, "binary"))
                format = CFG_FORMAT_BIN;
            else if (tok_is(&p->tok, "srec"))
                format = CFG_FORMAT_SREC;
            else if (tok_is(&p->tok, "ihex"))
                format = CFG_FORMAT_IHEX;
            else if (tok_is(&p->tok, "flex"))
                format = CFG_FORMAT_FLEX;
            else
                return expected(p, "bin, srec, ihex or flex");
            next(p);
            CfgFileFormat *e = &cfg->files[index];
            if (e->has_format) {
                char name[256];
                describe_file(cfg, e, name, sizeof name);
                diag_error(&attr.pos, "the format of %s is given twice", name);
                diag_note(&e->format_pos, "it was first given here");
                p->failed = true;
            }
            e->has_format = true;
            e->format = format;
            e->format_pos = attr.pos;
        }
        if (p->tok.kind == T_COMMA)
            next(p);
    }
    next(p);
    return true;
}

static bool parse_symbol(Parser *p);
static bool parse_feature(Parser *p);

static bool parse_sections(Parser *p)
{
    next(p);
    while (p->tok.kind != T_EOF) {
        if (p->tok.kind != T_IDENT)
            return expected(p, "MEMORY, SEGMENTS, FILES, SYMBOLS or FEATURES");
        Tok section = p->tok;
        enum { S_ITEMS, S_FILES, S_SYMBOLS, S_FEATURES } which = S_ITEMS;
        ItemKind kind = ITEM_MEMORY;
        if (tok_is(&section, "memory")) {
            kind = ITEM_MEMORY;
        } else if (tok_is(&section, "segments")) {
            kind = ITEM_SEGMENT;
        } else if (tok_is(&section, "files")) {
            which = S_FILES;
        } else if (tok_is(&section, "symbols")) {
            which = S_SYMBOLS;
        } else if (tok_is(&section, "features")) {
            which = S_FEATURES;
        } else {
            if (tok_is(&section, "formats"))
                diag_error(&section.pos, "the %.*s section is not supported", (int)section.len,
                           section.text);
            else
                diag_error(&section.pos, "unknown section '%.*s'", (int)section.len, section.text);
            return false;
        }
        next(p);
        if (!expect(p, T_LBRACE, "'{'"))
            return false;
        while (p->tok.kind != T_RBRACE) {
            bool ok = which == S_FILES      ? parse_file(p)
                      : which == S_SYMBOLS  ? parse_symbol(p)
                      : which == S_FEATURES ? parse_feature(p)
                                            : parse_item(p, kind);
            if (!ok)
                return false;
        }
        next(p);
    }
    return true;
}

/* Skip to the end of an item, after an error that has been reported. */
static bool skip_item(Parser *p)
{
    while (p->tok.kind != T_SEMI && p->tok.kind != T_EOF && p->tok.kind != T_RBRACE &&
           p->tok.kind != T_ERROR)
        next(p);
    return expect(p, T_SEMI, "';'");
}

static void add_symbol(Config *cfg, StrId name, SrcPos pos, CfgSymKind kind, bool direct,
                       Expr *value)
{
    cfg->syms = xgrow(cfg->syms, &cfg->syms_cap, cfg->nsyms + 1, sizeof *cfg->syms);
    cfg->syms[cfg->nsyms++] = (CfgSymbol){ name, pos, kind, direct, value };
}

/* `name: type = export, value = expr, addrsize = direct;` in SYMBOLS. */
static bool parse_symbol(Parser *p)
{
    Config *cfg = p->cfg;
    if (p->tok.kind != T_IDENT)
        return expected(p, "a symbol name or '}'");
    StrId name = strpool_intern_n(&cfg->pool, p->tok.text, p->tok.len);
    SrcPos pos = p->tok.pos;
    next(p);
    if (!expect(p, T_COLON, "':'"))
        return false;
    for (size_t i = 0; i < cfg->nsyms; i++) {
        if (cfg->syms[i].name == name && cfg->syms[i].kind != CFG_SYM_DEFINE) {
            diag_error(&pos, "symbol '%s' is defined twice", strpool_str(&cfg->pool, name));
            diag_note(&cfg->syms[i].pos, "the first definition is here");
            p->failed = true;
        }
    }
    bool has_type = false, has_size = false;
    CfgSymKind kind = CFG_SYM_EXPORT;
    bool direct = false;
    Expr *value = NULL;
    while (p->tok.kind != T_SEMI) {
        if (p->tok.kind != T_IDENT) {
            expr_free(value);
            return expected(p, "an attribute or ';'");
        }
        Tok attr = p->tok;
        next(p);
        bool twice = false;
        if (tok_is(&attr, "type")) {
            twice = has_type;
            has_type = true;
            if (!expect(p, T_EQUALS, "'='")) {
                expr_free(value);
                return false;
            }
            if (tok_is(&p->tok, "export")) {
                kind = CFG_SYM_EXPORT;
            } else if (tok_is(&p->tok, "import")) {
                kind = CFG_SYM_IMPORT;
            } else if (tok_is(&p->tok, "weak")) {
                kind = CFG_SYM_WEAK;
            } else {
                expr_free(value);
                return expected(p, "export, import or weak");
            }
            next(p);
        } else if (tok_is(&attr, "value")) {
            twice = value != NULL;
            if (!expect(p, T_EQUALS, "'='")) {
                expr_free(value);
                return false;
            }
            Expr *e = parse_expr(p);
            if (!e) {
                expr_free(value);
                return false;
            }
            expr_free(value);
            value = e;
        } else if (tok_is(&attr, "addrsize")) {
            twice = has_size;
            has_size = true;
            if (!expect(p, T_EQUALS, "'='")) {
                expr_free(value);
                return false;
            }
            if (tok_is(&p->tok, "direct")) {
                direct = true;
            } else if (tok_is(&p->tok, "absolute") || tok_is(&p->tok, "abs")) {
                direct = false;
            } else {
                expr_free(value);
                return expected(p, "direct or absolute");
            }
            next(p);
        } else {
            diag_error(&attr.pos, "unknown symbol attribute '%.*s'", (int)attr.len, attr.text);
            p->failed = true;
            if (!skip_value(p)) {
                expr_free(value);
                return false;
            }
        }
        if (twice) {
            diag_error(&attr.pos, "'%.*s' is given twice", (int)attr.len, attr.text);
            p->failed = true;
        }
        if (p->tok.kind == T_COMMA)
            next(p);
    }
    next(p);
    const char *n = strpool_str(&cfg->pool, name);
    if (!has_type) {
        diag_error(&pos, "symbol '%s' needs a type (type = export, import or weak)", n);
        p->failed = true;
    } else if (kind == CFG_SYM_IMPORT && value) {
        diag_error(&pos, "symbol '%s' is imported, so it can't have a value", n);
        p->failed = true;
    } else if (kind != CFG_SYM_IMPORT && !value) {
        diag_error(&pos, "symbol '%s' needs a value (value = ...)", n);
        p->failed = true;
    }
    add_symbol(cfg, name, pos, kind, direct, value);
    return true;
}

/* `STARTADDRESS: default = $1000;` in FEATURES; others aren't supported. */
static bool parse_feature(Parser *p)
{
    Config *cfg = p->cfg;
    if (p->tok.kind != T_IDENT)
        return expected(p, "a feature name or '}'");
    Tok feature = p->tok;
    next(p);
    if (!expect(p, T_COLON, "':'"))
        return false;
    if (!tok_is(&feature, "startaddress")) {
        if (tok_is(&feature, "condes"))
            diag_error(&feature.pos, "the CONDES feature is not supported");
        else
            diag_error(&feature.pos, "unknown feature '%.*s'", (int)feature.len, feature.text);
        p->failed = true;
        return skip_item(p);
    }
    if (p->start_feature) {
        diag_error(&feature.pos, "STARTADDRESS is given twice");
        p->failed = true;
    }
    p->start_feature = true;
    bool has_default = false;
    while (p->tok.kind != T_SEMI) {
        if (p->tok.kind != T_IDENT)
            return expected(p, "an attribute or ';'");
        Tok attr = p->tok;
        next(p);
        if (!tok_is(&attr, "default")) {
            diag_error(&attr.pos, "unknown STARTADDRESS attribute '%.*s'", (int)attr.len,
                       attr.text);
            p->failed = true;
            if (!skip_value(p))
                return false;
        } else {
            if (has_default) {
                diag_error(&attr.pos, "'default' is given twice");
                p->failed = true;
            }
            has_default = true;
            if (!expect(p, T_EQUALS, "'='"))
                return false;
            SrcPos at = p->tok.pos;
            Expr *e = parse_expr(p);
            if (!e)
                return false;
            int32_t v;
            EvalStatus st = expr_eval(e, NULL, true, &v);
            expr_free(e);
            if (st == EVAL_UNKNOWN) {
                diag_error(&at, "the default start address must be a number");
                p->failed = true;
            } else if (st != EVAL_OK) {
                p->failed = true;
            } else if ((uint32_t)v > 0xFFFF) {
                diag_error(&at, "default must be at most $FFFF");
                p->failed = true;
            } else if (!cfg->start_address_set) {
                cfg->start_address = (uint32_t)v;
            }
        }
        if (p->tok.kind == T_COMMA)
            next(p);
    }
    next(p);
    if (!has_default) {
        diag_error(&feature.pos, "STARTADDRESS needs a default (default = address)");
        p->failed = true;
    }
    return true;
}

/* The memory area a segment names, now that every area is defined; false after reporting. */
static bool find_area(Parser *p, StrId name, const SrcPos *pos, size_t *index)
{
    const char *s = strpool_str(&p->cfg->pool, name);
    long m = config_find_memory(p->cfg, s);
    if (m < 0) {
        diag_error(pos, "there is no memory area '%s'", s);
        p->failed = true;
        return false;
    }
    *index = (size_t)m;
    return true;
}

/*
 * Find each segment's load and run areas, now that every area is
 * defined, and warn about what has no effect where it runs where it
 * loads, or doesn't load (as ld65 does).
 */
static void resolve_areas(Parser *p)
{
    Config *cfg = p->cfg;
    for (size_t i = 0; i < cfg->nsegs; i++) {
        CfgSegment *s = &cfg->segs[i];
        const struct SegAreas *a = &p->areas[i];
        if (a->load == 0 || !find_area(p, a->load, &a->load_pos, &s->load))
            continue;
        s->run = s->load;
        if (a->run != 0 && !find_area(p, a->run, &a->run_pos, &s->run))
            continue;
        const char *name = strpool_str(&cfg->pool, s->name);
        if (s->run == s->load && a->align_load)
            diag_warning(&s->pos, "segment '%s' runs in its load area, so align_load does "
                         "nothing", name);
        if (s->run != s->load && s->bss)
            diag_warning(&s->pos, "segment '%s' is bss, but it has a load area apart from its "
                         "run area (space is kept in both)", name);
    }
}

/* Check that each file in FILES is one that MEMORY writes. */
static void resolve_files(Parser *p)
{
    const Config *cfg = p->cfg;
    for (size_t i = 0; i < cfg->nfiles; i++) {
        const CfgFileFormat *f = &cfg->files[i];
        size_t m = 0;
        while (m < cfg->nmems && !same_file(cfg, f, &cfg->mems[m]))
            m++;
        if (m == cfg->nmems) {
            char name[256];
            describe_file(cfg, f, name, sizeof name);
            diag_error(&f->pos, "no memory area is written to %s%s",
                       f->file == CFG_FILE_OUTPUT ? "" : "file ", name);
            p->failed = true;
        }
    }
}

/* ------------------------------------------------------------------ */

void config_init(Config *cfg)
{
    memset(cfg, 0, sizeof *cfg);
    strpool_init(&cfg->pool);
    cfg->start_address = CFG_DEFAULT_START_ADDRESS;
}

void config_free(Config *cfg)
{
    strpool_free(&cfg->pool);
    free(cfg->mems);
    free(cfg->segs);
    free(cfg->files);
    for (size_t i = 0; i < cfg->nsyms; i++)
        expr_free(cfg->syms[i].value);
    free(cfg->syms);
    for (size_t i = 0; i < cfg->npending; i++)
        expr_free(cfg->pending[i].expr);
    free(cfg->pending);
    memset(cfg, 0, sizeof *cfg);
}

void config_define(Config *cfg, const char *name, int32_t value)
{
    add_symbol(cfg, strpool_intern(&cfg->pool, name), SRCPOS_NONE, CFG_SYM_DEFINE, false,
               expr_const(SRCPOS_NONE, value));
}

void config_set_start_address(Config *cfg, uint32_t address)
{
    cfg->start_address = address;
    cfg->start_address_set = true;
}

bool config_parse(Config *cfg, const char *name, const char *text, size_t len)
{
    Parser p;
    memset(&p, 0, sizeof p);
    p.cfg = cfg;
    p.text = text;
    p.len = len;
    p.file = srcfile_add(name);
    p.line = 1;

    bool ok = parse_sections(&p);
    if (ok) {
        resolve_areas(&p);
        resolve_files(&p);
    }
    free(p.areas);
    return ok && !p.failed;
}

bool config_read(Config *cfg, const char *path)
{
    StrBuf text = STRBUF_INIT;
    bool ok = read_file(path, &text) && config_parse(cfg, path, sb_cstr(&text), text.len);
    sb_free(&text);
    return ok;
}

long config_find_memory(const Config *cfg, const char *name)
{
    for (size_t i = 0; i < cfg->nmems; i++) {
        if (strcmp(strpool_str(&cfg->pool, cfg->mems[i].name), name) == 0)
            return (long)i;
    }
    return -1;
}

long config_find_segment(const Config *cfg, const char *name)
{
    for (size_t i = 0; i < cfg->nsegs; i++) {
        if (strcmp(strpool_str(&cfg->pool, cfg->segs[i].name), name) == 0)
            return (long)i;
    }
    return -1;
}

CfgFormat config_format(const Config *cfg, size_t m)
{
    for (size_t i = 0; i < cfg->nfiles; i++) {
        const CfgFileFormat *f = &cfg->files[i];
        if (f->has_format && same_file(cfg, f, &cfg->mems[m]))
            return f->format;
    }
    return CFG_FORMAT_BIN;
}
