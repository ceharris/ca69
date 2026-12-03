/*
 * The a09 dialect: a09, the 6809 assembler of L. C. Benschop and Hermann
 * Seib, as docs/PLAN.md describes it ("The a09 dialect (milestone 11)").
 * The reading follows a09's own (processline, scanexpr, scanfactor,
 * scanoperands09 and pseudoop in its a09.c), so that each operand ends,
 * and the comment starts, where a09's do.
 *
 * One translation is one version of a source: the values of -D decide
 * each if, and the lines a09 wouldn't assemble become comments. The
 * sources are read as one, as a09 reads its command line, except that END
 * ends only the file it is in.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

/* scanname(): a name's characters, '.' included (Color BASIC's X.X names). */
static bool is_name_char(int c)
{
    return is_alnum(c) || c == '_' || c == '.';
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

static int upper(int c)
{
    return c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
}

/* A line's fields, as processline finds them. */
typedef struct Fields {
    size_t label_end; /* the label is [0, label_end) */
    size_t op;        /* the mnemonic is [op, op_end) */
    size_t op_end;
    size_t operand;   /* the operand (and comment) runs from here to the end */
    char mnemonic[16]; /* in lower case; "" if too long */
} Fields;

/*
 * Split a line into fields; false for an empty line or a comment line
 * ('*' or ';' first). A label starts in column 1 with a letter or digit,
 * and may end with ':'. A mnemonic starts with a letter or digit too;
 * anything else where it would be is reported by the caller.
 */
static bool split(const Line *l, Fields *f)
{
    memset(f, 0, sizeof *f);
    int c = at(l, 0);
    if (l->n == 0 || c == '*' || c == ';')
        return false;
    size_t i = 0;
    if (is_alnum(c)) {
        while (is_name_char(at(l, i)))
            i++;
        f->label_end = i;
        if (at(l, i) == ':')
            i++;
    }
    i = skip_blank(l, i);
    f->op = i;
    if (is_alnum(at(l, i))) {
        while (is_name_char(at(l, i)))
            i++;
    }
    f->op_end = i;
    f->operand = skip_blank(l, i);
    size_t len = f->op_end - f->op;
    if (len < sizeof f->mnemonic) {
        for (size_t k = 0; k < len; k++) {
            char ch = l->s[f->op + k];
            f->mnemonic[k] = ch >= 'A' && ch <= 'Z' ? (char)(ch - 'A' + 'a') : ch;
        }
        f->mnemonic[len] = '\0';
    }
    return true;
}

/* The state of a translation, across lines and passes. */

typedef struct Cond {
    bool active;  /* this branch's lines are assembled */
    bool taken;   /* a branch of this if was (or is) assembled */
    bool outer;   /* the lines around the if are assembled */
    bool in_else; /* the else has been seen */
} Cond;

typedef struct A09 {
    Cond *conds;
    size_t nconds;
    size_t condcap;
    int dp;       /* the page SETDP gave (0 to start), or -1 for none */
    /* The address, while tr69 can tell it: after an ORG, as far as lines
       whose sizes it doesn't work out (instructions and data), which only
       RMB, RZB, FILL and the like move on. Enough for names given to
       addresses by RMB (cocodefs.asm's), which an ORG can use. */
    bool loc_known;
    int32_t loc;
    bool line_known; /* the address at the start of the current line */
    int32_t line_loc;
} A09;

static A09 *state(Tr *t)
{
    return t->dialect;
}

/* Whether the current line is assembled (not in a branch a09 skips). */
static bool active(Tr *t)
{
    A09 *a = state(t);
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
 * Names: case-insensitive, as a09 upper-cases them, and only their first
 * NAME_CHARS characters count (parsename keeps no more than its
 * maxidlen, MAXIDLEN by default, which SYMLEN can only lower: symlen()).
 * So a name has a spelling: the symbol for its first NAME_CHARS
 * characters (its prefix) holds the name as first defined, in full
 * (TrSym.spelling). A symbol is that spelling's, and a use spelled otherwise is written as the definition
 * is, with a warning (docs/PLAN.md, "The a09 dialect (milestone 11)").
 */
#define NAME_CHARS 32

static StrId upper_key(Tr *t, const char *s, size_t len)
{
    StrBuf buf = STRBUF_INIT;
    for (size_t i = 0; i < len; i++)
        sb_appendc(&buf, (char)upper((unsigned char)s[i]));
    StrId key = tr_intern(t, sb_cstr(&buf), len);
    sb_free(&buf);
    return key;
}

static StrId prefix_key(Tr *t, const char *s, size_t len)
{
    return upper_key(t, s, len < NAME_CHARS ? len : NAME_CHARS);
}

/* The spelling of the name [*s, *s + *len) to a09: its definition's, if any. */
static void spell(Tr *t, const char **s, size_t *len)
{
    StrId spelling = tr_sym(t, prefix_key(t, *s, *len))->spelling;
    if (spelling) {
        *s = strpool_str(&t->pool, spelling);
        *len = strpool_len(&t->pool, spelling);
    }
}

/* The symbol for the name [s, s + len). */
static StrId name_key(Tr *t, const char *s, size_t len)
{
    spell(t, &s, &len);
    return upper_key(t, s, len);
}

/* The name defined at [s, s + len) in the first pass, or by -D: its symbol. */
static StrId define_key(Tr *t, const char *s, size_t len)
{
    StrId prefix = prefix_key(t, s, len);
    if (!tr_sym(t, prefix)->spelling) {
        StrId spelling = tr_intern(t, s, len);
        tr_sym(t, prefix)->spelling = spelling; /* tr_intern may move the table */
    }
    return name_key(t, s, len);
}

/*
 * The definition's spelling, if a09 takes the name [s, s + len) as
 * another spelling of a name defined; else NULL.
 */
static const char *other_spelling(Tr *t, const char *s, size_t len)
{
    const char *def = s;
    size_t n = len;
    spell(t, &def, &n);
    return upper_key(t, def, n) != upper_key(t, s, len) ? def : NULL;
}

/*
 * The name as ca69 reads it, in the case it was written (the translation
 * starts with .case -), or as defined if a09 takes it as another spelling
 * of that name: a '.' after the first character becomes '_', and
 * tr_name's renaming adds '_'s when that is another name.
 */
static void put_name(Tr *t, StrBuf *out, const char *s, size_t len)
{
    const char *def = other_spelling(t, s, len);
    if (def) {
        s = def;
        len = strlen(def);
    }
    StrId key = upper_key(t, s, len);
    size_t extra = strlen(tr_name(t, key)) - len;
    for (size_t i = 0; i < len; i++)
        sb_appendc(out, i && s[i] == '.' ? '_' : s[i]);
    for (size_t i = 0; i < extra; i++)
        sb_appendc(out, '_');
}

/* Expressions. */

typedef struct Ex {
    StrBuf text;  /* the ca65 expression */
    int prec;     /* ca65's level of its operator: 0 a term; 1 * / .mod & ^ << >>;
                     2 + - |; 3 the comparisons */
    bool known;   /* the value is known to the translator */
    int32_t value;
    bool forward; /* uses a name defined later (a09 isn't certain of its value) */
    bool star;    /* uses '*' */
    bool empty;   /* nothing was read */
} Ex;

static void ex_init(Ex *e)
{
    memset(e, 0, sizeof *e);
    sb_init(&e->text);
}

static int32_t wrap(uint32_t v)
{
    return v <= INT32_MAX ? (int32_t)v : -(int32_t)(~v) - 1;
}

/* a09's binary operators, by its precedence (a higher level binds tighter). */
typedef enum Op {
    OP_NONE, OP_MUL, OP_DIV, OP_MOD, OP_ADD, OP_SUB, OP_SHL, OP_SHR, OP_LT, OP_LE, OP_GT,
    OP_GE, OP_EQ, OP_NE, OP_AND, OP_XOR, OP_OR
} Op;

static const struct {
    int level;       /* a09's */
    int prec;        /* ca65's, as in Ex */
    const char *ca65;
} ops[] = {
    [OP_NONE] = { 0, 0, "" },
    [OP_MUL] = { 10, 1, "*" },  [OP_DIV] = { 10, 1, "/" },  [OP_MOD] = { 10, 1, " .mod " },
    [OP_ADD] = { 9, 2, "+" },   [OP_SUB] = { 9, 2, "-" },
    [OP_SHL] = { 8, 1, "<<" },  [OP_SHR] = { 8, 1, ">>" },
    [OP_LT] = { 7, 3, "<" },    [OP_LE] = { 7, 3, "<=" },   [OP_GT] = { 7, 3, ">" },
    [OP_GE] = { 7, 3, ">=" },
    [OP_EQ] = { 6, 3, "=" },    [OP_NE] = { 6, 3, "<>" },
    [OP_AND] = { 5, 1, "&" },   [OP_XOR] = { 4, 1, "^" },   [OP_OR] = { 3, 2, "|" },
};

/* The operator at `i`, and its length; OP_NONE if there is none. */
static Op read_op(const Line *l, size_t i, size_t *len)
{
    int c = at(l, i), n = at(l, i + 1);
    *len = 1;
    switch (c) {
    case '*': return OP_MUL;
    case '/': return OP_DIV;
    case '%': return OP_MOD;
    case '+': return OP_ADD;
    case '-': return OP_SUB;
    case '&': return OP_AND;
    case '^': return OP_XOR;
    case '|': return OP_OR;
    case '<':
        if (n == '<' || n == '=')
            *len = 2;
        return n == '<' ? OP_SHL : n == '=' ? OP_LE : OP_LT;
    case '>':
        if (n == '>' || n == '=')
            *len = 2;
        return n == '>' ? OP_SHR : n == '=' ? OP_GE : OP_GT;
    case '=':
        if (n == '=')
            *len = 2;
        return OP_EQ;
    case '!':
        if (n != '=')
            return OP_NONE;
        *len = 2;
        return OP_NE;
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

/* `e` op `r`, into `e`: ca65's text, parenthesized where a09 groups otherwise. */
static void combine(Ctx *c, Ex *e, Op op, Ex *r, size_t op_col)
{
    int prec = ops[op].prec;
    StrBuf text = STRBUF_INIT;
    paren(&text, e, e->prec > prec);
    sb_append(&text, ops[op].ca65);
    paren(&text, r, r->prec >= prec);
    sb_free(&e->text);
    e->text = text;
    e->prec = prec;

    if ((op == OP_DIV || op == OP_MOD) && r->known && r->value == 0 && !c->quiet)
        tr_error(c->t, op_col, "division by zero");
    if (e->known && r->known) {
        int32_t x = e->value, y = r->value;
        uint32_t a = (uint32_t)x, b = (uint32_t)y;
        switch (op) {
        case OP_MUL: e->value = wrap(a * b); break;
        case OP_DIV:
        case OP_MOD:
            if (y == 0 || (x == INT32_MIN && y == -1))
                e->value = 0;
            else
                e->value = op == OP_DIV ? x / y : x % y;
            break;
        case OP_ADD: e->value = wrap(a + b); break;
        case OP_SUB: e->value = wrap(a - b); break;
        case OP_SHL: e->value = b >= 32 ? 0 : wrap(a << b); break;
        case OP_SHR: e->value = b >= 32 ? (x < 0 ? -1 : 0) : x >> b; break;
        case OP_LT: e->value = x < y; break;
        case OP_LE: e->value = x <= y; break;
        case OP_GT: e->value = x > y; break;
        case OP_GE: e->value = x >= y; break;
        case OP_EQ: e->value = x == y; break;
        case OP_NE: e->value = x != y; break;
        case OP_AND: e->value = wrap(a & b); break;
        case OP_XOR: e->value = wrap(a ^ b); break;
        case OP_OR: e->value = wrap(a | b); break;
        case OP_NONE: break;
        }
    }
    e->known = e->known && r->known;
    e->forward = e->forward || r->forward;
    e->star = e->star || r->star;
    e->empty = false;
}

static size_t binary(Ctx *c, size_t i, Ex *e, int level, uint32_t star_off);

/* Digits in base `base`; their value wraps at 32 bits. */
static size_t digits(const Line *l, size_t i, unsigned base, uint32_t *v)
{
    *v = 0;
    for (;; i++) {
        int ch = at(l, i);
        unsigned d = is_digit(ch)               ? (unsigned)(ch - '0')
                     : ch >= 'a' && ch <= 'f' ? (unsigned)(ch - 'a' + 10)
                     : ch >= 'A' && ch <= 'F' ? (unsigned)(ch - 'A' + 10)
                                              : 99;
        if (d >= base)
            return i;
        *v = *v * base + d;
    }
}

/*
 * A factor (scanfactor): a name, a number, '*', a character, an
 * expression in parentheses, or a unary operator and a factor. `star_off`
 * is how far ca69's '*' is past a09's at this point (in a data list).
 */
static size_t factor(Ctx *c, size_t i, Ex *e, uint32_t star_off)
{
    const Line *l = c->l;
    Tr *t = c->t;
    StrBuf *out = &e->text;
    i = skip_blank(l, i);
    int ch = at(l, i);
    e->prec = 0;
    e->known = true;
    uint32_t v = 0;
    if (ch == '-' || ch == '+' || ch == '~' || ch == '!') {
        Ex r;
        ex_init(&r);
        i = factor(c, i + 1, &r, star_off);
        if (ch == '!')
            sb_append(out, "(!");
        else if (ch != '+')
            sb_appendc(out, (char)ch);
        paren(out, &r, r.prec > 0 && ch != '!');
        if (ch == '!')
            sb_appendc(out, ')');
        int32_t x = r.value;
        e->value = ch == '-' ? wrap(0u - (uint32_t)x) : ch == '~' ? ~x : ch == '!' ? !x : x;
        e->known = r.known;
        e->forward = r.forward;
        e->star = r.star;
        e->empty = r.empty;
        sb_free(&r.text);
        return i;
    }
    if (is_alpha(ch)) {
        size_t end = i;
        while (is_name_char(at(l, end)))
            end++;
        TrSym *s = tr_sym(t, name_key(t, l->s + i, end - i));
        if (!s->defined && !c->quiet)
            tr_error(t, col(c, i), "'%.*s' is not defined", (int)(end - i), l->s + i);
        const char *def = c->quiet ? NULL : other_spelling(t, l->s + i, end - i);
        if (def)
            tr_warning(t, col(c, i), "'%.*s' is '%s' to a09, which reads only a name's "
                       "first %d characters: written as '%s'", (int)(end - i), l->s + i,
                       def, NAME_CHARS, def);
        s = tr_sym(t, name_key(t, l->s + i, end - i)); /* other_spelling may move the table */
        if (!s->seen)
            e->forward = true;
        e->known = s->seen && s->known;
        v = (uint32_t)s->value;
        put_name(t, out, l->s + i, end - i);
        i = end;
    } else if (is_digit(ch)) {
        size_t end = digits(l, i, 10, &v);
        int after = upper(at(l, end));
        if (after == 'B' || after == 'F') {
            if (!c->quiet)
                tr_error(t, col(c, i), "a09's local labels ('%.*s') aren't supported",
                         (int)(end + 1 - i), l->s + i);
            e->known = false;
            end++;
        }
        sb_printf(out, "%lu", (unsigned long)v);
        i = end;
    } else if (ch == '$' || ch == '@') {
        size_t end = digits(l, i + 1, ch == '$' ? 16 : 8, &v);
        /* ca65 has no octal. */
        if (ch == '@' || end == i + 1)
            sb_printf(out, "$%X", (unsigned)v);
        else
            sb_appendn(out, l->s + i, end - i);
        i = end;
    } else if (ch == '%') {
        /* scanbin keeps 16 bits, as a short. */
        size_t end = digits(l, i + 1, 2, &v);
        v = (uint32_t)(int32_t)(int16_t)(uint16_t)v;
        if (end - i - 1 <= 15 && end > i + 1)
            sb_appendn(out, l->s + i, end - i);
        else
            sb_printf(out, "%d", (int)(int32_t)v);
        i = end;
    } else if (ch == '*') {
        i++;
        e->known = state(t)->line_known;
        v = (uint32_t)state(t)->line_loc;
        e->star = true;
        if (star_off)
            sb_printf(out, "(*-%u)", (unsigned)star_off);
        else
            sb_appendc(out, '*');
    } else if (ch == '\'') {
        /* scanchar: the character after the quote, then a closing quote if
           there is one; a char, signed on the machines a09 is built for. */
        i++;
        int8_t sc = (int8_t)at(l, i);
        if (i < l->n)
            i++;
        if (at(l, i) == '\'')
            i++;
        v = (uint32_t)(int32_t)sc;
        if (sc >= 0x20 && sc < 0x7F && sc != '\'' && sc != '\\')
            sb_printf(out, "'%c'", sc);
        else if (sc >= 0)
            sb_printf(out, "$%02X", (unsigned)sc);
        else
            sb_printf(out, "(%d)", sc);
    } else if (ch == '(') {
        size_t open = i;
        Ex in;
        ex_init(&in);
        i = binary(c, i + 1, &in, 0, star_off);
        i = skip_blank(l, i);
        if (at(l, i) == ')')
            i++;
        else if (!c->quiet)
            tr_error(t, col(c, i), "')' expected, to close the '(' at column %lu",
                     (unsigned long)col(c, open) + 1);
        sb_printf(out, "(%s)", sb_cstr(&in.text));
        e->known = in.known;
        e->forward = in.forward;
        e->star = in.star;
        v = (uint32_t)in.value;
        sb_free(&in.text);
    } else {
        if (!c->quiet) {
            if (i >= l->n || is_blank(ch))
                tr_error(t, col(c, i), "a value is needed here");
            else
                tr_error(t, col(c, i), "a09 can't read a value at '%c'", ch);
        }
        e->known = false;
        e->empty = true;
        sb_appendc(out, '0');
    }
    e->value = wrap(v);
    return i;
}

/*
 * Factors and operators (scanexpr) whose operators bind at least as
 * tightly as `level`, from `i`, into `e` (initialized here). a09 skips
 * blanks before an operator, so an operator after blanks continues the
 * expression. Returns where it ends: at what isn't an operator, after
 * the blanks before it.
 */
static size_t binary(Ctx *c, size_t i, Ex *e, int level, uint32_t star_off)
{
    const Line *l = c->l;
    ex_init(e);
    i = factor(c, i, e, star_off);
    for (;;) {
        size_t op_at = skip_blank(l, i), len;
        Op op = read_op(l, op_at, &len);
        if (op == OP_NONE || ops[op].level < level)
            return op == OP_NONE ? op_at : i;
        Ex r;
        i = binary(c, op_at + len, &r, ops[op].level + 1, star_off);
        combine(c, e, op, &r, col(c, op_at));
        sb_free(&r.text);
    }
}

static size_t expr(Ctx *c, size_t i, Ex *e, uint32_t star_off)
{
    return binary(c, i, e, 0, star_off);
}

/* An 8-bit value: a09 keeps the low byte of any value; ca69 takes -128 to 255. */
static void put_byte(Ctx *c, StrBuf *out, const Ex *e)
{
    if (e->known && e->value >= -128 && e->value <= 255) {
        sb_appendn(out, sb_cstr(&e->text), e->text.len);
        return;
    }
    bool paren_already = e->prec == 0 && e->text.data[0] == '(';
    sb_printf(out, paren_already ? "%s%s" : "%s(%s)", tr_directive(c->t, ".lobyte"),
              sb_cstr(&e->text));
}

/* A 16-bit value: a09 keeps the low 16 bits; ca69 takes -32768 to 65535. */
static void put_word(Ctx *c, StrBuf *out, const Ex *e)
{
    if (!e->known || (e->value >= -32768 && e->value <= 65535)) {
        sb_appendn(out, sb_cstr(&e->text), e->text.len);
        return;
    }
    bool paren_already = e->prec == 0 && e->text.data[0] == '(';
    sb_printf(out, paren_already ? "%s%s" : "%s(%s)", tr_directive(c->t, ".loword"),
              sb_cstr(&e->text));
}

/* Writing a statement: its label, mnemonic and operand, and the comment from `rest`. */

static void put_label(Ctx *c)
{
    if (!c->f->label_end)
        return;
    tr_block(c->t);
    StrBuf name = STRBUF_INIT;
    put_name(c->t, &name, c->l->s, c->f->label_end);
    tr_define_name(c->t, sb_cstr(&name), false);
    sb_free(&name);
}

static void put_comment(Ctx *c, size_t rest)
{
    rest = skip_blank(c->l, rest);
    if (rest < c->l->n)
        tr_comment(c->t, col(c, rest), c->l->s + rest, c->l->n - rest);
}

/*
 * After an operand ending at `rest`, the rest of the line is comment, as
 * a09 takes it: after a blank, or from a ';'. Anything else right after
 * the operand is an error to a09.
 */
static size_t check_end(Ctx *c, size_t rest)
{
    int ch = at(c->l, rest);
    if (ch && ch != ';' && !is_blank(ch) && !(rest && is_blank(at(c->l, rest - 1))))
        tr_error(c->t, col(c, rest), "a09 can't read the operand from '%c'", ch);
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

/* The line, as a comment: for directives that make nothing, and lines a09 skips. */
static void line_as_comment(Tr *t, const Line *l)
{
    if (!l->n) {
        tr_end_line(t);
        return;
    }
    int c0 = at(l, 0);
    if (c0 == ';') {
        tr_append(t, l->s, l->n);
    } else if (c0 == '*' || is_blank(c0)) {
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

/* A label's definition; false (reported) if it can't be one. */
static bool define(Ctx *c, bool variable)
{
    const Line *l = c->l;
    size_t len = c->f->label_end;
    if (is_digit(at(l, 0))) {
        tr_error(c->t, 0, "a09's local labels ('%.*s') aren't supported", (int)len, l->s);
        return false;
    }
    const char *def = other_spelling(c->t, l->s, len);
    TrSym *s = tr_sym(c->t, name_key(c->t, l->s, len));
    bool again = s->seen && !(variable && s->variable);
    if (def && again) {
        tr_error(c->t, 0, "'%.*s' is defined twice: a09 reads only a name's first %d "
                 "characters, and takes it as '%s'", (int)len, l->s, NAME_CHARS, def);
        return false;
    }
    if (again) {
        tr_error(c->t, 0, "'%.*s' is defined twice", (int)len, l->s);
        return false;
    }
    if (def)
        tr_warning(c->t, 0, "'%.*s' is '%s' to a09, which reads only a name's first %d "
                   "characters: written as '%s'", (int)len, l->s, def, NAME_CHARS, def);
    s->seen = true;
    s->variable = variable;
    A09 *a = state(c->t);
    s->known = a->line_known;
    s->value = a->line_loc;
    return true;
}

/* A value a09 needs to know when it reads the line (tr69 does too). */
static bool known_value(Ctx *c, const Ex *e, const char *what)
{
    if (e->forward || !e->known) {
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

/* FCB, FDB and FCW: values separated by commas; FCB takes "strings" too. */
static void data_list(Ctx *c, int size)
{
    const Line *l = c->l;
    StrBuf operand = STRBUF_INIT, item = STRBUF_INIT;
    size_t i = c->f->operand;
    uint32_t offset = 0; /* bytes before this item */
    for (;;) {
        i = skip_blank(l, i);
        sb_clear(&item);
        if (size == 1 && at(l, i) == '"') {
            size_t start = ++i;
            while (i < l->n && at(l, i) != '"')
                i++;
            put_bytes(&item, (const unsigned char *)l->s + start, i - start);
            offset += (uint32_t)(i - start);
            if (at(l, i) == '"')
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
        i = skip_blank(l, i);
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

/* FCC and FCS: one string, after a delimiter of any kind; FCS sets the last byte's high bit. */
static void fcc(Ctx *c, bool fcs)
{
    const Line *l = c->l;
    size_t i = c->f->operand;
    if (i >= l->n) {
        as_comment(c);
        return;
    }
    int delim = at(l, i++);
    size_t start = i;
    while (i < l->n && at(l, i) != delim)
        i++;
    size_t end = i;
    if (at(l, i) == delim)
        i++;
    if (end == start) {
        as_comment(c);
        return;
    }
    unsigned char *bytes = xmalloc(end - start);
    memcpy(bytes, l->s + start, end - start);
    if (fcs)
        bytes[end - start - 1] |= 0x80;
    StrBuf operand = STRBUF_INIT;
    put_bytes(&operand, bytes, end - start);
    free(bytes);
    i = check_end(c, i);
    tr_block(c->t)->bytes = true;
    statement(c, tr_directive(c->t, ".byte"), sb_cstr(&operand), i);
    sb_free(&operand);
}

static void org(Ctx *c)
{
    Ex e;
    size_t i = expr(c, c->f->operand, &e, 0);
    if (!known_value(c, &e, "ORG")) {
        sb_free(&e.text);
        return;
    }
    if (e.value < 0 || e.value > 0xFFFF) {
        tr_error(c->t, col(c, c->f->operand), "ORG's address, $%X, is outside $0000-$FFFF",
                 (unsigned)e.value);
    } else {
        i = check_end(c, i);
        /* The label stays at the end of the block before. */
        if (c->f->label_end) {
            put_label(c);
            tr_end_line(c->t);
        }
        tr_org(c->t, (uint32_t)e.value);
        Fields f = *c->f;
        f.label_end = 0;
        Ctx c2 = { c->t, c->l, &f, false };
        statement(&c2, tr_directive(c->t, ".org"), sb_cstr(&e.text), i);
    }
    sb_free(&e.text);
}

/*
 * EQU and SET: `name = value`. A name SET more than once (in the lines
 * this version assembles) is a variable, `.set`, whose value ca69 must
 * know on its line.
 */
static void equ(Ctx *c, bool set)
{
    Tr *t = c->t;
    Ex e;
    size_t i = expr(c, c->f->operand, &e, 0);
    StrId key = c->f->label_end ? name_key(t, c->l->s, c->f->label_end) : 0;
    bool variable = set && key && tr_sym(t, key)->defs > 1;
    if (!c->f->label_end) {
        tr_error(t, col(c, c->f->op), "%s needs a label", set ? "SET" : "EQU");
    } else if ((!variable || known_value(c, &e, "SET")) && define(c, variable)) {
        i = check_end(c, i);
        TrSym *s = tr_sym(t, key);
        s->known = e.known && !e.forward;
        s->value = e.value;
        if (e.star)
            tr_block(t);
        StrBuf name = STRBUF_INIT;
        put_name(t, &name, c->l->s, c->f->label_end);
        if (variable) {
            tr_field(t, 0, sb_cstr(&name));
            tr_field(t, col(c, c->f->op), tr_directive(t, ".set"));
        } else {
            tr_define_name(t, sb_cstr(&name), true);
            tr_field(t, col(c, c->f->op), "=");
        }
        tr_field(t, col(c, c->f->operand), sb_cstr(&e.text));
        put_comment(c, i);
        tr_end_line(t);
        sb_free(&name);
    }
    sb_free(&e.text);
}

/* RMB, RZB and FILL: space, uninitialized or filled. */
static void reserve(Ctx *c, const char *what)
{
    Tr *t = c->t;
    bool fill = strcmp(what, "FILL") == 0;
    Ex v, n;
    size_t i = c->f->operand;
    ex_init(&v);
    if (fill) {
        i = expr(c, i, &v, 0);
        i = skip_blank(c->l, i);
        if (at(c->l, i) != ',') {
            tr_error(t, col(c, i), "FILL needs a value, a comma and a count");
            sb_free(&v.text);
            return;
        }
        i++;
    }
    i = expr(c, i, &n, 0);
    if (known_value(c, &n, fill ? "FILL's count" : what)) {
        i = check_end(c, i);
        StrBuf operand = STRBUF_INIT;
        sb_append(&operand, sb_cstr(&n.text));
        if (fill) {
            sb_append(&operand, ", ");
            put_byte(c, &operand, &v);
        } else if (strcmp(what, "RZB") == 0) {
            sb_append(&operand, ", 0");
        }
        if (fill || strcmp(what, "RZB") == 0)
            tr_block(t)->bytes = true;
        statement(c, tr_directive(t, ".res"), sb_cstr(&operand), i);
        sb_free(&operand);
    }
    sb_free(&v.text);
    sb_free(&n.text);
}

/*
 * SETDP [page]: a09's direct page, or none at all without a page. It is a
 * comment in the translation: ca69 keeps its default page, 0, and tr69
 * forces direct or extended addressing where a09's page chooses otherwise
 * (memory()). ca69's .setdp wouldn't do: under it, ca69 rejects a forced
 * direct address outside the page, which a09 takes, keeping its low byte.
 */
static void setdp(Ctx *c)
{
    Tr *t = c->t;
    size_t i = c->f->operand;
    if (i >= c->l->n || at(c->l, i) == ';') {
        state(t)->dp = -1;
        as_comment(c);
        return;
    }
    Ex e;
    expr(c, i, &e, 0);
    if (known_value(c, &e, "SETDP")) {
        /* a09 takes the page's low byte. */
        state(t)->dp = (int)(e.value & 0xFF);
        as_comment(c);
    }
    sb_free(&e.text);
}

/*
 * SYMLEN: how many of a name's characters a09 reads, 6 to its default of
 * NAME_CHARS. Only that default is supported: a09 doesn't reset it
 * between its passes, so a lower one would count in its first pass only
 * from the SYMLEN on, and in the second from the start.
 */
static void symlen(Ctx *c)
{
    Ex e;
    expr(c, c->f->operand, &e, 0);
    if (known_value(c, &e, "SYMLEN")) {
        if (e.value < NAME_CHARS)
            tr_error(c->t, col(c, c->f->operand), "tr69 reads a name's first %d characters, "
                     "as a09 does by default: a lower SYMLEN isn't supported", NAME_CHARS);
        else
            as_comment(c);
    }
    sb_free(&e.text);
}

/* Instructions (scanoperands09 and the routines that call it). */

enum { R_D, R_X, R_Y, R_U, R_S, R_PCR, R_PC, R_A, R_B, R_CC, R_DP, R_NONE };
static const char *const reg_names[] = { "d", "x", "y", "u", "s", "pcr", "pc",
                                          "a", "b", "cc", "dp" };

/* The register named at `i` (a whole name, in any case), or R_NONE. */
static int regnum(const Line *l, size_t i, size_t *len)
{
    for (int r = 0; r < R_NONE; r++) {
        size_t n = strlen(reg_names[r]), k = 0;
        while (k < n && (at(l, i + k) | 0x20) == reg_names[r][k])
            k++;
        if (k == n && !is_name_char(at(l, i + n))) {
            *len = n;
            return r;
        }
    }
    *len = 0;
    return R_NONE;
}

static bool index_reg(int r)
{
    return r == R_X || r == R_Y || r == R_U || r == R_S;
}

/*
 * The size a09 chooses for a memory operand or an offset that no prefix
 * forces, as a prefix for ca69: '>' when a09 isn't certain of the value
 * (a name defined later), and otherwise none, since ca69 chooses as a09
 * does from a known value.
 */
static char size_prefix(const Ex *e)
{
    return e->forward ? '>' : 0;
}

/*
 * For a known address that no prefix forces, the prefix that makes ca69
 * (its page 0) choose what a09 does with its page `dp` (-1 for none): a09
 * chooses direct if the address is in the page, and extended otherwise.
 */
static char page_prefix(int dp, int32_t value, const Opcode *op)
{
    if (dp == 0)
        return 0; /* ca69's choice is a09's */
    bool direct = dp > 0 && (uint32_t)(uint16_t)value - (uint32_t)dp * 256 < 256;
    if (direct)
        return '<';
    bool ca69_direct = value >= 0 && value <= 255;
    return ca69_direct && op->mem[MEM_EXT] != OPCODE_NONE ? '>' : 0;
}

/*
 * ",R+", ",--R" and the like (scanspecial), from the register at `i`;
 * appends them to `out` and returns where they end.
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
    size_t after = skip_blank(l, i + len);
    if ((r == R_A || r == R_B || r == R_D) && at(l, after) == ',') {
        /* An accumulator offset. */
        size_t reg = skip_blank(l, after + 1);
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
        else if (op->imm_size == 2)
            put_word(c, out, &e);
        else
            sb_appendn(out, sb_cstr(&e.text), e.text.len);
        sb_free(&e.text);
    } else {
        char prefix = 0;
        size_t pre = i;
        if (at(l, i) == '<') {
            i++;
            prefix = '<';
            if (at(l, i) == '<') {
                i++;
                prefix = 'b';
            }
        } else if (at(l, i) == '>') {
            i++;
            prefix = '>';
        }
        Ex e;
        i = expr(c, i, &e, 0);
        i = skip_blank(l, i);
        if (at(l, i) == ',') {
            /* Indexed (scanindexed), or "0,R+" and the like (TSC's). */
            size_t reg = skip_blank(l, i + 1);
            int base = regnum(l, reg, &len);
            bool zero = e.known && !e.forward && e.value == 0 && !prefix;
            if (zero && (at(l, reg) == '-' || at(l, reg + len) == '+')) {
                i = auto_step(c, reg, indirect, out);
            } else if (index_reg(base) || base == R_PC || base == R_PCR) {
                if (!prefix)
                    prefix = size_prefix(&e);
                /* A known 0 is an offset of 0: 5 bits, or 8 when indirect.
                   ca69 would make it no offset at all. */
                if (zero && index_reg(base))
                    prefix = indirect ? '<' : 'b';
                if (prefix == 'b')
                    sb_append(out, "<<");
                else if (prefix)
                    sb_appendc(out, prefix);
                sb_appendn(out, sb_cstr(&e.text), e.text.len);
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
            /* [n16] is indexed, which a09 takes for an LEA. */
            tr_error(t, col(c, pre), "'%s' needs an indexed operand", op->name);
            sb_free(&e.text);
            return l->n;
        } else if (indirect) {
            /* Extended indirect: always 16 bits. */
            sb_appendn(out, sb_cstr(&e.text), e.text.len);
        } else {
            if (prefix == 'b')
                prefix = '<';
            if (!prefix)
                prefix = size_prefix(&e);
            if (!prefix && e.known)
                prefix = page_prefix(state(t)->dp, e.value, op);
            if (prefix)
                sb_appendc(out, prefix);
            sb_appendn(out, sb_cstr(&e.text), e.text.len);
        }
        sb_free(&e.text);
    }
    if (indirect) {
        i = skip_blank(l, i);
        if (at(l, i) == ']')
            i++;
        else
            tr_error(t, col(c, i), "the indirect operand has no ']'");
        sb_appendc(out, ']');
    }
    return i;
}

/* tfr and exg: two registers and a comma. */
static size_t reg_pair(Ctx *c, size_t i, StrBuf *out)
{
    const Line *l = c->l;
    for (int k = 0; k < 2; k++) {
        size_t len;
        i = skip_blank(l, i);
        if (regnum(l, i, &len) == R_NONE || regnum(l, i, &len) == R_PCR) {
            tr_error(c->t, col(c, i), "a register name is needed here");
            return l->n;
        }
        sb_appendn(out, l->s + i, len);
        i = skip_blank(l, i + len);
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

/* pshs, puls, pshu, pulu: registers separated by commas. */
static size_t reg_list(Ctx *c, const Opcode *op, size_t i, StrBuf *out)
{
    const Line *l = c->l;
    int own = op->name[3] == 's' ? R_S : R_U;
    for (;;) {
        size_t len;
        i = skip_blank(l, i);
        int r = regnum(l, i, &len);
        if (r == R_NONE || r == R_PCR) {
            tr_error(c->t, col(c, i), "a register that can be pushed or pulled is needed here");
            return l->n;
        }
        if (r == own)
            tr_error(c->t, col(c, i), "'%s' can't %s %c", op->name,
                     op->name[1] == 's' ? "push" : "pull", own == R_S ? 'S' : 'U');
        sb_appendn(out, l->s + i, len);
        i = skip_blank(l, i + len);
        if (at(l, i) != ',')
            return i;
        sb_appendc(out, ',');
        i++;
    }
}

static void instruction(Ctx *c, const Opcode *op)
{
    Tr *t = c->t;
    if (c->f->label_end && !define(c, false))
        return;
    size_t i = c->f->operand;
    StrBuf operand = STRBUF_INIT;
    switch (op->kind) {
    case OPND_NONE:
        break;
    case OPND_REL8:
    case OPND_REL16: {
        Ex e;
        i = expr(c, i, &e, 0);
        sb_appendn(&operand, sb_cstr(&e.text), e.text.len);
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
    StrBuf name = STRBUF_INIT;
    sb_appendn(&name, c->l->s + c->f->op, c->f->op_end - c->f->op);
    statement(c, sb_cstr(&name), sb_cstr(&operand), i);
    sb_free(&operand);
    sb_free(&name);
}

/* Directives (pseudoop). */

typedef enum Pseudo {
    PS_ORG, PS_EQU, PS_SET, PS_RMB, PS_RZB, PS_FILL, PS_FCB, PS_FDB, PS_FCC, PS_FCS,
    PS_SETDP, PS_END, PS_IF, PS_IFN, PS_ELSE, PS_ENDIF, PS_SYMLEN, PS_COMMENT, PS_UNSUPPORTED
} Pseudo;

static const struct {
    const char *name;
    Pseudo op;
} pseudos[] = {
    { "else", PS_ELSE },       { "end", PS_END },          { "endif", PS_ENDIF },
    { "equ", PS_EQU },         { "fcb", PS_FCB },          { "fcc", PS_FCC },
    { "fcs", PS_FCS },         { "fcw", PS_FDB },          { "fdb", PS_FDB },
    { "fill", PS_FILL },       { "if", PS_IF },            { "ifn", PS_IFN },
    { "nam", PS_COMMENT },     { "opt", PS_COMMENT },      { "option", PS_COMMENT },
    { "org", PS_ORG },         { "pag", PS_COMMENT },      { "rmb", PS_RMB },
    { "rzb", PS_RZB },         { "set", PS_SET },          { "setdp", PS_SETDP },
    { "setli", PS_COMMENT },   { "setpg", PS_COMMENT },    { "spc", PS_COMMENT },
    { "sttl", PS_COMMENT },    { "symlen", PS_SYMLEN },    { "ttl", PS_COMMENT },
    /* a09's, which the dialect leaves out (docs/PLAN.md, question 4). */
    { "abs", PS_UNSUPPORTED }, { "bin", PS_UNSUPPORTED }, { "binary", PS_UNSUPPORTED },
    { "common", PS_UNSUPPORTED }, { "def", PS_UNSUPPORTED }, { "define", PS_UNSUPPORTED },
    { "dephase", PS_UNSUPPORTED }, { "dup", PS_UNSUPPORTED }, { "endcom", PS_UNSUPPORTED },
    { "endd", PS_UNSUPPORTED }, { "enddef", PS_UNSUPPORTED }, { "endm", PS_UNSUPPORTED },
    { "err", PS_UNSUPPORTED }, { "exitm", PS_UNSUPPORTED }, { "ext", PS_UNSUPPORTED },
    { "extern", PS_UNSUPPORTED }, { "global", PS_UNSUPPORTED }, { "ifc", PS_UNSUPPORTED },
    { "ifd", PS_UNSUPPORTED }, { "ifnc", PS_UNSUPPORTED }, { "ifnd", PS_UNSUPPORTED },
    { "include", PS_UNSUPPORTED }, { "macro", PS_UNSUPPORTED }, { "name", PS_UNSUPPORTED },
    { "phase", PS_UNSUPPORTED }, { "pub", PS_UNSUPPORTED }, { "public", PS_UNSUPPORTED },
    { "reg", PS_UNSUPPORTED }, { "rep", PS_UNSUPPORTED }, { "text", PS_UNSUPPORTED },
};

static int find_pseudo(const char *mnemonic)
{
    for (size_t k = 0; k < sizeof pseudos / sizeof *pseudos; k++) {
        if (strcmp(mnemonic, pseudos[k].name) == 0)
            return (int)k;
    }
    return -1;
}

/*
 * IF, IFN, ELSE and ENDIF: they change which lines are assembled, and are
 * themselves comments in the translation (in either pass, `c->quiet` for
 * the first). The condition must be known: a09's -D values (tr69's -D),
 * and names defined before it.
 */
static void conditional(Ctx *c, Pseudo op)
{
    Tr *t = c->t;
    A09 *a = state(t);
    bool outer = active(t);
    if (op == PS_IF || op == PS_IFN) {
        bool truth = false;
        if (outer) {
            Ex e;
            size_t i = expr(c, c->f->operand, &e, 0);
            if (!c->quiet && (e.forward || !e.known))
                tr_error(t, col(c, c->f->operand), "tr69 needs to know if's condition: write it "
                         "with -D's names, numbers, and names defined before it");
            else if (!c->quiet && at(c->l, skip_blank(c->l, i)) == ',')
                tr_error(t, col(c, skip_blank(c->l, i)), "a09's if with a count of lines to "
                         "skip isn't supported");
            truth = (e.value != 0) == (op == PS_IF);
            sb_free(&e.text);
        }
        a->conds = xgrow(a->conds, &a->condcap, a->nconds + 1, sizeof *a->conds);
        a->conds[a->nconds++] = (Cond){ outer && truth, outer && truth, outer, false };
    } else if (!a->nconds) {
        if (!c->quiet)
            tr_error(t, col(c, c->f->op), "%s without if", op == PS_ELSE ? "else" : "endif");
    } else if (op == PS_ELSE) {
        Cond *k = &a->conds[a->nconds - 1];
        if (k->in_else && !c->quiet)
            tr_error(t, col(c, c->f->op), "a second else for one if");
        k->in_else = true;
        k->active = k->outer && !k->taken;
        k->taken = k->taken || k->active;
    } else {
        a->nconds--;
    }
}

static void pseudo(Ctx *c, Pseudo op)
{
    Tr *t = c->t;
    bool labelled = op != PS_EQU && op != PS_SET && op != PS_ORG && op != PS_COMMENT &&
                    op != PS_SYMLEN;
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
    case PS_RMB:
        reserve(c, "RMB");
        break;
    case PS_RZB:
        reserve(c, "RZB");
        break;
    case PS_FILL:
        reserve(c, "FILL");
        break;
    case PS_FCB:
        data_list(c, 1);
        break;
    case PS_FDB:
        data_list(c, 2);
        break;
    case PS_FCC:
    case PS_FCS:
        fcc(c, op == PS_FCS);
        break;
    case PS_SETDP:
        setdp(c);
        break;
    case PS_SYMLEN:
        symlen(c);
        break;
    case PS_END:
    case PS_COMMENT:
        as_comment(c);
        break;
    case PS_IF:
    case PS_IFN:
    case PS_ELSE:
    case PS_ENDIF:
        break; /* handled before */
    case PS_UNSUPPORTED:
        tr_error(t, col(c, c->f->op), "a09's %.*s isn't supported by tr69's a09 dialect",
                 (int)(c->f->op_end - c->f->op), c->l->s + c->f->op);
        break;
    }
}

/*
 * The address at the start of an assembled line (for its label and '*'),
 * and after it, as far as tr69 can tell (A09.loc_known). The same in both
 * passes, and quiet.
 */
static void locate(Ctx *c, int k, Pseudo op)
{
    A09 *a = state(c->t);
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
    Ex e, n;
    size_t i = c->f->operand;
    switch (op) {
    case PS_ORG:
        expr(&q, i, &e, 0);
        a->loc_known = e.known && !e.forward && e.value >= 0 && e.value <= 0xFFFF;
        a->loc = e.value;
        sb_free(&e.text);
        break;
    case PS_FILL:
        /* The value, then the count, as RMB's. */
        i = expr(&q, i, &e, 0);
        sb_free(&e.text);
        i = skip_blank(c->l, i);
        if (at(c->l, i) != ',') {
            a->loc_known = false;
            break;
        }
        i++;
        /* fall through */
    case PS_RMB:
    case PS_RZB:
        expr(&q, i, &n, 0);
        a->loc_known = a->loc_known && n.known && !n.forward;
        a->loc = wrap((uint32_t)a->loc + (uint32_t)n.value);
        sb_free(&n.text);
        break;
    case PS_FCB:
    case PS_FDB:
    case PS_FCC:
    case PS_FCS:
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

/* The second pass: a line, translated. False after END, to skip the rest of the file. */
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
    if (k >= 0 && (op == PS_IF || op == PS_IFN || op == PS_ELSE || op == PS_ENDIF)) {
        conditional(&c, op);
        line_as_comment(t, l);
        return true;
    }
    if (!active(t)) {
        line_as_comment(t, l);
        return true;
    }
    locate(&c, k, op);
    t->upper = !has_lower(l->s + f.op, f.op_end - f.op);
    if (f.op == f.op_end) {
        if (f.operand < l->n && at(l, f.operand) != ';') {
            tr_error(t, tr_column(l->s, f.operand), "a09 can't read a mnemonic from '%c'",
                     at(l, f.operand));
            return true;
        }
        /* A label alone, then perhaps a comment. */
        if (f.label_end && !define(&c, false))
            return true;
        put_label(&c);
        put_comment(&c, f.operand);
        tr_end_line(t);
        return true;
    }
    if (k >= 0) {
        pseudo(&c, op);
        return op != PS_END;
    }
    const Opcode *opc = opcode_find(f.mnemonic);
    if (!opc || opc->cpu != CPU_6809) {
        tr_error(t, tr_column(l->s, f.op), "'%.*s' isn't a 6809 instruction, or a directive "
                 "of a09's that tr69 reads", (int)(f.op_end - f.op), l->s + f.op);
        return true;
    }
    instruction(&c, opc);
    return true;
}

/* After END: the rest of the file, which a09 doesn't read, as comments. */
static void after_end(Tr *t, const Line *l)
{
    line_as_comment(t, l);
}

/*
 * The first pass: which lines are assembled, so which names are defined
 * (and how often, for SET), the values of EQUs and SETs that ifs use, and
 * the column for tr69's own lines.
 */
static bool find_definitions(Tr *t, const Line *l)
{
    Fields f;
    if (!split(l, &f))
        return true;
    Ctx c = { t, l, &f, true };
    int k = find_pseudo(f.mnemonic);
    Pseudo op = k >= 0 ? pseudos[k].op : PS_UNSUPPORTED;
    if (k >= 0 && (op == PS_IF || op == PS_IFN || op == PS_ELSE || op == PS_ENDIF)) {
        conditional(&c, op);
        return true;
    }
    if (!active(t))
        return true;
    locate(&c, k, op);
    if (f.op != f.op_end && !t->indent)
        t->indent = tr_column(l->s, f.op);
    if (f.label_end && is_alpha(at(l, 0))) {
        StrId key = define_key(t, l->s, f.label_end);
        TrSym *s = tr_sym(t, key);
        s->defined = true;
        s->defs++;
        A09 *a = state(t);
        if (a->line_known) {
            s->seen = s->known = true;
            s->value = a->line_loc;
        }
        if (k >= 0 && (op == PS_EQU || op == PS_SET)) {
            Ex e;
            expr(&c, f.operand, &e, 0);
            s = tr_sym(t, key); /* expr may move the table */
            s->seen = true;
            s->known = e.known && !e.forward;
            s->value = e.value;
            sb_free(&e.text);
        }
    }
    return !(k >= 0 && op == PS_END);
}

void a09_translate(Tr *t, const Tr69Source *srcs, size_t nsrcs)
{
    A09 a;
    memset(&a, 0, sizeof a);
    t->dialect = &a;
    t->fold_case = true;
    t->indent = 0;

    /* -D's names, defined before the first line. */
    const Tr69Options *opt = t->opt;
    for (size_t i = 0; i < opt->ndefines; i++) {
        const char *name = opt->defines[i].name;
        TrSym *s = tr_sym(t, define_key(t, name, strlen(name)));
        s->defined = s->seen = s->known = true;
        s->defs++;
        s->value = opt->defines[i].value;
    }
    tr_each_line(t, srcs, nsrcs, find_definitions, NULL);
    if (!t->indent)
        t->indent = 8;

    /* The second pass starts again: no name seen but -D's. */
    for (size_t i = 0; i < t->symcap; i++) {
        t->syms[i].seen = false;
        t->syms[i].known = false;
        t->syms[i].variable = false;
    }
    a.nconds = 0;
    a.dp = 0;
    a.loc_known = false;
    a.loc = 0;
    t->pos = SRCPOS_NONE;
    for (size_t i = 0; i < opt->ndefines; i++) {
        const char *name = opt->defines[i].name;
        StrId key = name_key(t, name, strlen(name));
        TrSym *s = tr_sym(t, key);
        s->seen = s->known = true;
        s->value = opt->defines[i].value;
        StrBuf sb = STRBUF_INIT;
        put_name(t, &sb, name, strlen(name));
        tr_define_name(t, sb_cstr(&sb), true);
        sb_clear(&sb);
        sb_printf(&sb, "= %ld", (long)s->value);
        tr_field(t, t->indent, sb_cstr(&sb));
        tr_comment(t, t->indent + 16, "; from -D", 9);
        tr_end_line(t);
        sb_free(&sb);
    }
    tr_each_line(t, srcs, nsrcs, translate_line, after_end);
    if (a.nconds) {
        t->pos.col = 0;
        tr_error(t, SIZE_MAX, "an if has no endif");
    }
    free(a.conds);
    t->dialect = NULL;
}
