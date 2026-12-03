/*
 * The asmb dialect: ASMB, TSC's 6809 assembler under FLEX, as
 * docs/PLAN.md describes it ("The asmb dialect (milestone 12)", and what
 * task 1 found ASMB to do). Fields are separated by blanks and an operand
 * has none (but in strings), so the comment is whatever follows the
 * operand.
 *
 * Expressions are ASMB's: its precedence, in 16 bits, unsigned. Each
 * expression's ca65 text is kept equal to ASMB's value in its low 16
 * bits (+, -, *, <<, &, | and ~ keep that by themselves), and is cut to
 * 16 bits with .loword where the high bits matter. Before /, >> and the
 * relations, that is wherever ca69's value may be outside $0000-$FFFF,
 * from the range each value is known to be in (an address's being
 * $0000-$FFFF). Where the value is used, it is where an operator makes it
 * so (*, <<, ~ and negation of what tr69 doesn't know): an address plus
 * or minus a constant is taken to stay in 16 bits, as in any sensible
 * source, and if it doesn't, ca69 reports the value out of range.
 *
 * Names are case-sensitive, and ASMB reads only their first 6
 * characters: each is written in full, and two spellings that ASMB takes
 * as one name are an error. The command line's &A, &B and &C (tr69's -D)
 * are substituted into each line as it is read; LIB's file is read
 * where it is named, and RPT repeats the next line. Macros are expanded
 * here, as ASMB expands them, with their IF-skips, EXITM and DUP.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/fileio.h"
#include "common/mem.h"
#include "common/opcodes.h"
#include "tr69/internal.h"

typedef TrLine Line;

static int at(const Line *l, size_t i)
{
    return tr_at(l, i);
}

static bool is_alpha(int c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

static bool is_digit(int c)
{
    return c >= '0' && c <= '9';
}

static bool is_alnum(int c)
{
    return is_alpha(c) || is_digit(c);
}

static bool is_name_char(int c)
{
    return is_alnum(c) || c == '_';
}

static bool is_blank(int c)
{
    return c == ' ' || c == '\t';
}

static size_t skip_blank(const Line *l, size_t i)
{
    while (is_blank(at(l, i)))
        i++;
    return i;
}

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

/* The number of characters of a name that ASMB reads. */
#define NAME_CHARS 6

/* The deepest that LIB's files nest in ASMB. */
#define LIB_DEPTH 12

/* The deepest that macro calls nest in tr69, and the most lines one expansion reads. */
#define CALL_DEPTH 64
#define EXPANSION_LINES 1000000

/* A macro's parameters, &0 (the call's label) to &9. */
#define PARAMS 10

/* A line's fields. */
typedef struct Fields {
    size_t label_end; /* the label is [0, label_end) */
    size_t op;        /* the mnemonic is [op, op_end) */
    size_t op_end;
    size_t operand;   /* the operand (and comment) runs from here to the end */
    char mnemonic[16]; /* in lower case; "" if too long */
} Fields;

/*
 * Split a line into fields; false for a comment line ('*' first, or
 * nothing but blanks). A label is whatever runs from column 1 to a blank
 * (checked by define()); the mnemonic is letters and digits.
 */
static bool split(const Line *l, Fields *f)
{
    memset(f, 0, sizeof *f);
    if (at(l, 0) == '*' || skip_blank(l, 0) >= l->n)
        return false;
    size_t i = 0;
    while (i < l->n && !is_blank(at(l, i)))
        i++;
    f->label_end = i;
    i = skip_blank(l, i);
    f->op = i;
    while (is_alnum(at(l, i)))
        i++;
    f->op_end = i;
    f->operand = skip_blank(l, i);
    size_t len = f->op_end - f->op;
    if (len < sizeof f->mnemonic) {
        for (size_t k = 0; k < len; k++)
            f->mnemonic[k] = (char)lower((unsigned char)l->s[f->op + k]);
        f->mnemonic[len] = '\0';
    }
    return true;
}

/* The state of a translation, across lines and passes. */

typedef struct Cond {
    bool active;  /* this branch's lines are assembled */
    bool taken;   /* a branch of this IF was (or is) assembled */
    bool outer;   /* the lines around the IF are assembled */
    bool in_else; /* the ELSE has been seen */
    bool emitted; /* tr69 can't tell: ca69 tests it, and both branches are translated */
    /* For an emitted IF: */
    size_t rec;   /* its index in Asmb.errs_only */
    bool asserts; /* its branches hold only ERRs, which become .asserts; else it is a .if */
    char *test;   /* ca69's expression whose value is IF's (IFN's is its negation) */
    bool term;    /* `test` is a term */
    bool negate;  /* IFN: the first branch is assembled when `test` is 0 */
} Cond;

typedef struct Asmb {
    bool second;  /* the second pass, which writes the translation */
    Cond *conds;
    size_t nconds;
    size_t condcap;
    unsigned emitted; /* how many of conds are emitted */
    /* For each emitted IF, in order (found in the first pass): whether its
       branches hold only ERRs, which ca69 can test once it knows the
       addresses, where it tests a .if as it reads it. */
    bool *errs_only;
    size_t nrecs;
    size_t reccap;
    size_t next_rec; /* the second pass's next emitted IF */
    /* The address, while tr69 can tell it: after an ORG, as far as lines
       whose sizes it doesn't work out (instructions and data), which only
       RMB moves on. Enough for names given to addresses by RMB, which an
       ORG or an IF can use. */
    bool loc_known;
    int32_t loc;
    bool line_known; /* the address at the start of the current line */
    int32_t line_loc;
    unsigned repeat;  /* RPT's count, for the next line */
    bool lib;         /* the line is a LIB: its file spec is [lib_at, lib_end) */
    size_t lib_at;
    size_t lib_end;
    bool transfer;    /* END has given the transfer address */
    unsigned depth;   /* how deep in LIB's files the line is (0: a file on the command line) */
    int dp;           /* the page SETDP gave (0 to start), or -1 for none */
    const char *params[3]; /* &A, &B and &C, from -D; NULL if not given */
    /* Macros: those defined (in this pass), the one whose lines are being
       read (recording, at macros[rec], within rec_nest MACROs of its own),
       and the calls being expanded, innermost last. */
    struct Macro *macros;
    size_t nmacros;
    size_t macrocap;
    bool recording;
    size_t rec;
    unsigned rec_nest;
    struct Call *calls;
    size_t ncalls;
    size_t callcap;
    SrcPos map_pos;   /* the outermost call's line, for the line map */
} Asmb;

/* A line of a macro's definition, and where it is. */
typedef struct MacroLine {
    char *s;
    size_t n;
    SrcPos pos;
} MacroLine;

/*
 * A macro: found by the first 6 characters of its name, in lower case
 * ("" for one whose definition is an error, which is never found), and
 * the lines of its definition but comments and blank lines, which ASMB
 * drops (and so doesn't count in an IF-skip; checked).
 */
typedef struct Macro {
    char key[NAME_CHARS + 1];
    char *name;
    SrcPos pos;       /* the MACRO line */
    MacroLine *lines;
    size_t nlines;
    size_t linecap;
} Macro;

/* A call being expanded, for the notes of messages from its lines. */
typedef struct Call {
    SrcPos pos;
    const char *name;
} Call;

static Asmb *state(Tr *t)
{
    return t->dialect;
}

/* Whether the current line is assembled (not in a branch ASMB skips). */
static bool active(Tr *t)
{
    Asmb *a = state(t);
    return !a->nconds || a->conds[a->nconds - 1].active;
}

/* Translating one line. */
typedef struct Ctx {
    Tr *t;
    const Line *l;
    const Fields *f;
    bool quiet; /* the first pass: no messages, no output */
} Ctx;

static size_t col(const Ctx *c, size_t off)
{
    return tr_column(c->l->s, off);
}

/*
 * Names. A symbol is found by its first 6 characters, and holds the
 * spelling first given to it (TrSym.out): its definition's, found in the
 * first pass, else that of its first use. Each is written in that
 * spelling: a use spelled otherwise, which ASMB takes as the same name,
 * is written as the definition is, with a warning (docs/PLAN.md, "The
 * asmb dialect (milestone 12)", question 3).
 */
static StrId key_of(Tr *t, const char *s, size_t len)
{
    return tr_intern(t, s, len < NAME_CHARS ? len : NAME_CHARS);
}

/* The symbol for the name at [i, i + len), and its spelling in `*spelled`. */
static StrId spelling(Ctx *c, size_t i, size_t len, StrId *spelled)
{
    Tr *t = c->t;
    StrId key = key_of(t, c->l->s + i, len);
    *spelled = tr_intern(t, c->l->s + i, len);
    TrSym *sym = tr_sym(t, key);
    if (!sym->out && !c->quiet)
        sym->out = *spelled;
    return key;
}

/* The symbol for a use of the name at [i, i + len). */
static StrId name_key(Ctx *c, size_t i, size_t len)
{
    Tr *t = c->t;
    StrId spelled;
    StrId key = spelling(c, i, len, &spelled);
    TrSym *sym = tr_sym(t, key);
    if (!c->quiet && sym->defined && sym->out != spelled)
        tr_warning(t, col(c, i), "'%s' is '%s' to ASMB, which reads only a name's first %d "
                   "characters: written as '%s'", strpool_str(&t->pool, spelled),
                   strpool_str(&t->pool, sym->out), NAME_CHARS,
                   strpool_str(&t->pool, sym->out));
    return key;
}

/* Expressions. */

typedef struct Ex {
    StrBuf text;  /* the ca65 expression */
    int prec;     /* ca65's level of its operator: 0 a term; 1 * / & << >>; 2 + - |; 3 the
                     comparisons */
    bool known;   /* the value is known to the translator */
    int32_t value; /* if known, ca69's value of `text`; ASMB's is its low 16 bits */
    int64_t lo;   /* the range of ca69's value ([value, value] if known) */
    int64_t hi;
    bool wide;    /* not known, and made by an operator that may take ca69's value outside
                     16 bits where ASMB's isn't, so that it is cut down where it is used */
    bool forward; /* uses a name defined later */
    bool star;    /* uses '*' */
    bool empty;   /* nothing was read */
    bool relation; /* a relation: `text` is "(a<b)*$FFFF" */
} Ex;

/* What ")*$FFFF" adds to a relation, which a .if needn't. */
#define ALL_ONES ")*$FFFF"

static void ex_init(Ex *e)
{
    memset(e, 0, sizeof *e);
    sb_init(&e->text);
}

static int32_t wrap(uint32_t v)
{
    return v <= INT32_MAX ? (int32_t)v : -(int32_t)(~v) - 1;
}

/* The range of ca69's value; past 32 bits, any 32-bit value. */
static void set_range(Ex *e, int64_t lo, int64_t hi)
{
    if (e->known) {
        lo = hi = e->value;
    } else if (lo < INT32_MIN || hi > INT32_MAX) {
        lo = INT32_MIN;
        hi = INT32_MAX;
    }
    e->lo = lo;
    e->hi = hi;
}

/* Whether ca69's value is surely ASMB's: in $0000-$FFFF. */
static bool in16(const Ex *e)
{
    return e->lo >= 0 && e->hi <= 0xFFFF;
}

/* Whether ca69's value is to be cut down where it is used, which takes `lo` to `hi`. */
static bool too_wide(const Ex *e, int64_t lo, int64_t hi)
{
    if (e->known)
        return e->value < lo || e->value > hi;
    return e->wide || e->hi < lo || e->lo > hi;
}

/* `e` as the term fn(e). */
static void wrap_in(Tr *t, Ex *e, const char *fn)
{
    StrBuf text = STRBUF_INIT;
    bool paren_already = e->prec == 0 && e->text.data[0] == '(';
    sb_printf(&text, paren_already ? "%s%s" : "%s(%s)", tr_directive(t, fn), sb_cstr(&e->text));
    sb_free(&e->text);
    e->text = text;
    e->prec = 0;
    e->relation = false;
}

/* Make ca69's value ASMB's 16 bits. */
static void fit16(Tr *t, Ex *e)
{
    if (in16(e))
        return;
    wrap_in(t, e, ".loword");
    e->value &= 0xFFFF;
    e->wide = false;
    set_range(e, 0, 0xFFFF);
}

/* ASMB's binary operators, by its precedence (a higher level binds tighter). */
typedef enum Op {
    OP_NONE, OP_SHL, OP_SHR, OP_MUL, OP_DIV, OP_ADD, OP_SUB, OP_EQ, OP_NE, OP_LT, OP_LE,
    OP_GT, OP_GE, OP_AND, OP_OR
} Op;

/* The level of the relations, which '!' takes its operand at. */
#define LEVEL_RELATION 2

static const struct {
    int level;       /* ASMB's */
    int prec;        /* ca65's, as in Ex */
    const char *ca65;
} ops[] = {
    [OP_NONE] = { 0, 0, "" },
    [OP_SHL] = { 5, 1, "<<" }, [OP_SHR] = { 5, 1, ">>" },
    [OP_MUL] = { 4, 1, "*" },  [OP_DIV] = { 4, 1, "/" },
    [OP_ADD] = { 3, 2, "+" },  [OP_SUB] = { 3, 2, "-" },
    [OP_EQ] = { 2, 3, "=" },   [OP_NE] = { 2, 3, "<>" },  [OP_LT] = { 2, 3, "<" },
    [OP_LE] = { 2, 3, "<=" },  [OP_GT] = { 2, 3, ">" },   [OP_GE] = { 2, 3, ">=" },
    [OP_AND] = { 0, 1, "&" },  [OP_OR] = { 0, 2, "|" },
};

/* The operator at `i`, and its length; OP_NONE if there is none. */
static Op read_op(const Line *l, size_t i, size_t *len)
{
    int c = at(l, i), n = at(l, i + 1);
    *len = 1;
    switch (c) {
    case '*': return OP_MUL;
    case '/': return OP_DIV;
    case '+': return OP_ADD;
    case '-': return OP_SUB;
    case '&': return OP_AND;
    case '|': return OP_OR;
    case '=': return OP_EQ;
    case '<':
        if (n == '<' || n == '=' || n == '>')
            *len = 2;
        return n == '<' ? OP_SHL : n == '=' ? OP_LE : n == '>' ? OP_NE : OP_LT;
    case '>':
        if (n == '>' || n == '=')
            *len = 2;
        return n == '>' ? OP_SHR : n == '=' ? OP_GE : OP_GT;
    default:
        return OP_NONE;
    }
}

static void paren(StrBuf *out, const Ex *e, bool need)
{
    if (need)
        sb_appendc(out, '(');
    sb_appendn(out, sb_cstr(&e->text), e->text.len);
    if (need)
        sb_appendc(out, ')');
}

static bool is_relation(Op op)
{
    return ops[op].level == LEVEL_RELATION;
}

/* ASMB's value of a relation between two 16-bit values: all ones if true. */
static int32_t relation(Op op, uint32_t x, uint32_t y)
{
    bool r = op == OP_EQ ? x == y : op == OP_NE ? x != y : op == OP_LT ? x < y
             : op == OP_LE ? x <= y : op == OP_GT ? x > y : x >= y;
    return r ? 0xFFFF : 0;
}

/* The smallest 2^n - 1 at least `v` (not negative). */
static int64_t ones_above(int64_t v)
{
    int64_t m = 0;
    while (m < v)
        m = m * 2 + 1;
    return m;
}

/* `e` op `r`, into `e`: ca65's text, parenthesized where ASMB groups otherwise. */
static void combine(Ctx *c, Ex *e, Op op, Ex *r)
{
    Tr *t = c->t;
    bool unsigned16 = op == OP_DIV || op == OP_SHR || is_relation(op);
    if (unsigned16) {
        fit16(t, e);
        fit16(t, r);
    }
    if (op == OP_SHL)
        fit16(t, r);
    bool known = e->known && r->known;
    StrBuf text = STRBUF_INIT;
    int prec = ops[op].prec;
    if (op == OP_DIV && r->known && r->value == 0) {
        /* ASMB's x/0 is $FFFF; ca69's is an error. */
        sb_append(&text, "$FFFF");
        prec = 0;
        known = true;
    } else {
        if (is_relation(op))
            sb_appendc(&text, '(');
        paren(&text, e, e->prec > prec);
        sb_append(&text, ops[op].ca65);
        paren(&text, r, r->prec >= prec);
        if (is_relation(op)) {
            sb_append(&text, ALL_ONES);
            prec = 1;
        }
    }
    sb_free(&e->text);
    e->text = text;
    e->prec = prec;

    int32_t x = e->value, y = r->value;
    uint32_t a = (uint32_t)x, b = (uint32_t)y;
    int64_t l1 = e->lo, h1 = e->hi, l2 = r->lo, h2 = r->hi;
    int64_t lo = 0, hi = 0xFFFF;
    bool wide = false;
    switch (op) {
    case OP_SHL:
        x = b >= 32 ? 0 : wrap(a << b);
        wide = true;
        if (l1 >= 0 && h2 < 32) {
            lo = l1 << l2;
            hi = h1 << h2;
        } else {
            lo = INT64_MIN;
            hi = INT64_MAX;
        }
        break;
    case OP_SHR:
        x = b >= 32 ? 0 : (int32_t)(a >> b);
        lo = h2 < 32 ? l1 >> h2 : 0;
        hi = h1 >> (l2 < 32 ? l2 : 31);
        break;
    case OP_MUL: {
        x = wrap(a * b);
        wide = true;
        int64_t p[4] = { l1 * l2, l1 * h2, h1 * l2, h1 * h2 };
        lo = hi = p[0];
        for (int k = 1; k < 4; k++) {
            lo = p[k] < lo ? p[k] : lo;
            hi = p[k] > hi ? p[k] : hi;
        }
        break;
    }
    case OP_DIV:
        x = y == 0 ? 0xFFFF : x == INT32_MIN && y == -1 ? x : x / y;
        lo = l2 > 0 ? l1 / h2 : 0;
        hi = l2 > 0 ? h1 / l2 : 0xFFFF;
        break;
    case OP_ADD:
    case OP_SUB:
        x = op == OP_ADD ? wrap(a + b) : wrap(a - b);
        lo = op == OP_ADD ? l1 + l2 : l1 - h2;
        hi = op == OP_ADD ? h1 + h2 : h1 - l2;
        wide = too_wide(e, -32768, 65535) || too_wide(r, -32768, 65535);
        break;
    case OP_AND:
        x = wrap(a & b);
        if (l1 >= 0 || l2 >= 0) {
            lo = 0;
            hi = l1 >= 0 && l2 >= 0 ? (h1 < h2 ? h1 : h2) : l1 >= 0 ? h1 : h2;
        } else {
            lo = INT64_MIN;
            hi = INT64_MAX;
        }
        wide = !in16(e) && !in16(r) && (e->wide || r->wide);
        break;
    case OP_OR:
        x = wrap(a | b);
        if (l1 >= 0 && l2 >= 0) {
            lo = l1 > l2 ? l1 : l2;
            hi = ones_above(h1 > h2 ? h1 : h2);
        } else {
            lo = INT64_MIN;
            hi = INT64_MAX;
        }
        wide = too_wide(e, 0, 0xFFFF) || too_wide(r, 0, 0xFFFF);
        break;
    case OP_EQ: case OP_NE: case OP_LT: case OP_LE: case OP_GT: case OP_GE:
        x = relation(op, a, b);
        break;
    case OP_NONE:
        break;
    }
    if (op == OP_DIV && r->known && r->value == 0)
        x = 0xFFFF;
    e->value = x;
    e->known = known;
    e->wide = !known && wide;
    set_range(e, lo, hi);
    e->forward = e->forward || r->forward;
    e->star = e->star || r->star;
    e->empty = false;
    e->relation = is_relation(op) && prec == 1;
}

static size_t binary(Ctx *c, size_t i, Ex *e, int level, uint32_t star_off);

/* Digits in base `base`; their value wraps at 32 bits, and `*big` says it passed 16. */
static size_t digits(const Line *l, size_t i, unsigned base, uint32_t *v, bool *big)
{
    *v = 0;
    *big = false;
    for (;; i++) {
        int ch = at(l, i);
        unsigned d = is_digit(ch)               ? (unsigned)(ch - '0')
                     : ch >= 'a' && ch <= 'f' ? (unsigned)(ch - 'a' + 10)
                     : ch >= 'A' && ch <= 'F' ? (unsigned)(ch - 'A' + 10)
                                              : 99;
        if (d >= base)
            return i;
        *v = *v * base + d;
        if (*v > 0xFFFF)
            *big = true;
    }
}

/*
 * A term: a name, a number, '*', a character, or an expression in
 * parentheses, after at most one sign. `star_off` is how far ca69's '*'
 * is past ASMB's at this point (in a data list).
 */
static size_t primary(Ctx *c, size_t i, Ex *e, uint32_t star_off)
{
    const Line *l = c->l;
    Tr *t = c->t;
    StrBuf *out = &e->text;
    int ch = at(l, i);
    e->prec = 0;
    e->known = true;
    uint32_t v = 0;
    bool big;
    if (is_alpha(ch) || ch == '_') {
        size_t end = i;
        while (is_name_char(at(l, end)))
            end++;
        StrId key = name_key(c, i, end - i);
        TrSym *s = tr_sym(t, key);
        if (!s->defined && !c->quiet)
            tr_error(t, col(c, i), "'%.*s' is not defined", (int)(end - i), l->s + i);
        const char *name = s->out ? strpool_str(&t->pool, s->out) : NULL;
        if (!s->seen)
            e->forward = true;
        e->known = s->seen && s->known;
        v = (uint32_t)s->value;
        e->lo = s->ranged ? s->lo : 0;
        e->hi = s->ranged ? s->hi : 0xFFFF;
        if (name)
            sb_append(out, name);
        else
            sb_appendn(out, l->s + i, end - i);
        i = end;
    } else if (is_digit(ch) || ch == '$' || ch == '%' || ch == '@') {
        unsigned base = ch == '$' ? 16 : ch == '%' ? 2 : ch == '@' ? 8 : 10;
        size_t start = is_digit(ch) ? i : i + 1;
        size_t end = digits(l, start, base, &v, &big);
        /* ASMB keeps 16 bits; ca65 has no octal. */
        v &= 0xFFFF;
        if (end == start)
            sb_append(out, "0");
        else if (big || base == 8)
            sb_printf(out, "$%X", (unsigned)v);
        else
            sb_appendn(out, l->s + i, end - i);
        i = end;
    } else if (ch == '*') {
        i++;
        e->known = state(t)->line_known;
        v = (uint32_t)state(t)->line_loc;
        e->star = true;
        e->lo = 0;
        e->hi = 0xFFFF;
        if (star_off)
            sb_printf(out, "(*-%u)", (unsigned)star_off);
        else
            sb_appendc(out, '*');
    } else if (ch == '\'') {
        /* The character after the quote; at the end of the line, the
           carriage return that ends it. */
        i++;
        v = i < l->n ? (uint32_t)at(l, i) : 0x0D;
        if (i < l->n)
            i++;
        if (v >= 0x20 && v < 0x7F && v != '\'' && v != '\\')
            sb_printf(out, "'%c'", (char)v);
        else
            sb_printf(out, "$%02X", (unsigned)v);
    } else if (ch == '(') {
        size_t open = i;
        Ex in;
        i = binary(c, i + 1, &in, 0, star_off);
        if (at(l, i) == ')')
            i++;
        else if (!c->quiet)
            tr_error(t, col(c, i), "')' expected, to close the '(' at column %lu",
                     (unsigned long)col(c, open) + 1);
        sb_printf(out, "(%s)", sb_cstr(&in.text));
        e->known = in.known;
        e->wide = in.wide;
        e->lo = in.lo;
        e->hi = in.hi;
        e->forward = in.forward;
        e->star = in.star;
        v = (uint32_t)in.value;
        sb_free(&in.text);
    } else {
        if (!c->quiet) {
            if (i >= l->n || is_blank(ch))
                tr_error(t, col(c, i), "a value is needed here");
            else
                tr_error(t, col(c, i), "ASMB can't read a value at '%c'", ch);
        }
        e->known = false;
        e->empty = true;
        sb_appendc(out, '0');
    }
    e->value = wrap(v);
    set_range(e, e->lo, e->hi);
    return i;
}

/*
 * A term with what comes before it: one sign, or '!', which takes as its
 * operand everything after it that binds at least as tightly as the
 * relations (so !1+1 is !(1+1), and 1+!0+1 is 1+!(0+1)).
 */
static size_t term(Ctx *c, size_t i, Ex *e, uint32_t star_off)
{
    const Line *l = c->l;
    int ch = at(l, i);
    if (ch != '!' && ch != '-' && ch != '+')
        return primary(c, i, e, star_off);
    Ex r;
    if (ch == '!') {
        i = binary(c, i + 1, &r, LEVEL_RELATION, star_off);
    } else {
        int next = at(l, i + 1);
        if ((next == '!' || next == '-' || next == '+') && !c->quiet)
            tr_error(c->t, col(c, i + 1), "ASMB takes one sign before a value");
        ex_init(&r);
        i = primary(c, i + 1, &r, star_off);
    }
    StrBuf *out = &e->text;
    if (ch != '+') {
        sb_appendc(out, ch == '!' ? '~' : '-');
        paren(out, &r, r.prec > 0);
    } else {
        sb_appendn(out, sb_cstr(&r.text), r.text.len);
    }
    e->prec = ch == '+' ? r.prec : 0;
    e->known = r.known;
    e->value = ch == '+' ? r.value : ch == '-' ? wrap(0u - (uint32_t)r.value) : ~r.value;
    e->wide = ch == '+' ? r.wide : !r.known;
    if (ch == '+')
        set_range(e, r.lo, r.hi);
    else if (ch == '-')
        set_range(e, -r.hi, -r.lo);
    else
        set_range(e, -r.hi - 1, -r.lo - 1);
    e->forward = r.forward;
    e->star = r.star;
    e->empty = r.empty;
    sb_free(&r.text);
    return i;
}

/*
 * Terms and operators whose operators bind at least as tightly as
 * `level`, from `i`, into `e` (initialized here). There are no blanks in
 * an expression: it ends at what isn't an operator.
 */
static size_t binary(Ctx *c, size_t i, Ex *e, int level, uint32_t star_off)
{
    const Line *l = c->l;
    ex_init(e);
    i = term(c, i, e, star_off);
    for (;;) {
        size_t len;
        Op op = read_op(l, i, &len);
        if (op == OP_NONE || ops[op].level < level)
            return i;
        Ex r;
        i = binary(c, i + len, &r, ops[op].level + 1, star_off);
        combine(c, e, op, &r);
        sb_free(&r.text);
    }
}

static size_t expr(Ctx *c, size_t i, Ex *e, uint32_t star_off)
{
    return binary(c, i, e, 0, star_off);
}

/* An 8-bit value: ASMB keeps the low byte of any value; ca69 takes -128 to 255. */
static void put_byte(Ctx *c, StrBuf *out, Ex *e)
{
    if (!e->known || e->value < -128 || e->value > 255)
        wrap_in(c->t, e, ".lobyte");
    sb_appendn(out, sb_cstr(&e->text), e->text.len);
}

/* A 16-bit value: ASMB keeps 16 bits; ca69 takes -32768 to 65535. */
static void put_word(Ctx *c, StrBuf *out, Ex *e)
{
    if (too_wide(e, -32768, 65535))
        wrap_in(c->t, e, ".loword");
    sb_appendn(out, sb_cstr(&e->text), e->text.len);
}

/* An address: 16 bits, as ASMB keeps them. */
static void put_address(Ctx *c, StrBuf *out, Ex *e)
{
    if (too_wide(e, 0, 0xFFFF))
        wrap_in(c->t, e, ".loword");
    sb_appendn(out, sb_cstr(&e->text), e->text.len);
}

/* Writing a statement: its label, mnemonic and operand, and the comment from `rest`. */

static void put_label(Ctx *c)
{
    if (!c->f->label_end)
        return;
    tr_block(c->t);
    tr_define(c->t, key_of(c->t, c->l->s, c->f->label_end), false);
}

static void put_comment(Ctx *c, size_t rest)
{
    rest = skip_blank(c->l, rest);
    if (rest < c->l->n)
        tr_comment(c->t, col(c, rest), c->l->s + rest, c->l->n - rest);
}

/*
 * After an operand ending at `rest`, the rest of the line is comment,
 * after a blank. Anything else right after the operand is an error to
 * ASMB.
 */
static size_t check_end(Ctx *c, size_t rest)
{
    int ch = at(c->l, rest);
    if (ch && !is_blank(ch) && !c->quiet)
        tr_error(c->t, col(c, rest), "ASMB can't read the operand from '%c'", ch);
    return rest;
}

static void statement(Ctx *c, const char *op, const char *operand, size_t rest)
{
    tr_block(c->t);
    put_label(c);
    tr_field(c->t, col(c, c->f->op), op);
    if (operand && *operand)
        tr_field(c->t, col(c, c->f->operand), operand);
    put_comment(c, rest);
    tr_end_line(c->t);
}

/* The line, as a comment: for directives that make nothing, and lines ASMB skips. */
static void line_as_comment(Tr *t, const Line *l)
{
    if (!l->n) {
        tr_end_line(t);
        return;
    }
    int c0 = at(l, 0);
    if (c0 == '*' || is_blank(c0)) {
        /* ';' in its first column keeps the rest where it was. */
        tr_append(t, ";", 1);
        tr_append(t, l->s + 1, l->n - 1);
    } else {
        tr_comment(t, 0, l->s, l->n);
    }
    tr_end_line(t);
}

/* A directive written as a comment: the label stays, the rest is comment. */
static void as_comment(Ctx *c)
{
    put_label(c);
    tr_comment(c->t, col(c, c->f->op), c->l->s + c->f->op, c->l->n - c->f->op);
    tr_end_line(c->t);
}

/*
 * Whether the label is a name ASMB reads: a letter or '_' (which the
 * manual leaves out, but ASMB takes), then letters, digits and '_'.
 */
static bool good_label(const Line *l, size_t len)
{
    if (!is_alpha(at(l, 0)) && at(l, 0) != '_')
        return false;
    for (size_t i = 1; i < len; i++) {
        if (!is_name_char(at(l, i)))
            return false;
    }
    return true;
}

/* A label's definition: its symbol, or 0 (reported) if it can't be one. */
static StrId define(Ctx *c, bool variable)
{
    const Line *l = c->l;
    Tr *t = c->t;
    size_t len = c->f->label_end;
    if (!good_label(l, len)) {
        tr_error(t, 0, "ASMB can't read the label '%.*s': a label is a letter or '_', then "
                 "letters, digits and '_'", (int)len, l->s);
        return 0;
    }
    if (state(t)->emitted) {
        tr_error(t, 0, "tr69 needs to know the condition of the IF around '%.*s', which it "
                 "defines", (int)len, l->s);
        return 0;
    }
    StrId spelled;
    StrId key = spelling(c, 0, len, &spelled);
    TrSym *s = tr_sym(t, key);
    bool again = s->seen && !(variable && s->variable);
    if (s->out != spelled && (again || !variable)) {
        tr_error(t, 0, "'%.*s' is defined twice: ASMB reads only a name's first %d characters, "
                 "and takes it as '%s'", (int)len, l->s, NAME_CHARS,
                 strpool_str(&t->pool, s->out));
        return 0;
    }
    if (again) {
        tr_error(t, 0, "'%.*s' is defined twice", (int)len, l->s);
        return 0;
    }
    if (s->out != spelled)
        tr_warning(t, 0, "'%.*s' is '%s' to ASMB, which reads only a name's first %d "
                   "characters: written as '%s'", (int)len, l->s,
                   strpool_str(&t->pool, s->out), NAME_CHARS, strpool_str(&t->pool, s->out));
    s->seen = true;
    s->variable = variable;
    Asmb *a = state(t);
    s->known = a->line_known;
    s->value = a->line_loc;
    s->ranged = true;
    s->lo = 0;
    s->hi = 0xFFFF;
    return key;
}

/* A value ASMB needs to know when it reads the line (tr69 does too). */
static bool known_value(Ctx *c, const Ex *e, const char *what)
{
    if (e->forward || !e->known) {
        if (!c->quiet)
            tr_error(c->t, col(c, c->f->operand), "tr69 needs to know %s's value: write it with "
                 "numbers, characters, and names defined before it", what);
        return false;
    }
    return true;
}

/* Bytes as a .byte operand: printable runs in strings, the others in hex. */
static void put_bytes(StrBuf *operand, const unsigned char *b, size_t n)
{
    bool in_string = false;
    for (size_t k = 0; k < n; k++) {
        bool plain = b[k] >= 0x20 && b[k] < 0x7F && b[k] != '"';
        if (plain && !in_string) {
            sb_append(operand, operand->len ? ", \"" : "\"");
            in_string = true;
        } else if (!plain) {
            if (in_string)
                sb_appendc(operand, '"');
            in_string = false;
            sb_printf(operand, "%s$%02X", operand->len ? ", " : "", b[k]);
        }
        if (plain)
            sb_appendc(operand, (char)b[k]);
    }
    if (in_string)
        sb_appendc(operand, '"');
}

/*
 * FCB, FDB and FCC: items separated by commas. FCB's and FDB's are
 * values; FCC's are strings, between a delimiter and the next, and
 * values that start with a letter, a digit or '$'.
 */
static void data_list(Ctx *c, int size, bool fcc)
{
    const Line *l = c->l;
    StrBuf operand = STRBUF_INIT, item = STRBUF_INIT;
    size_t i = c->f->operand;
    uint32_t offset = 0; /* bytes before this item */
    for (;;) {
        int ch = at(l, i);
        sb_clear(&item);
        if (fcc && i < l->n && !is_alnum(ch) && ch != '$') {
            size_t start = ++i;
            while (i < l->n && at(l, i) != ch)
                i++;
            if (i >= l->n && !c->quiet)
                tr_error(c->t, col(c, start - 1), "the string has no closing '%c'", ch);
            put_bytes(&item, (const unsigned char *)l->s + start, i - start);
            offset += (uint32_t)(i - start);
            if (i < l->n)
                i++;
        } else {
            Ex e;
            i = expr(c, i, &e, offset);
            if (size == 1)
                put_byte(c, &item, &e);
            else
                put_word(c, &item, &e);
            sb_free(&e.text);
            offset += (uint32_t)size;
        }
        /* An empty string makes no item. */
        if (item.len) {
            if (operand.len)
                sb_append(&operand, ", ");
            sb_appendn(&operand, sb_cstr(&item), item.len);
        }
        if (at(l, i) != ',')
            break;
        i++;
    }
    i = check_end(c, i);
    if (!operand.len) {
        as_comment(c);
    } else {
        tr_block(c->t)->bytes = true;
        statement(c, tr_directive(c->t, size == 1 ? ".byte" : ".word"), sb_cstr(&operand), i);
    }
    sb_free(&operand);
    sb_free(&item);
}

static void org(Ctx *c)
{
    Ex e;
    size_t i = expr(c, c->f->operand, &e, 0);
    if (known_value(c, &e, "ORG")) {
        fit16(c->t, &e);
        i = check_end(c, i);
        tr_org(c->t, (uint32_t)e.value);
        statement(c, tr_directive(c->t, ".org"), sb_cstr(&e.text), i);
    }
    sb_free(&e.text);
}

/* `name = value` (or `name .set value`), and the comment from `rest`. */
static void assign(Ctx *c, StrId key, bool variable, const char *value, size_t rest)
{
    Tr *t = c->t;
    if (variable) {
        tr_field(t, 0, tr_name(t, key));
        tr_field(t, col(c, c->f->op), tr_directive(t, ".set"));
    } else {
        tr_define(t, key, true);
        tr_field(t, col(c, c->f->op), "=");
    }
    tr_field(t, col(c, c->f->operand), value);
    put_comment(c, rest);
    tr_end_line(t);
}

/*
 * EQU and SET: `name = value`. A name SET more than once (in the lines
 * assembled) is a variable, `.set`, whose value ca69 must know on its
 * line: it may use '*', but no name defined later.
 */
static void equ(Ctx *c, bool set)
{
    Tr *t = c->t;
    if (!c->f->label_end) {
        tr_error(t, col(c, c->f->op), "%s needs a label", set ? "SET" : "EQU");
        return;
    }
    Ex e;
    size_t i = expr(c, c->f->operand, &e, 0);
    bool variable = set && tr_sym(t, key_of(t, c->l->s, c->f->label_end))->defs > 1;
    StrId key;
    if (variable && e.forward) {
        tr_error(t, col(c, c->f->operand), "a name SET more than once needs a value of "
                 "numbers, characters, '*', and names defined before it");
    } else if ((key = define(c, variable)) != 0) {
        i = check_end(c, i);
        /* A value cut down where it is used is cut down here, once. */
        if (too_wide(&e, -32768, 65535) && !e.known)
            fit16(t, &e);
        TrSym *s = tr_sym(t, key);
        s->known = e.known && !e.forward;
        s->value = e.value;
        s->lo = (int32_t)e.lo;
        s->hi = (int32_t)e.hi;
        if (e.star)
            tr_block(t);
        assign(c, key, variable, sb_cstr(&e.text), i);
    }
    sb_free(&e.text);
}

/* Registers. */

enum { R_D, R_X, R_Y, R_U, R_S, R_PCR, R_PC, R_A, R_B, R_CC, R_DP, R_NONE };
static const char *const reg_names[] = { "d", "x", "y", "u", "s", "pcr", "pc",
                                          "a", "b", "cc", "dp" };
/* Each register's bit in PSHS's and PULS's postbyte. */
static const uint8_t reg_bits[] = { 0x06, 0x10, 0x20, 0x40, 0x40, 0x80, 0x80,
                                     0x02, 0x04, 0x01, 0x08 };

/* The register named at `i` (a whole name, in any case), or R_NONE. */
static int regnum(const Line *l, size_t i, size_t *len)
{
    for (int r = 0; r < R_NONE; r++) {
        size_t n = strlen(reg_names[r]), k = 0;
        while (k < n && lower(at(l, i + k)) == reg_names[r][k])
            k++;
        if (k == n && !is_name_char(at(l, i + n))) {
            *len = n;
            return r;
        }
    }
    *len = 0;
    return R_NONE;
}

/*
 * REG: a register list as a value, $DD and PSHS's postbyte for the
 * list, as ASMB makes it (for PSHS #NAME).
 */
static void reg(Ctx *c)
{
    Tr *t = c->t;
    const Line *l = c->l;
    if (!c->f->label_end) {
        tr_error(t, col(c, c->f->op), "REG needs a label");
        return;
    }
    size_t i = c->f->operand;
    unsigned bits = 0;
    for (;;) {
        size_t len;
        int r = regnum(l, i, &len);
        if (r == R_NONE || r == R_PCR) {
            tr_error(t, col(c, i), "a register that can be pushed or pulled is needed here");
            return;
        }
        bits |= reg_bits[r];
        i += len;
        if (at(l, i) != ',')
            break;
        i++;
    }
    i = check_end(c, i);
    StrId key = define(c, false);
    if (!key)
        return;
    TrSym *s = tr_sym(t, key);
    s->known = true;
    s->value = (int32_t)(0xDD00 | bits);
    /* $DD00 to $DDFF, but sized for any value: GCC 15 can't tell. */
    char value[sizeof "$FFFFFFFF"];
    snprintf(value, sizeof value, "$%04X", (unsigned)s->value);
    StrBuf comment = STRBUF_INIT;
    sb_printf(&comment, "; REG %.*s", (int)(i - c->f->operand), l->s + c->f->operand);
    size_t rest = skip_blank(l, i);
    if (rest < l->n)
        sb_printf(&comment, " %.*s", (int)(l->n - rest), l->s + rest);
    tr_define(t, key, true);
    tr_field(t, col(c, c->f->op), "=");
    tr_field(t, col(c, c->f->operand), value);
    tr_comment(t, col(c, rest), sb_cstr(&comment), comment.len);
    tr_end_line(t);
    sb_free(&comment);
}

/* RMB: space, uninitialized. */
static void rmb(Ctx *c)
{
    Ex n;
    size_t i = expr(c, c->f->operand, &n, 0);
    if (known_value(c, &n, "RMB")) {
        fit16(c->t, &n);
        i = check_end(c, i);
        tr_block(c->t)->space = true;
        statement(c, tr_directive(c->t, ".res"), sb_cstr(&n.text), i);
    }
    sb_free(&n.text);
}

/* END [address]: the transfer address, as the symbol that ld69's -e names. */
static void end(Ctx *c)
{
    Tr *t = c->t;
    Asmb *a = state(t);
    size_t i = c->f->operand;
    /* END in a LIB's file is ignored, as is END without an address. */
    if (a->depth || i >= c->l->n) {
        as_comment(c);
        return;
    }
    Ex e;
    i = expr(c, i, &e, 0);
    i = check_end(c, i);
    if (a->transfer) {
        tr_error(t, col(c, c->f->operand), "a second transfer address (an earlier END gave one)");
    } else {
        a->transfer = true;
        t->transfer = true;
        if (too_wide(&e, 0, 0xFFFF))
            wrap_in(t, &e, ".loword");
        if (e.star)
            tr_block(t);
        tr_define_name(t, TR_TRANSFER, true);
        tr_field(t, col(c, c->f->op), "=");
        tr_field(t, col(c, c->f->operand), sb_cstr(&e.text));
        StrBuf comment = STRBUF_INIT;
        sb_append(&comment, "; END: the transfer address");
        size_t rest = skip_blank(c->l, i);
        if (rest < c->l->n)
            sb_printf(&comment, "; %.*s", (int)(c->l->n - rest), c->l->s + rest);
        tr_comment(t, col(c, i) + 1, sb_cstr(&comment), comment.len);
        tr_end_line(t);
        sb_free(&comment);
        StrBuf sb = STRBUF_INIT;
        sb_printf(&sb, "%s %s", tr_directive(t, ".export"), TR_TRANSFER);
        tr_field(t, t->indent, sb_cstr(&sb));
        tr_end_line(t);
        sb_free(&sb);
    }
    sb_free(&e.text);
}

/*
 * SETDP [page]: ASMB's direct page, ca69's .setdp, under which ca69
 * chooses direct addressing as ASMB does. Without a page, ASMB has no
 * direct addressing: a comment, and tr69 forces extended addressing
 * (memory_prefix).
 */
static void setdp(Ctx *c)
{
    Tr *t = c->t;
    size_t i = c->f->operand;
    if (i >= c->l->n) {
        state(t)->dp = -1;
        as_comment(c);
        return;
    }
    Ex e;
    i = expr(c, i, &e, 0);
    check_end(c, i);
    if (known_value(c, &e, "SETDP")) {
        /* ASMB takes the page's low byte. */
        int dp = (int)(e.value & 0xFF);
        state(t)->dp = dp;
        if (c->f->label_end && !define(c, false)) {
            sb_free(&e.text);
            return;
        }
        put_label(c);
        char page[16];
        snprintf(page, sizeof page, "$%02X", (unsigned)dp);
        StrBuf text = STRBUF_INIT;
        sb_printf(&text, "%s %s", tr_directive(t, ".setdp"),
                  e.value == dp ? sb_cstr(&e.text) : page);
        tr_field(t, col(c, c->f->op), sb_cstr(&text));
        put_comment(c, i);
        tr_end_line(t);
        sb_free(&text);
    }
    sb_free(&e.text);
}

/* `test`, or its negation, into `out`. */
static void put_test(StrBuf *out, const Cond *k, bool negate)
{
    if (negate) {
        sb_append(out, k->term ? "!" : "!(");
        sb_append(out, k->test);
        if (!k->term)
            sb_appendc(out, ')');
    } else {
        sb_append(out, k->test);
    }
}

/* The innermost emitted IF, if there is one. */
static const Cond *emitted_if(const Asmb *a)
{
    for (size_t k = a->nconds; k > 0; k--) {
        if (a->conds[k - 1].emitted)
            return &a->conds[k - 1];
    }
    return NULL;
}

/*
 * ERR message: the message, as ca69's .error; in an emitted IF whose
 * branches hold only ERRs, as a .assert that its branch isn't taken.
 */
static void err(Ctx *c)
{
    const Line *l = c->l;
    StrBuf sb = STRBUF_INIT;
    const Cond *k = emitted_if(state(c->t));
    if (k && k->asserts) {
        /* The ERR's branch is taken when the test is true, in IF's first
           branch, or false, in its ELSE (and the other way for IFN). */
        sb_printf(&sb, "%s ", tr_directive(c->t, ".assert"));
        put_test(&sb, k, k->in_else == k->negate);
        sb_printf(&sb, ", %s, \"", tr_directive(c->t, "error"));
    } else {
        sb_printf(&sb, "%s \"", tr_directive(c->t, ".error"));
    }
    size_t n = l->n;
    while (n > c->f->operand && is_blank(at(l, n - 1)))
        n--;
    /* ca69's strings have no '"'. */
    for (size_t i = c->f->operand; i < n; i++)
        sb_appendc(&sb, at(l, i) == '"' ? '\'' : (char)at(l, i));
    sb_appendc(&sb, '"');
    tr_block(c->t);
    put_label(c);
    tr_field(c->t, col(c, c->f->op), sb_cstr(&sb));
    tr_end_line(c->t);
    sb_free(&sb);
}

/* Instructions. */

static bool index_reg(int r)
{
    return r == R_X || r == R_Y || r == R_U || r == R_S;
}

/*
 * The prefix for a direct or extended address that makes ca69 choose
 * what ASMB does, where ca69's page is ASMB's (SETDP's .setdp): '>' for
 * a name defined later (extended, as ASMB's first pass sizes it), and
 * wherever SETDP has turned direct addressing off, '<' included.
 * Otherwise ca69 chooses as ASMB does. `prefix` is the source's, '<',
 * '>' or 0.
 */
static char memory_prefix(int dp, char prefix, const Ex *e, const Opcode *op)
{
    if (prefix == '>' || (prefix == '<' && dp >= 0) || op->mem[MEM_EXT] == OPCODE_NONE)
        return prefix;
    return dp < 0 || e->forward ? '>' : 0;
}

/*
 * An indexed offset, which ASMB takes as 16 bits, signed: $FFFF,X is
 * -1,X (5 bits). ca69's value is made the same.
 */
static void put_offset(Ctx *c, StrBuf *out, Ex *e)
{
    if (e->known) {
        int32_t v = e->value & 0xFFFF;
        int32_t sv = v >= 0x8000 ? v - 0x10000 : v;
        if (sv != e->value) {
            if (e->value != v)
                wrap_in(c->t, e, ".loword");
            if (sv < 0) {
                StrBuf text = STRBUF_INIT;
                paren(&text, e, e->prec > 2);
                sb_append(&text, "-$10000");
                sb_free(&e->text);
                e->text = text;
                e->prec = 2;
            }
            e->value = sv;
            set_range(e, sv, sv);
        }
    }
    put_word(c, out, e);
}

/*
 * ",R+", ",--R" and the like, from the register at `i`; appends them to
 * `out` and returns where they end.
 */
static size_t auto_step(Ctx *c, size_t i, bool indirect, StrBuf *out)
{
    const Line *l = c->l;
    size_t len;
    sb_appendc(out, ',');
    unsigned dec = 0, inc = 0;
    while (at(l, i) == '-' && dec < 2) {
        dec++;
        i++;
    }
    size_t reg = i;
    if (!index_reg(regnum(l, i, &len))) {
        tr_error(c->t, col(c, i), "an index register (X, Y, U or S) is needed here");
        return l->n;
    }
    i += len;
    if (!dec) {
        while (at(l, i) == '+' && inc < 2) {
            inc++;
            i++;
        }
    }
    if (indirect && (dec == 1 || inc == 1))
        tr_error(c->t, col(c, reg), "an indirect operand increments or decrements by 2 only");
    for (unsigned k = 0; k < dec; k++)
        sb_appendc(out, '-');
    sb_appendn(out, l->s + reg, len);
    for (unsigned k = 0; k < inc; k++)
        sb_appendc(out, '+');
    return i;
}

/* A memory operand: immediate, direct, extended, indexed or indirect. */
static size_t memory(Ctx *c, const Opcode *op, size_t i, StrBuf *out)
{
    const Line *l = c->l;
    Tr *t = c->t;
    bool indirect = at(l, i) == '[';
    if (indirect) {
        sb_appendc(out, '[');
        i++;
    }
    size_t len;
    int r = regnum(l, i, &len);
    int after = at(l, i + len);
    if (index_reg(r) && (!after || is_blank(after) || (indirect && after == ']'))) {
        /* An index register alone, "X", is ",X" (as in the 6800's sources). */
        sb_appendc(out, ',');
        sb_appendn(out, l->s + i, len);
        i += len;
    } else if ((r == R_A || r == R_B || r == R_D) && at(l, i + len) == ',') {
        /* An accumulator offset. */
        size_t reg = i + len + 1;
        size_t rlen;
        if (!index_reg(regnum(l, reg, &rlen))) {
            tr_error(t, col(c, reg), "an index register (X, Y, U or S) is needed here");
            return l->n;
        }
        sb_appendn(out, l->s + i, len);
        sb_appendc(out, ',');
        sb_appendn(out, l->s + reg, rlen);
        i = reg + rlen;
    } else if (at(l, i) == ',') {
        i = auto_step(c, i + 1, indirect, out);
    } else if (at(l, i) == '#') {
        if (indirect || op->mem[MEM_IMM] == OPCODE_NONE) {
            tr_error(t, col(c, i), "'%s' has no immediate form", op->name);
            return l->n;
        }
        Ex e;
        i = expr(c, i + 1, &e, 0);
        sb_appendc(out, '#');
        if (op->imm_size == 1)
            put_byte(c, out, &e);
        else
            put_word(c, out, &e);
        sb_free(&e.text);
    } else {
        char prefix = 0;
        if (at(l, i) == '<' || at(l, i) == '>')
            prefix = (char)at(l, i++);
        size_t pre = i;
        Ex e;
        i = expr(c, i, &e, 0);
        if (at(l, i) == ',') {
            size_t reg = i + 1;
            int base = regnum(l, reg, &len);
            bool zero = e.known && !e.forward && e.value == 0 && !prefix;
            if (zero && (at(l, reg) == '-' || at(l, reg + len) == '+')) {
                /* "0,X+" and the like are ",X+". */
                i = auto_step(c, reg, indirect, out);
            } else if (index_reg(base) || base == R_PC || base == R_PCR) {
                /* A name defined later makes a 16-bit offset, as in ASMB's first pass. */
                if (!prefix && e.forward)
                    prefix = '>';
                if (prefix)
                    sb_appendc(out, prefix);
                if (base == R_PCR)
                    put_address(c, out, &e);
                else
                    put_offset(c, out, &e);
                sb_appendc(out, ',');
                sb_appendn(out, l->s + reg, len);
                i = reg + len;
            } else {
                tr_error(t, col(c, reg), "an index register (X, Y, U, S, PC or PCR) is needed "
                         "here");
                sb_free(&e.text);
                return l->n;
            }
        } else if (!indirect && op->mem[MEM_DIR] == OPCODE_NONE &&
                   op->mem[MEM_EXT] == OPCODE_NONE) {
            tr_error(t, col(c, pre), "'%s' needs an indexed operand", op->name);
            sb_free(&e.text);
            return l->n;
        } else if (indirect) {
            /* Extended indirect: always 16 bits. */
            put_address(c, out, &e);
        } else {
            int dp = state(t)->dp;
            prefix = memory_prefix(dp, prefix, &e, op);
            if (prefix == '<' && dp > 0 && e.known && ((e.value >> 8) & 0xFF) != dp) {
                /* ASMB keeps the low byte of an address outside its page,
                   which ca69's .setdp rejects: the address in the page. */
                tr_warning(t, col(c, pre), "ASMB keeps the low byte of $%04X, outside its "
                           "direct page", (unsigned)(e.value & 0xFFFF));
                wrap_in(t, &e, ".lobyte");
                StrBuf text = STRBUF_INIT;
                sb_printf(&text, "%s+$%02X00", sb_cstr(&e.text), (unsigned)dp);
                sb_free(&e.text);
                e.text = text;
                e.prec = 2;
                e.value = dp * 256 + (e.value & 0xFF);
            }
            if (prefix)
                sb_appendc(out, prefix);
            put_address(c, out, &e);
        }
        sb_free(&e.text);
    }
    if (indirect) {
        if (at(l, i) == ']')
            i++;
        else
            tr_error(t, col(c, i), "the indirect operand has no ']'");
        sb_appendc(out, ']');
    }
    return i;
}

/* TFR and EXG: two registers and a comma. */
static size_t reg_pair(Ctx *c, size_t i, StrBuf *out)
{
    const Line *l = c->l;
    for (int k = 0; k < 2; k++) {
        size_t len;
        int r = regnum(l, i, &len);
        if (r == R_NONE || r == R_PCR) {
            tr_error(c->t, col(c, i), "a register name is needed here");
            return l->n;
        }
        sb_appendn(out, l->s + i, len);
        i += len;
        if (k == 0) {
            if (at(l, i) != ',') {
                tr_error(c->t, col(c, i), "a ',' is needed after the first register");
                return l->n;
            }
            sb_appendc(out, ',');
            i++;
        }
    }
    return i;
}

/* PSHS, PULS, PSHU and PULU: registers separated by commas. */
static size_t reg_list(Ctx *c, const Opcode *op, size_t i, StrBuf *out)
{
    const Line *l = c->l;
    int own = op->name[3] == 's' ? R_S : R_U;
    if (at(l, i) == '#') {
        /* A postbyte: REG's value, say, of which ASMB keeps the low byte. */
        Ex e;
        i = expr(c, i + 1, &e, 0);
        sb_appendc(out, '#');
        put_byte(c, out, &e);
        sb_free(&e.text);
        return i;
    }
    for (;;) {
        size_t len;
        int r = regnum(l, i, &len);
        if (r == R_NONE || r == R_PCR) {
            tr_error(c->t, col(c, i), "a register that can be pushed or pulled is needed here");
            return l->n;
        }
        if (r == own)
            tr_error(c->t, col(c, i), "'%s' can't %s %c", op->name,
                     op->name[1] == 's' ? "push" : "pull", own == R_S ? 'S' : 'U');
        sb_appendn(out, l->s + i, len);
        i += len;
        if (at(l, i) != ',')
            return i;
        sb_appendc(out, ',');
        i++;
    }
}

/*
 * An instruction `op`, written `name`, whose operand starts at `i` (for
 * an instruction without one, its comment does).
 */
static void instruction(Ctx *c, const Opcode *op, const char *name, size_t i)
{
    Tr *t = c->t;
    if (c->f->label_end && !define(c, false))
        return;
    StrBuf operand = STRBUF_INIT;
    Fields f = *c->f;
    f.operand = i;
    switch (op->kind) {
    case OPND_NONE:
        /* All after the mnemonic is comment. */
        break;
    case OPND_REL8:
    case OPND_REL16: {
        Ex e;
        i = expr(c, i, &e, 0);
        put_address(c, &operand, &e);
        sb_free(&e.text);
        break;
    }
    case OPND_REG_PAIR:
        i = reg_pair(c, i, &operand);
        break;
    case OPND_REG_LIST:
        i = reg_list(c, op, i, &operand);
        break;
    default:
        i = memory(c, op, i, &operand);
        break;
    }
    if (op->kind != OPND_NONE)
        i = check_end(c, i);
    tr_block(t)->bytes = true;
    Ctx c2 = *c;
    c2.f = &f;
    statement(&c2, name, sb_cstr(&operand), i);
    sb_free(&operand);
}

/*
 * The 6800's and 6801's instructions that ASMB assembles as 6809
 * instructions (one or two), and its conveniences.
 */
static const struct {
    const char *name;
    const char *insn[2][2]; /* the mnemonic and operand of each */
} simulated[] = {
    { "aba", { { "pshs", "b" }, { "adda", ",s+" } } },
    { "asld", { { "aslb", "" }, { "rola", "" } } },
    { "cba", { { "pshs", "b" }, { "cmpa", ",s+" } } },
    { "clc", { { "andcc", "#$FE" } } },
    { "clf", { { "andcc", "#$BF" } } },
    { "cli", { { "andcc", "#$EF" } } },
    { "clv", { { "andcc", "#$FD" } } },
    { "clz", { { "andcc", "#$FB" } } },
    { "des", { { "leas", "-1,s" } } },
    { "dex", { { "leax", "-1,x" } } },
    { "ins", { { "leas", "1,s" } } },
    { "inx", { { "leax", "1,x" } } },
    { "lsrd", { { "lsra", "" }, { "rorb", "" } } },
    { "psha", { { "pshs", "a" } } },
    { "pshb", { { "pshs", "b" } } },
    { "pshx", { { "pshs", "x" } } },
    { "pula", { { "puls", "a" } } },
    { "pulb", { { "puls", "b" } } },
    { "pulx", { { "puls", "x" } } },
    { "sba", { { "pshs", "b" }, { "suba", ",s+" } } },
    { "sec", { { "orcc", "#$01" } } },
    { "sef", { { "orcc", "#$40" } } },
    { "sei", { { "orcc", "#$10" } } },
    { "sev", { { "orcc", "#$02" } } },
    { "sez", { { "orcc", "#$04" } } },
    { "tab", { { "tfr", "a,b" }, { "tsta", "" } } },
    { "tap", { { "tfr", "a,cc" } } },
    { "tba", { { "tfr", "b,a" }, { "tsta", "" } } },
    { "tpa", { { "tfr", "cc,a" } } },
    { "tsx", { { "tfr", "s,x" } } },
    { "txs", { { "tfr", "x,s" } } },
    { "wai", { { "cwai", "#$FF" } } },
};

/* The 6800's and 6801's names for 6809 instructions, and ASMB's own. */
static const struct {
    const char *name;
    const char *m6809;
} aliases[] = {
    { "bec", "bcc" },   { "bes", "bcs" },   { "cpx", "cmpx" },  { "lbec", "lbcc" },
    { "lbes", "lbcs" }, { "ldaa", "lda" },  { "ldab", "ldb" },  { "ldad", "ldd" },
    { "oraa", "ora" },  { "orab", "orb" },  { "staa", "sta" },  { "stab", "stb" },
    { "stad", "std" },
};

/* A simulated instruction: its 6809 instructions, with the original as a comment. */
static void simulate(Ctx *c, size_t k)
{
    Tr *t = c->t;
    const Line *l = c->l;
    if (c->f->label_end && !define(c, false))
        return;
    tr_block(t)->bytes = true;
    Fields f = *c->f;
    Ctx c2 = *c;
    c2.f = &f;
    size_t opcol = col(c, f.op), argcol = col(c, f.operand);
    if (argcol <= opcol + 5)
        argcol = opcol + 8;
    for (int n = 0; n < 2 && simulated[k].insn[n][0]; n++) {
        put_label(&c2);
        tr_field(t, opcol, tr_directive(t, simulated[k].insn[n][0]));
        if (*simulated[k].insn[n][1])
            tr_field(t, argcol, tr_directive(t, simulated[k].insn[n][1]));
        if (n == 0) {
            /* The original, then its comment. */
            StrBuf comment = STRBUF_INIT;
            sb_append(&comment, "; ");
            sb_appendn(&comment, l->s + f.op, f.op_end - f.op);
            size_t r = skip_blank(l, f.op_end);
            if (r < l->n)
                sb_printf(&comment, " %.*s", (int)(l->n - r), l->s + r);
            tr_comment(t, argcol + 8, sb_cstr(&comment), comment.len);
            sb_free(&comment);
        }
        tr_end_line(t);
        f.label_end = 0;
    }
}

/*
 * An instruction as ASMB reads it: the 6809's, a simulated one, a 6800
 * or 6801 name, or the 6800's form with the accumulator apart ("LDA A
 * #1", "CLR B", "PSH A").
 */
static void assemble_insn(Ctx *c)
{
    Tr *t = c->t;
    const Line *l = c->l;
    const Fields *f = c->f;
    for (size_t k = 0; k < sizeof simulated / sizeof *simulated; k++) {
        if (strcmp(f->mnemonic, simulated[k].name) == 0) {
            simulate(c, k);
            return;
        }
    }
    char name[24];
    snprintf(name, sizeof name, "%s", f->mnemonic);
    for (size_t k = 0; k < sizeof aliases / sizeof *aliases; k++) {
        if (strcmp(name, aliases[k].name) == 0)
            snprintf(name, sizeof name, "%s", aliases[k].m6809);
    }
    size_t i = f->operand;
    int acc = lower(at(l, i));
    bool apart = (acc == 'a' || acc == 'b') && (i + 1 >= l->n || is_blank(at(l, i + 1)));
    if (apart && (strcmp(name, "psh") == 0 || strcmp(name, "pul") == 0)) {
        /* PSH A and PUL B: PSHS A and PULS B. */
        if (f->label_end && !define(c, false))
            return;
        tr_block(t)->bytes = true;
        char reg[2] = { (char)(t->upper ? acc - 'a' + 'A' : acc), 0 };
        const char *op = name[1] == 's' ? "pshs" : "puls";
        statement(c, tr_directive(t, op), reg, i + 1);
        return;
    }
    const Opcode *opc = opcode_find(name);
    if (apart && strlen(name) + 1 < sizeof name) {
        /* LDA, STA and ORA name A already: LDA B is LDB. */
        size_t base = strlen(name);
        if (strcmp(name, "lda") == 0 || strcmp(name, "sta") == 0 || strcmp(name, "ora") == 0)
            base--;
        char joined[24];
        snprintf(joined, sizeof joined, "%.*s%c", (int)base, name, acc);
        const Opcode *j = opcode_find(joined);
        if (j && j->cpu == CPU_6809) {
            snprintf(name, sizeof name, "%s", joined);
            opc = j;
            i = skip_blank(l, i + 1);
        }
    }
    if (!opc || opc->cpu != CPU_6809) {
        tr_error(t, tr_column(l->s, f->op), "'%.*s' isn't a 6809 instruction, or a directive "
                 "of ASMB's that tr69 reads", (int)(f->op_end - f->op), l->s + f->op);
        return;
    }
    /* The mnemonic as written, if it is the 6809's. */
    char written[24];
    size_t n = f->op_end - f->op;
    if (strcmp(name, f->mnemonic) == 0 && n < sizeof written) {
        memcpy(written, l->s + f->op, n);
        written[n] = '\0';
    } else {
        snprintf(written, sizeof written, "%s", tr_directive(t, name));
    }
    if (opc->kind == OPND_NONE && i == f->operand)
        i = f->op_end;
    instruction(c, opc, written, i);
}

/* Directives. */

typedef enum Pseudo {
    PS_ORG, PS_EQU, PS_SET, PS_REG, PS_RMB, PS_FCB, PS_FDB, PS_FCC, PS_END, PS_ERR, PS_RPT,
    PS_SETDP,
    PS_LIB, PS_IF, PS_IFN, PS_IFC, PS_IFNC, PS_ELSE, PS_ENDIF, PS_MACRO, PS_ENDM, PS_EXITM,
    PS_DUP, PS_ENDD, PS_COMMENT, PS_UNSUPPORTED
} Pseudo;

static const struct {
    const char *name;
    Pseudo op;
} pseudos[] = {
    { "dup", PS_DUP },       { "else", PS_ELSE },     { "end", PS_END },
    { "endd", PS_ENDD },     { "endif", PS_ENDIF },   { "endm", PS_ENDM },
    { "equ", PS_EQU },       { "err", PS_ERR },       { "fcb", PS_FCB },
    { "fcc", PS_FCC },       { "fdb", PS_FDB },       { "if", PS_IF },
    { "exitm", PS_EXITM },   { "ifc", PS_IFC },       { "ifn", PS_IFN },
    { "ifnc", PS_IFNC },     { "lib", PS_LIB },       { "macro", PS_MACRO },
    { "nam", PS_COMMENT },   { "opt", PS_COMMENT },
    { "org", PS_ORG },       { "pag", PS_COMMENT },   { "reg", PS_REG },
    { "rmb", PS_RMB },       { "rpt", PS_RPT },       { "set", PS_SET },
    { "setdp", PS_SETDP },
    { "spc", PS_COMMENT },   { "sttl", PS_COMMENT },  { "ttl", PS_COMMENT },
    /* RELASMB's, which the dialect leaves out. */
    { "base", PS_UNSUPPORTED },  { "common", PS_UNSUPPORTED }, { "define", PS_UNSUPPORTED },
    { "enddef", PS_UNSUPPORTED }, { "endcom", PS_UNSUPPORTED }, { "ext", PS_UNSUPPORTED },
    { "extern", PS_UNSUPPORTED }, { "global", PS_UNSUPPORTED }, { "name", PS_UNSUPPORTED },
};

static int find_pseudo(const char *mnemonic)
{
    for (size_t k = 0; k < sizeof pseudos / sizeof *pseudos; k++) {
        if (strcmp(mnemonic, pseudos[k].name) == 0)
            return (int)k;
    }
    return -1;
}

static bool is_if(Pseudo op)
{
    return op == PS_IF || op == PS_IFN || op == PS_IFC || op == PS_IFNC;
}

static bool is_conditional(Pseudo op)
{
    return is_if(op) || op == PS_ELSE || op == PS_ENDIF;
}

/*
 * One of IFC's strings, from `i`: between quotes (' or "), or up to a
 * blank or a comma. Returns where it ends, and the string in [*start, *end).
 */
static size_t ifc_string(Ctx *c, size_t i, size_t *start, size_t *end)
{
    const Line *l = c->l;
    int q = at(l, i);
    if (q == '\'' || q == '"') {
        *start = ++i;
        while (i < l->n && at(l, i) != q)
            i++;
        *end = i;
        if (i < l->n)
            i++;
        else if (!c->quiet)
            tr_error(c->t, col(c, *start - 1), "the string has no closing '%c'", q);
        return i;
    }
    *start = i;
    while (i < l->n && !is_blank(at(l, i)) && at(l, i) != ',')
        i++;
    *end = i;
    return i;
}

/*
 * The condition of IF, IFN, IFC or IFNC: whether its first branch is
 * assembled. With `*emit` set when tr69 can't tell (IF and IFN only);
 * `*text` is then ca69's expression for IF's value, and `*term` whether
 * it is a term. `*after` is where the condition ends: at a ',' before a
 * count of lines to skip, in an IF-skip.
 */
static bool condition(Ctx *c, Pseudo op, bool *emit, StrBuf *text, bool *term, size_t *after)
{
    const Line *l = c->l;
    Tr *t = c->t;
    *emit = false;
    size_t i = c->f->operand;
    bool truth;
    if (op == PS_IF || op == PS_IFN) {
        Ex e;
        i = expr(c, i, &e, 0);
        if (e.forward) {
            if (!c->quiet)
                tr_error(t, col(c, c->f->operand), "tr69 needs to know IF's condition: write "
                         "it with numbers, characters, and names defined before it");
            truth = false;
        } else if (!e.known) {
            *emit = true;
            fit16(t, &e);
            if (e.relation) {
                /* Only the truth matters: "a<b", without "(" and ")*$FFFF". */
                e.text.len -= strlen(ALL_ONES);
                memmove(e.text.data, e.text.data + 1, e.text.len - 1);
                e.text.len--;
                e.text.data[e.text.len] = '\0';
                e.prec = 3;
            }
            sb_append(text, sb_cstr(&e.text));
            *term = e.prec == 0;
            truth = false;
        } else {
            truth = (e.value & 0xFFFF) != 0;
        }
        sb_free(&e.text);
    } else {
        size_t s1, e1, s2 = 0, e2 = 0;
        i = ifc_string(c, i, &s1, &e1);
        if (at(l, i) == ',')
            i = ifc_string(c, i + 1, &s2, &e2);
        else if (!c->quiet)
            tr_error(t, col(c, i), "IFC needs two strings and a comma between them");
        truth = e1 - s1 == e2 - s2 && memcmp(l->s + s1, l->s + s2, e1 - s1) == 0;
    }
    *after = i;
    return truth == (op == PS_IF || op == PS_IFC);
}

/* In the first pass, for an assembled line other than ERR: the emitted IFs around it are .ifs. */
static void not_only_errs(Asmb *a)
{
    for (size_t k = 0; k < a->nconds; k++) {
        if (a->conds[k].emitted)
            a->errs_only[a->conds[k].rec] = false;
    }
}

/*
 * IF, IFN, IFC, IFNC, ELSE and ENDIF: they change which lines are
 * assembled, and are comments in the translation, but for an IF whose
 * condition tr69 can't tell (one that uses '*', say), which is emitted:
 * both branches are translated, and ca69 tests the condition. Where the
 * branches hold only ERRs, as an IF that checks an address does, each
 * ERR becomes a .assert, which ca69 tests once it knows the addresses;
 * otherwise the IF is a .if, which ca69 tests as it reads it.
 */
static void conditional(Ctx *c, Pseudo op)
{
    Tr *t = c->t;
    Asmb *a = state(t);
    bool outer = active(t);
    bool emit = false;
    Cond *k = NULL;
    /* '*' in the condition is the address here. */
    a->line_known = a->loc_known;
    a->line_loc = a->loc;
    if (op == PS_ELSE || op == PS_ENDIF) {
        if (!a->nconds) {
            if (!c->quiet)
                tr_error(t, col(c, c->f->op), "%s without IF", op == PS_ELSE ? "ELSE" : "ENDIF");
            return;
        }
        k = &a->conds[a->nconds - 1];
        emit = k->emitted;
        if (op == PS_ELSE) {
            if (k->in_else && !c->quiet)
                tr_error(t, col(c, c->f->op), "a second ELSE for one IF");
            k->in_else = true;
            if (!emit) {
                k->active = k->outer && !k->taken;
                k->taken = k->taken || k->active;
            }
        }
    } else {
        StrBuf text = STRBUF_INIT;
        bool term = false, truth = false;
        if (outer) {
            size_t after;
            truth = condition(c, op, &emit, &text, &term, &after);
            /* In a macro, an IF with a count is read before this (if_skip). */
            if (at(c->l, after) != ',')
                check_end(c, after);
            else if (!c->quiet)
                tr_error(t, col(c, after), "a count of lines to skip is ASMB's only in a macro");
        }
        emit = emit && outer;
        if (emit && c->quiet)
            not_only_errs(a);
        a->conds = xgrow(a->conds, &a->condcap, a->nconds + 1, sizeof *a->conds);
        k = &a->conds[a->nconds++];
        memset(k, 0, sizeof *k);
        k->active = truth || emit;
        k->taken = truth;
        k->outer = outer;
        k->emitted = emit;
        if (emit) {
            a->emitted++;
            k->test = sb_detach(&text);
            k->term = term;
            k->negate = op == PS_IFN;
            if (c->quiet) {
                a->errs_only = xgrow(a->errs_only, &a->reccap, a->nrecs + 1,
                                     sizeof *a->errs_only);
                k->rec = a->nrecs++;
                a->errs_only[k->rec] = true;
            } else {
                k->rec = a->next_rec++;
                k->asserts = k->rec < a->nrecs && a->errs_only[k->rec];
            }
        }
        sb_free(&text);
    }
    /* After either branch of an emitted IF, tr69 can't tell the address. */
    if (emit)
        a->loc_known = false;
    if (!c->quiet) {
        if (emit && !k->asserts) {
            const char *dir = op == PS_ELSE ? ".else" : op == PS_ENDIF ? ".endif" : ".if";
            tr_field(t, col(c, c->f->op), tr_directive(t, dir));
            if (op != PS_ELSE && op != PS_ENDIF) {
                StrBuf test = STRBUF_INIT;
                put_test(&test, k, k->negate);
                tr_field(t, col(c, c->f->operand), sb_cstr(&test));
                sb_free(&test);
            }
            size_t rest = skip_blank(c->l, c->f->op_end);
            tr_comment(t, col(c, rest) + 2, c->l->s + c->f->op, c->l->n - c->f->op);
            tr_end_line(t);
        } else {
            line_as_comment(t, c->l);
        }
    }
    if (op == PS_ENDIF) {
        free(k->test);
        a->nconds--;
        if (emit)
            a->emitted--;
    }
}

static void pseudo(Ctx *c, Pseudo op)
{
    Tr *t = c->t;
    if ((op == PS_ORG || op == PS_END) && c->f->label_end) {
        tr_error(t, 0, "ASMB allows no label on %s", op == PS_ORG ? "ORG" : "END");
        return;
    }
    bool labelled = op != PS_EQU && op != PS_SET && op != PS_REG && op != PS_MACRO;
    if (labelled && c->f->label_end && !define(c, false))
        return;
    switch (op) {
    case PS_ORG:
        org(c);
        break;
    case PS_EQU:
    case PS_SET:
        equ(c, op == PS_SET);
        break;
    case PS_REG:
        reg(c);
        break;
    case PS_RMB:
        rmb(c);
        break;
    case PS_FCB:
        data_list(c, 1, false);
        break;
    case PS_FDB:
        data_list(c, 2, false);
        break;
    case PS_FCC:
        data_list(c, 1, true);
        break;
    case PS_END:
        end(c);
        break;
    case PS_ERR:
        err(c);
        break;
    case PS_SETDP:
        setdp(c);
        break;
    case PS_RPT:
    case PS_LIB:
    case PS_COMMENT:
        as_comment(c);
        break;
    case PS_IF:
    case PS_IFN:
    case PS_IFC:
    case PS_IFNC:
    case PS_ELSE:
    case PS_ENDIF:
        break; /* handled before */
    case PS_MACRO:
        break; /* read before this (begin_macro) */
    case PS_ENDM:
        tr_error(t, col(c, c->f->op), "ENDM without MACRO");
        break;
    case PS_EXITM:
    case PS_DUP:
        tr_error(t, col(c, c->f->op), "%s is ASMB's only in a macro",
                 op == PS_EXITM ? "EXITM" : "DUP");
        break;
    case PS_ENDD:
        tr_error(t, col(c, c->f->op), "ENDD without DUP");
        break;
    case PS_UNSUPPORTED:
        tr_error(t, col(c, c->f->op), "ASMB's %.*s isn't supported by tr69's asmb dialect",
                 (int)(c->f->op_end - c->f->op), c->l->s + c->f->op);
        break;
    }
}

/*
 * What a line does to the reading of the lines after it, the same in both
 * passes: RPT's count for the next line, LIB's file. Quiet; errors are
 * the second pass's.
 */
static void read_control(Ctx *c, Pseudo op)
{
    Asmb *a = state(c->t);
    const Line *l = c->l;
    size_t i = c->f->operand;
    if (op == PS_RPT) {
        Ex e;
        i = expr(c, i, &e, 0);
        check_end(c, i);
        if (known_value(c, &e, "RPT")) {
            if ((e.value < 1 || e.value > 127) && !c->quiet)
                tr_error(c->t, col(c, c->f->operand), "RPT's count, %ld, is outside 1-127",
                         (long)e.value);
            else
                a->repeat = (unsigned)e.value;
        }
        sb_free(&e.text);
    } else if (op == PS_LIB) {
        size_t end = i;
        while (end < l->n && !is_blank(at(l, end)))
            end++;
        if (end == i) {
            if (!c->quiet)
                tr_error(c->t, col(c, c->f->op), "LIB needs a file's name");
            return;
        }
        a->lib = true;
        a->lib_at = i;
        a->lib_end = end;
    }
}

/*
 * The address at the start of an assembled line (for its label and '*'),
 * and after it, as far as tr69 can tell (Asmb.loc_known). The same in
 * both passes, and quiet.
 */
static void locate(Ctx *c, int k, Pseudo op)
{
    Asmb *a = state(c->t);
    a->line_known = a->loc_known;
    a->line_loc = a->loc;
    if (c->f->op == c->f->op_end)
        return;
    Ctx q = *c;
    q.quiet = true;
    if (k < 0) {
        a->loc_known = false; /* an instruction */
        return;
    }
    Ex e;
    switch (op) {
    case PS_ORG:
        expr(&q, c->f->operand, &e, 0);
        a->loc_known = e.known && !e.forward;
        a->loc = e.value & 0xFFFF;
        sb_free(&e.text);
        break;
    case PS_RMB:
        expr(&q, c->f->operand, &e, 0);
        a->loc_known = a->loc_known && e.known && !e.forward;
        a->loc = (int32_t)(((uint32_t)a->loc + (uint32_t)e.value) & 0xFFFF);
        sb_free(&e.text);
        break;
    case PS_FCB:
    case PS_FDB:
    case PS_FCC:
        a->loc_known = false;
        break;
    default:
        break;
    }
}

/* Lines. */

static bool has_lower(const char *s, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (s[i] >= 'a' && s[i] <= 'z')
            return true;
    }
    return false;
}

/*
 * A line, as each pass reads it: the conditionals, then (if the line is
 * assembled) where it is, and what it does to the lines read after it.
 * False after END in a file on the command line, to skip the rest of the
 * file. The first pass finds what the lines define (and how often, for
 * SET), the values of EQUs and SETs that IFs use, and the column for
 * tr69's own lines; the second translates them.
 */
static bool find_definitions(Tr *t, const Line *l)
{
    Fields f;
    if (!split(l, &f))
        return true;
    Ctx c = { t, l, &f, true };
    int k = find_pseudo(f.mnemonic);
    Pseudo op = k >= 0 ? pseudos[k].op : PS_UNSUPPORTED;
    if (k >= 0 && is_conditional(op)) {
        conditional(&c, op);
        return true;
    }
    if (!active(t))
        return true;
    if (state(t)->emitted && !(k >= 0 && op == PS_ERR))
        not_only_errs(state(t));
    locate(&c, k, op);
    if (k >= 0)
        read_control(&c, op);
    if (f.op != f.op_end && !t->indent)
        t->indent = tr_column(l->s, f.op);
    if (f.label_end && good_label(l, f.label_end) && !(k >= 0 && op == PS_ORG)) {
        StrId key = name_key(&c, 0, f.label_end);
        /* The definition's spelling (tr_intern may move the table). */
        StrId spelled = tr_intern(t, l->s, f.label_end);
        TrSym *s = tr_sym(t, key);
        if (!s->out)
            s->out = spelled;
        s->defined = true;
        s->defs++;
        s->ranged = true;
        s->lo = 0;
        s->hi = 0xFFFF;
        Asmb *a = state(t);
        if (a->line_known) {
            s->seen = s->known = true;
            s->value = a->line_loc;
        }
        if (k >= 0 && (op == PS_EQU || op == PS_SET)) {
            Ex e;
            expr(&c, f.operand, &e, 0);
            s = tr_sym(t, key);
            s->seen = true;
            s->known = e.known && !e.forward;
            s->value = e.value;
            if (too_wide(&e, -32768, 65535) && !e.known)
                set_range(&e, 0, 0xFFFF);
            s->lo = (int32_t)e.lo;
            s->hi = (int32_t)e.hi;
            sb_free(&e.text);
        } else if (k >= 0 && op == PS_REG) {
            s->seen = s->known = true;
            s->value = 0xDD00; /* the postbyte doesn't matter here */
        }
    }
    return !(k >= 0 && op == PS_END && !state(t)->depth);
}

static bool translate_line(Tr *t, const Line *l)
{
    Fields f;
    if (!split(l, &f)) {
        line_as_comment(t, l);
        return true;
    }
    Ctx c = { t, l, &f, false };
    int k = find_pseudo(f.mnemonic);
    Pseudo op = k >= 0 ? pseudos[k].op : PS_UNSUPPORTED;
    if (k >= 0 && is_conditional(op)) {
        conditional(&c, op);
        return true;
    }
    if (!active(t)) {
        line_as_comment(t, l);
        return true;
    }
    locate(&c, k, op);
    if (k >= 0)
        read_control(&c, op);
    t->upper = !has_lower(l->s + f.op, f.op_end - f.op);
    if (f.label_end && !good_label(l, f.label_end)) {
        tr_error(t, 0, "ASMB can't read the label '%.*s': a label is a letter or '_', then "
                 "letters, digits and '_'", (int)f.label_end, l->s);
        return true;
    }
    if (f.op == f.op_end) {
        if (f.operand < l->n) {
            tr_error(t, tr_column(l->s, f.operand), "ASMB can't read a mnemonic from '%c'",
                     at(l, f.operand));
            return true;
        }
        /* A label alone. */
        if (f.label_end && define(&c, false)) {
            put_label(&c);
            tr_end_line(t);
        }
        return true;
    }
    if (f.op_end < l->n && !is_blank(at(l, f.op_end))) {
        tr_error(t, tr_column(l->s, f.op_end), "ASMB can't read a mnemonic from '%c'",
                 at(l, f.op_end));
        return true;
    }
    if (k >= 0) {
        pseudo(&c, op);
        return !(op == PS_END && !state(t)->depth);
    }
    assemble_insn(&c);
    return true;
}

/*
 * Macros, expanded by tr69 (docs/PLAN.md, "The asmb dialect (milestone
 * 12)", question 2): the translation has the definition and the call as
 * comments, then the lines of the expansion, read as any other line. A
 * definition's lines are kept as read (with &A-&C replaced); a call's
 * parameters are put in for &0 to &9 in each, and its IF-skips, EXITM
 * and DUP are followed here, as ASMB follows them.
 */

typedef bool (*LineFn)(Tr *, const Line *);

static bool process(Tr *t, const char *path, const Line *l, LineFn fn);

/* The key for the macro name at [i, i + len): its first 6 characters, in lower case. */
static void macro_key(const Line *l, size_t i, size_t len, char key[NAME_CHARS + 1])
{
    size_t n = len < NAME_CHARS ? len : NAME_CHARS;
    for (size_t k = 0; k < n; k++)
        key[k] = (char)lower(at(l, i + k));
    key[n] = '\0';
}

/*
 * The macro the line calls: its mnemonic names one (macros come before
 * ASMB's mnemonics and directives, and their names are read in any case,
 * checked). -1 if it doesn't.
 */
static int find_macro(Tr *t, const Line *l, const Fields *f)
{
    Asmb *a = state(t);
    size_t end = f->op;
    while (is_name_char(at(l, end)))
        end++;
    if (end == f->op || (end < l->n && !is_blank(at(l, end))) || !a->nmacros)
        return -1;
    char key[NAME_CHARS + 1];
    macro_key(l, f->op, end - f->op, key);
    for (size_t k = 0; k < a->nmacros; k++) {
        if (strcmp(a->macros[k].key, key) == 0)
            return (int)k;
    }
    return -1;
}

/* MACRO: the definition starts, with the name in the label field. */
static void begin_macro(Tr *t, const Line *l, const Fields *f)
{
    Asmb *a = state(t);
    if (a->second)
        line_as_comment(t, l);
    a->macros = xgrow(a->macros, &a->macrocap, a->nmacros + 1, sizeof *a->macros);
    Macro *m = &a->macros[a->nmacros];
    memset(m, 0, sizeof *m);
    m->pos = t->pos;
    a->recording = true;
    a->rec = a->nmacros++;
    a->rec_nest = 0;
    size_t len = f->label_end;
    if (!len || !good_label(l, len)) {
        if (a->second)
            tr_error(t, 0, "MACRO needs the macro's name in its label field: a letter or '_', "
                     "then letters, digits and '_'");
        return;
    }
    if (a->emitted) {
        if (a->second)
            tr_error(t, 0, "tr69 needs to know the condition of the IF around the definition "
                     "of '%.*s'", (int)len, l->s);
        return;
    }
    char key[NAME_CHARS + 1];
    macro_key(l, 0, len, key);
    for (size_t k = 0; k + 1 < a->nmacros; k++) {
        if (strcmp(a->macros[k].key, key) == 0) {
            if (a->second)
                tr_error(t, 0, "the macro '%.*s' is defined twice%s", (int)len, l->s,
                         len > NAME_CHARS ? ": ASMB reads only a name's first 6 characters" : "");
            return;
        }
    }
    memcpy(m->key, key, sizeof key);
    m->name = xstrndup(l->s, len);
}

/* A line of the definition being read: kept, but a comment or blank line; ENDM ends it. */
static void record(Tr *t, const Line *l)
{
    Asmb *a = state(t);
    if (a->second)
        line_as_comment(t, l);
    Fields f;
    if (!split(l, &f))
        return;
    if (strcmp(f.mnemonic, "endm") == 0) {
        if (!a->rec_nest) {
            a->recording = false;
            return;
        }
        a->rec_nest--;
    } else if (strcmp(f.mnemonic, "macro") == 0) {
        a->rec_nest++;
    }
    Macro *m = &a->macros[a->rec];
    m->lines = xgrow(m->lines, &m->linecap, m->nlines + 1, sizeof *m->lines);
    m->lines[m->nlines++] = (MacroLine){ xstrndup(l->s, l->n), l->n, t->pos };
}

/*
 * A call's parameters, from its operand: items separated by commas, each
 * up to a comma or a blank, or between '"'s, without them (it may then
 * hold commas and blanks). A "'" is no delimiter: it stays in the item
 * (checked). Returns where they end.
 */
static size_t read_params(Tr *t, const Line *l, size_t i, StrBuf params[PARAMS], int *nparams)
{
    *nparams = 0;
    if (i >= l->n)
        return i;
    bool report = state(t)->second;
    for (int n = 1;; n++) {
        StrBuf item = STRBUF_INIT;
        if (at(l, i) == '"') {
            size_t start = ++i;
            while (i < l->n && at(l, i) != '"')
                i++;
            if (i >= l->n && report)
                tr_error(t, tr_column(l->s, start - 1), "the parameter has no closing '\"'");
            sb_appendn(&item, l->s + start, i - start);
            if (i < l->n)
                i++;
        } else {
            size_t start = i;
            while (i < l->n && !is_blank(at(l, i)) && at(l, i) != ',')
                i++;
            sb_appendn(&item, l->s + start, i - start);
        }
        if (n < PARAMS) {
            sb_free(&params[n]);
            params[n] = item;
            *nparams = n;
        } else {
            if (report)
                tr_error(t, tr_column(l->s, i), "ASMB passes at most %d parameters to a macro",
                         PARAMS - 1);
            sb_free(&item);
        }
        if (at(l, i) != ',')
            return i;
        i++;
    }
}

/*
 * A line of a definition with the call's parameters put in for &0 to &9,
 * and "\&" made '&'. A parameter the call doesn't give is nothing, as
 * ASMB's manual says, with a warning (once a call, in `*warned`): ASMB
 * itself puts in text left from earlier calls (checked).
 */
static void put_params(Tr *t, const MacroLine *ml, const StrBuf params[PARAMS], int nparams,
                       unsigned *warned, StrBuf *out)
{
    sb_clear(out);
    for (size_t i = 0; i < ml->n; i++) {
        char ch = ml->s[i], next = i + 1 < ml->n ? ml->s[i + 1] : '\0';
        if (ch == '\\' && next == '&') {
            sb_appendc(out, '&');
            i++;
        } else if (ch == '&' && is_digit((unsigned char)next)) {
            int n = next - '0';
            if (n > nparams && !(*warned & 1u << n) && state(t)->second) {
                *warned |= 1u << n;
                tr_warning(t, tr_column(ml->s, i), "the call gives no parameter %d, which "
                           "tr69 makes nothing: ASMB puts in what an earlier call left", n);
            }
            const StrBuf *p = &params[n];
            sb_appendn(out, sb_cstr(p), p->len);
            i++;
        } else {
            sb_appendc(out, ch);
        }
    }
}

/* Close the IFs that a macro's lines opened, where EXITM leaves it. */
static void close_ifs(Asmb *a, size_t depth)
{
    while (a->nconds > depth) {
        Cond *k = &a->conds[--a->nconds];
        free(k->test);
        if (k->emitted)
            a->emitted--;
    }
}

/*
 * For an IF, IFN, IFC or IFNC in a macro: false if it has no count of
 * lines to skip (an IF that ENDIF ends). Otherwise, in `*count`, how many
 * lines it skips: 0 if its condition doesn't hold (for IF and IFC, that
 * it is true), and forwards or (negative) backwards if it does.
 */
static bool if_skip(Ctx *c, Pseudo op, long *count)
{
    Ctx q = *c;
    q.quiet = true;
    StrBuf text = STRBUF_INIT;
    bool emit, term;
    size_t i;
    condition(&q, op, &emit, &text, &term, &i);
    sb_clear(&text);
    if (at(c->l, i) != ',') {
        sb_free(&text);
        return false;
    }
    bool skips = condition(c, op, &emit, &text, &term, &i);
    sb_free(&text);
    Tr *t = c->t;
    if ((emit || state(t)->emitted) && !c->quiet)
        tr_error(t, col(c, c->f->operand), "tr69 needs to know the condition of an IF that "
                 "skips lines%s", emit ? "" : ", and of the IF around it");
    size_t start = ++i;
    int sign = at(c->l, i) == '-' ? -1 : 1;
    if (at(c->l, i) == '-' || at(c->l, i) == '+')
        i++;
    long n = 0;
    size_t digits = i;
    while (is_digit(at(c->l, i)) && n <= 255)
        n = n * 10 + (at(c->l, i++) - '0');
    if ((i == digits || n > 255 || is_digit(at(c->l, i))) && !c->quiet) {
        tr_error(t, col(c, start), "the count of lines to skip is a decimal number from "
                 "-255 to 255");
        n = 0;
    }
    check_end(c, i);
    *count = skips && !emit ? sign * n : 0;
    return true;
}

/* The directive a line of a definition is, as written (before parameters are put in). */
static Pseudo macro_pseudo(const MacroLine *ml)
{
    Line l = { ml->s, ml->n };
    Fields f;
    int k = split(&l, &f) ? find_pseudo(f.mnemonic) : -1;
    return k >= 0 ? pseudos[k].op : PS_UNSUPPORTED;
}

/* The notes of a message from a macro's lines: each call it is in. */
static void call_notes(void *ctx)
{
    Tr *t = ctx;
    Asmb *a = state(t);
    if (!a)
        return;
    for (size_t k = a->ncalls; k-- > 0;)
        diag_note(&a->calls[k].pos, "in a call of macro '%s'", a->calls[k].name);
}

/*
 * The lines of macro `mi`'s expansion, for the call `l`. Messages are
 * at the lines of the definition, with a note at the call; the line map
 * gives the outermost call's line for them all. False after END.
 */
static bool expand(Tr *t, size_t mi, const StrBuf params[PARAMS], int nparams, LineFn fn)
{
    Asmb *a = state(t);
    /* A definition inside this one may move the table, but not these lines. */
    const MacroLine *lines = a->macros[mi].lines;
    size_t nlines = a->macros[mi].nlines;
    size_t ifs = a->nconds;
    bool in_dup = false;
    size_t dup_start = 0;
    long dup_left = 0;
    unsigned long count = 0;
    bool reading = true;
    unsigned warned = 0;
    StrBuf buf = STRBUF_INIT;
    for (size_t idx = 0; idx < nlines && reading;) {
        if (++count > EXPANSION_LINES) {
            if (a->second)
                tr_error(t, SIZE_MAX, "the expansion reads more than %d lines: an IF-skip that "
                         "loops forever?", EXPANSION_LINES);
            break;
        }
        t->pos = lines[idx].pos;
        put_params(t, &lines[idx], params, nparams, &warned, &buf);
        Line l = { sb_cstr(&buf), buf.len };
        size_t next = idx + 1;
        Fields f;
        int k = -1;
        if (!a->recording && split(&l, &f) && active(t) && find_macro(t, &l, &f) < 0 &&
            (k = find_pseudo(f.mnemonic)) >= 0) {
            Ctx c = { t, &l, &f, !a->second };
            Pseudo op = pseudos[k].op;
            long skip = 0;
            if (op == PS_EXITM) {
                if (a->second)
                    line_as_comment(t, &l);
                close_ifs(a, ifs);
                break;
            }
            if (op == PS_DUP || op == PS_ENDD || (is_if(op) && if_skip(&c, op, &skip))) {
                if (a->second)
                    line_as_comment(t, &l);
                if (op == PS_DUP) {
                    Ex e;
                    check_end(&c, expr(&c, f.operand, &e, 0));
                    size_t end = next;
                    while (end < nlines && macro_pseudo(&lines[end]) != PS_ENDD)
                        end++;
                    if (in_dup) {
                        if (a->second)
                            tr_error(t, col(&c, f.op), "a DUP inside a DUP, which ASMB doesn't "
                                     "allow");
                    } else if (end >= nlines) {
                        if (a->second)
                            tr_error(t, col(&c, f.op), "DUP has no ENDD in the macro");
                    } else if (known_value(&c, &e, "DUP")) {
                        dup_left = e.value;
                        if (e.value < 1 || e.value > 255) {
                            if (a->second)
                                tr_error(t, col(&c, f.operand), "DUP's count, %ld, is outside "
                                         "1-255", (long)e.value);
                            dup_left = 1;
                        }
                        in_dup = true;
                        dup_start = next;
                    }
                    sb_free(&e.text);
                } else if (op == PS_ENDD) {
                    if (!in_dup && a->second)
                        tr_error(t, col(&c, f.op), "ENDD without DUP");
                    else if (in_dup && --dup_left > 0)
                        next = dup_start;
                    else
                        in_dup = false;
                } else if (skip > 0) {
                    /* Past the last line, the expansion ends (checked). */
                    next = idx + 1 + (size_t)skip;
                } else if (skip < 0) {
                    /* -1 is the line before; before the first, the first (checked). */
                    next = (size_t)-skip > idx ? 0 : idx - (size_t)-skip;
                }
                idx = next;
                continue;
            }
        }
        reading = process(t, NULL, &l, fn);
        idx = next;
    }
    sb_free(&buf);
    return reading;
}

/*
 * A call of macro `mi`: the call as a comment, its label (which ASMB
 * defines, as well as making it &0), and the expansion.
 */
static bool call_macro(Tr *t, size_t mi, const Line *l, const Fields *f, LineFn fn)
{
    Asmb *a = state(t);
    Macro *m = &a->macros[mi];
    if (a->second) {
        size_t end = f->op;
        while (is_name_char(at(l, end)))
            end++;
        size_t len = strlen(m->name);
        bool same = end - f->op == len;
        for (size_t k = 0; same && k < len; k++)
            same = lower(at(l, f->op + k)) == lower((unsigned char)m->name[k]);
        if (!same)
            tr_warning(t, tr_column(l->s, f->op), "'%.*s' is the macro '%s' to ASMB, which "
                       "reads only a name's first %d characters", (int)(end - f->op),
                       l->s + f->op, m->name, NAME_CHARS);
        line_as_comment(t, l);
    }
    bool reading = true;
    if (f->label_end) {
        Line label = { l->s, f->label_end };
        reading = fn(t, &label);
    }
    if (a->ncalls >= CALL_DEPTH) {
        if (a->second)
            tr_error(t, tr_column(l->s, f->op), "macro calls nest more than %d deep", CALL_DEPTH);
        return reading;
    }
    StrBuf params[PARAMS];
    for (int k = 0; k < PARAMS; k++)
        sb_init(&params[k]);
    sb_appendn(&params[0], l->s, f->label_end);
    int nparams;
    read_params(t, l, f->operand, params, &nparams);

    a->calls = xgrow(a->calls, &a->callcap, a->ncalls + 1, sizeof *a->calls);
    a->calls[a->ncalls++] = (Call){ t->pos, m->name };
    SrcPos saved = t->pos;
    bool outermost = !t->map_at;
    if (outermost) {
        a->map_pos = t->pos;
        t->map_at = &a->map_pos;
    }
    if (reading)
        reading = expand(t, mi, params, nparams, fn);
    if (outermost)
        t->map_at = NULL;
    t->pos = saved;
    a->ncalls--;
    for (int k = 0; k < PARAMS; k++)
        sb_free(&params[k]);
    return reading;
}

/* Forget the macros defined (for the next pass, or at the end). */
static void free_macros(Asmb *a)
{
    for (size_t k = 0; k < a->nmacros; k++) {
        for (size_t n = 0; n < a->macros[k].nlines; n++)
            free(a->macros[k].lines[n].s);
        free(a->macros[k].lines);
        free(a->macros[k].name);
    }
    a->nmacros = 0;
    a->recording = false;
}

/*
 * Reading the sources. Each line has &A, &B and &C replaced by -D's
 * texts (by nothing if not given), and "\&" before one of them by '&',
 * as ASMB reads its command line's parameters; messages give columns in
 * the line so made.
 */
static void substitute(Asmb *a, const Line *l, StrBuf *out)
{
    sb_clear(out);
    for (size_t i = 0; i < l->n; i++) {
        int ch = at(l, i), next = at(l, i + 1);
        if (ch == '\\' && next == '&' && at(l, i + 2) >= 'A' && at(l, i + 2) <= 'C') {
            sb_appendc(out, '&');
            i++;
        } else if (ch == '&' && next >= 'A' && next <= 'C') {
            const char *p = a->params[next - 'A'];
            if (p)
                sb_append(out, p);
            i++;
        } else {
            sb_appendc(out, (char)ch);
        }
    }
}

/*
 * Whether the line is one that RPT repeats: not a conditional, LIB, RPT,
 * END or a macro's directive. A macro's call is repeated (checked).
 */
static bool repeatable(const Line *l)
{
    Fields f;
    if (!split(l, &f))
        return false;
    int k = find_pseudo(f.mnemonic);
    if (k < 0)
        return true;
    Pseudo op = pseudos[k].op;
    return !is_conditional(op) && op != PS_LIB && op != PS_RPT && op != PS_END &&
           op != PS_MACRO && op != PS_ENDM && op != PS_EXITM && op != PS_DUP && op != PS_ENDD;
}

/* The directory part of `path`, with its separator ("" if none). */
static size_t dir_len(const char *path)
{
    size_t n = 0;
    for (size_t i = 0; path[i]; i++) {
        if (path[i] == '/' || path[i] == '\\')
            n = i + 1;
    }
    return n;
}

/*
 * The host file for LIB's FLEX file spec [drive.]NAME[.EXT], beside the
 * file that names it: NAME.EXT (EXT being TXT if not given) in lower
 * case, as written, or in upper case (lower case first, so that a file
 * system that ignores case finds the same name as one that doesn't).
 * NULL (reported) if there is none.
 */
static char *find_lib(Tr *t, const char *from, const char *spec, size_t n)
{
    if (n >= 2 && is_digit((unsigned char)spec[0]) && spec[1] == '.') {
        spec += 2;
        n -= 2;
    }
    StrBuf name = STRBUF_INIT;
    sb_appendn(&name, spec, n);
    if (!memchr(spec, '.', n))
        sb_append(&name, ".TXT");
    size_t dir = dir_len(from);
    for (int form = 0; form < 3; form++) {
        StrBuf path = STRBUF_INIT;
        sb_appendn(&path, from, dir);
        for (size_t i = 0; i < name.len; i++) {
            int ch = (unsigned char)name.data[i];
            sb_appendc(&path, (char)(form == 0   ? lower(ch)
                                     : form == 2 ? (ch >= 'a' && ch <= 'z' ? ch - 'a' + 'A' : ch)
                                                 : ch));
        }
        if (file_exists(sb_cstr(&path))) {
            sb_free(&name);
            return sb_detach(&path);
        }
        sb_free(&path);
    }
    if (state(t)->second)
        tr_error(t, SIZE_MAX, "LIB's file '%.*s' isn't there (as %.*s%s, in lower or upper case)",
             (int)n, spec, (int)dir, from, sb_cstr(&name));
    sb_free(&name);
    return NULL;
}

static void read_source(Tr *t, const char *path, const char *text, size_t len, LineFn fn);

/* LIB's file, read where the LIB is, for the line just read in `path`. */
static void read_lib(Tr *t, const char *path, const Line *l, LineFn fn)
{
    Asmb *a = state(t);
    a->lib = false;
    if (a->depth >= LIB_DEPTH) {
        if (a->second)
            tr_error(t, SIZE_MAX, "LIB's files nest more than %d deep", LIB_DEPTH);
        return;
    }
    char *file = find_lib(t, path, l->s + a->lib_at, a->lib_end - a->lib_at);
    if (!file)
        return;
    StrBuf content = STRBUF_INIT;
    if (read_file(file, &content)) {
        a->depth++;
        read_source(t, file, sb_cstr(&content), content.len, fn);
        a->depth--;
    }
    sb_free(&content);
    free(file);
}

/*
 * A line, read from `path` or (if NULL) from a macro's expansion: with
 * RPT's repetitions, LIB's file, and a macro's definition or call. False
 * after END.
 */
static bool process(Tr *t, const char *path, const Line *l, LineFn fn)
{
    Asmb *a = state(t);
    if (a->recording) {
        record(t, l);
        return true;
    }
    unsigned n = a->repeat && repeatable(l) ? a->repeat : 1;
    a->repeat = 0;
    bool reading = true;
    for (unsigned k = 0; k < n && reading; k++) {
        Fields f;
        if (split(l, &f) && active(t)) {
            int m = find_macro(t, l, &f);
            if (m >= 0) {
                reading = call_macro(t, (size_t)m, l, &f, fn);
                continue;
            }
            if (strcmp(f.mnemonic, "macro") == 0) {
                begin_macro(t, l, &f);
                return true;
            }
        }
        reading = fn(t, l);
        if (a->lib && !path) {
            a->lib = false;
            if (a->second)
                tr_error(t, SIZE_MAX, "LIB in a macro, which ASMB doesn't allow");
        } else if (a->lib) {
            read_lib(t, path, l, fn);
        }
    }
    return reading;
}

/* Each line of a source. */
static void read_source(Tr *t, const char *path, const char *text, size_t len, LineFn fn)
{
    Asmb *a = state(t);
    SrcPos saved = t->pos;
    t->pos.file = srcfile_add(path);
    t->pos.line = 0;
    t->pos.col = 0;
    const char *p = text, *end = text + len;
    StrBuf buf = STRBUF_INIT;
    bool reading = true;
    while (p < end) {
        const char *nl = memchr(p, '\n', (size_t)(end - p));
        const char *stop = nl ? nl : end;
        Line raw = { p, (size_t)(stop - p) };
        if (raw.n && raw.s[raw.n - 1] == '\r')
            raw.n--;
        t->pos.line++;
        substitute(a, &raw, &buf);
        Line l = { sb_cstr(&buf), buf.len };
        if (!reading) {
            if (a->second)
                line_as_comment(t, &l);
        } else {
            reading = process(t, path, &l, fn);
        }
        p = nl ? nl + 1 : end;
    }
    sb_free(&buf);
    t->pos = saved;
}

static void read_all(Tr *t, const Tr69Source *srcs, size_t nsrcs, LineFn fn)
{
    for (size_t s = 0; s < nsrcs; s++)
        read_source(t, srcs[s].name, srcs[s].text, srcs[s].len, fn);
}

void asmb_translate(Tr *t, const Tr69Source *srcs, size_t nsrcs)
{
    Asmb a;
    memset(&a, 0, sizeof a);
    t->dialect = &a;
    t->indent = 0;
    t->flex = true;

    const Tr69Options *opt = t->opt;
    for (size_t i = 0; i < opt->ndefines; i++) {
        const char *name = opt->defines[i].name;
        if (name[0] >= 'A' && name[0] <= 'C' && !name[1])
            a.params[name[0] - 'A'] = opt->defines[i].text ? opt->defines[i].text : "";
    }

    diag_set_context(call_notes, t);

    /* The first pass: which lines are assembled, what they define, and the
       column for tr69's own lines. */
    read_all(t, srcs, nsrcs, find_definitions);
    if (!t->indent)
        t->indent = 8;

    /* The second pass starts again. */
    for (size_t i = 0; i < t->symcap; i++) {
        t->syms[i].seen = false;
        t->syms[i].known = false;
        t->syms[i].variable = false;
    }
    a.second = true;
    a.dp = 0;
    for (size_t i = 0; i < a.nconds; i++)
        free(a.conds[i].test);
    a.nconds = 0;
    a.emitted = 0;
    a.loc_known = false;
    a.loc = 0;
    a.repeat = 0;
    a.lib = false;
    a.transfer = false;
    free_macros(&a);
    t->pos = SRCPOS_NONE;
    read_all(t, srcs, nsrcs, translate_line);
    if (a.recording) {
        t->pos = a.macros[a.rec].pos;
        tr_error(t, SIZE_MAX, "MACRO without ENDM");
    }
    if (a.nconds) {
        t->pos.col = 0;
        tr_error(t, SIZE_MAX, "an IF has no ENDIF");
    }
    free_macros(&a);
    free(a.macros);
    free(a.calls);
    diag_set_context(NULL, NULL);
    for (size_t i = 0; i < a.nconds; i++)
        free(a.conds[i].test);
    free(a.conds);
    /* A block of labels alone ("PAGE" in column 1 before the first ORG,
       say) is no segment in ca69's object. */
    for (size_t i = 0; i < t->nblocks; i++)
        t->blocks[i].optional = !t->blocks[i].bytes && !t->blocks[i].space;
    free(a.errs_only);
    t->dialect = NULL;
}
