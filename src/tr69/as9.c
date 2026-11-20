/*
 * The as9 dialect: the Motorola freeware 6809 assembler, as docs/PLAN.md
 * describes it ("as9, as checked"). The reading follows as9's own (as.c,
 * eval.c, pseudo.c, do9.c), so that each operand ends, and the comment
 * starts, where as9's do.
 */

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/mem.h"
#include "common/opcodes.h"
#include "tr69/internal.h"

/* A source line, without its line end. Past its end, it reads as NULs. */
typedef struct Line {
    const char *s;
    size_t n;
} Line;

static int at(const Line *l, size_t i)
{
    return i < l->n ? (unsigned char)l->s[i] : 0;
}

/* as9's character classes (util.c). */
static bool is_delim(int c)
{
    return c == ' ' || c == ':' || c == ';' || c == '\t' || c == '\n' || c == 0;
}

static bool is_white(int c)
{
    return c == ' ' || c == '\n' || c == '\t' || c == '\r';
}

static bool is_alpha(int c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '.';
}

static bool is_alnum(int c)
{
    return is_alpha(c) || (c >= '0' && c <= '9') || c == '$';
}

static size_t skip_white(const Line *l, size_t i)
{
    while (i < l->n && is_white(at(l, i)))
        i++;
    return i;
}

/* A line's fields, as parse_line splits them. */
typedef struct Fields {
    size_t label_end; /* the label is [0, label_end) */
    size_t op;        /* the mnemonic is [op, op_end) */
    size_t op_end;
    size_t operand;   /* the operand (and comment) runs from here to the end */
    char mnemonic[16]; /* in lower case; "" if too long */
} Fields;

/* Split a line into fields; false for a comment line. */
static bool split(const Line *l, Fields *f)
{
    int c = at(l, 0);
    if (l->n == 0 || c == '*' || c == ';')
        return false;
    size_t i = 0;
    while (!is_delim(at(l, i)))
        i++;
    f->label_end = i;
    if (at(l, i) == ':')
        i++;
    i = skip_white(l, i);
    f->op = i;
    while (!is_delim(at(l, i)))
        i++;
    f->op_end = i;
    f->operand = skip_white(l, i);
    size_t len = f->op_end - f->op;
    f->mnemonic[0] = '\0';
    if (len < sizeof f->mnemonic) {
        for (size_t k = 0; k < len; k++) {
            char ch = l->s[f->op + k];
            f->mnemonic[k] = ch >= 'A' && ch <= 'Z' ? (char)(ch - 'A' + 'a') : ch;
        }
        f->mnemonic[len] = '\0';
    }
    return true;
}

/* Translating one line. */
typedef struct Ctx {
    Tr *t;
    const Line *l;
    const Fields *f;
} Ctx;

static size_t col(const Ctx *c, size_t off)
{
    return tr_column(c->l->s, off);
}

/* Expressions. */

typedef struct Ex {
    StrBuf text;   /* the ca65 expression */
    int prec;      /* 0: a term; 1: * / .mod & ^; 2: + - | */
    bool known;    /* the value is known to the translator */
    int32_t value;
    bool forward;  /* uses a symbol defined later */
    bool star;     /* uses '*' */
    char force;    /* '<' or '>' before it, or 0 */
    bool empty;    /* nothing was read */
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

static bool is_op(int c)
{
    return c != 0 && strchr("+-*/&%|^", c) != NULL;
}

/* Digits in base `base`, as get_term reads them; their value wraps at 32 bits. */
static size_t digits(const Line *l, size_t i, unsigned base, uint32_t *v, bool *wrapped)
{
    *v = 0;
    *wrapped = false;
    for (;; i++) {
        int c = at(l, i);
        unsigned d = c >= '0' && c <= '9'   ? (unsigned)(c - '0')
                     : c >= 'a' && c <= 'f' ? (unsigned)(c - 'a' + 10)
                     : c >= 'A' && c <= 'F' ? (unsigned)(c - 'A' + 10)
                                            : 99;
        if (d >= base)
            return i;
        if (*v > (UINT32_MAX - d) / base)
            *wrapped = true;
        *v = *v * base + d;
    }
}

static size_t operations(Ctx *c, size_t i, Ex *e, uint32_t star_off, bool quiet);

/*
 * One term (get_term): an optional '-', then a number, '*', a character
 * or a symbol; anything else is a term worth 0, and nothing is read.
 * `star_off` is how far ca69's '*' is past as9's at this point (in a data
 * list). With `quiet`, a term that reads nothing isn't reported.
 */
static size_t term(Ctx *c, size_t i, Ex *e, uint32_t star_off, bool quiet)
{
    const Line *l = c->l;
    Tr *t = c->t;
    size_t start = i;
    bool minus = at(l, i) == '-';
    if (minus)
        i++;
    while (at(l, i) == '#')
        i++;

    StrBuf *out = &e->text;
    if (minus)
        sb_appendc(out, '-');
    e->prec = 0;
    e->known = true;
    uint32_t v = 0;
    int ch = at(l, i);
    bool wrapped = false;
    if (ch == '%' || ch == '@' || ch == '$') {
        unsigned base = ch == '%' ? 2 : ch == '@' ? 8 : 16;
        size_t end = digits(l, i + 1, base, &v, &wrapped);
        if (end == i + 1) {
            /* "$-01" is 0-01 in as9: worth a warning only where that isn't
               the value meant, read in `base` ("$-10"). */
            uint32_t dec, meant;
            bool w1, w2;
            size_t from = i + 2;
            bool same = (at(l, i + 1) == '-' || at(l, i + 1) == '+') &&
                        digits(l, from, 10, &dec, &w1) == digits(l, from, base, &meant, &w2) &&
                        dec == meant && !w1;
            if (!same)
                tr_warning(t, col(c, i), "'%c' with no digits after it is 0 in as9", ch);
            sb_appendc(out, '0');
        } else if (ch == '@' || wrapped) {
            sb_printf(out, "$%X", (unsigned)v);
        } else {
            sb_appendn(out, l->s + i, end - i);
        }
        i = end;
    } else if (ch >= '0' && ch <= '9') {
        size_t end = digits(l, i, 10, &v, &wrapped);
        if (wrapped || (ch == '0' && end > i + 1))
            sb_printf(out, wrapped ? "$%X" : "%u", (unsigned)v);
        else
            sb_appendn(out, l->s + i, end - i);
        i = end;
    } else if (ch == '*') {
        i++;
        e->known = false;
        e->star = true;
        if (star_off)
            sb_printf(out, "(*-%u)", (unsigned)star_off);
        else
            sb_appendc(out, '*');
    } else if (ch == '\'') {
        i++;
        if (i >= l->n) {
            tr_warning(t, col(c, i - 1), "a ''' with no character after it is 0 in as9");
            sb_appendc(out, '0');
        } else {
            /* as9 reads a char, signed as on the machines it was built for. */
            int8_t sc = (int8_t)l->s[i++];
            v = (uint32_t)(int32_t)sc;
            if (sc >= 0x20 && sc < 0x7F && sc != '\'' && sc != '\\')
                sb_printf(out, "'%c'", sc);
            else if (sc >= 0)
                sb_printf(out, "$%02X", (unsigned)sc);
            else
                sb_printf(out, "(%d)", sc);
        }
    } else if (ch == '(' && t->opt->parentheses) {
        /* The parentheses feature: an expression in parentheses is a term,
           read from left to right like any other. */
        size_t open = i;
        Ex in;
        i = operations(c, i + 1, &in, star_off, false);
        if (at(l, i) == ')')
            i++;
        else
            tr_error(t, col(c, i), "')' expected, to close the '(' at column %lu",
                     (unsigned long)col(c, open) + 1);
        sb_printf(out, "(%s)", sb_cstr(&in.text));
        e->known = in.known;
        e->forward = in.forward;
        e->star = in.star;
        v = (uint32_t)in.value;
        sb_free(&in.text);
    } else if (is_alpha(ch)) {
        size_t end = i;
        while (is_alnum(at(l, end)))
            end++;
        StrId id = tr_intern(t, l->s + i, end - i);
        TrSym *s = tr_sym(t, id);
        if (!s->defined)
            tr_error(t, col(c, i), "'%.*s' is not defined", (int)(end - i), l->s + i);
        if (!s->seen)
            e->forward = true;
        e->known = s->seen && s->known;
        v = (uint32_t)s->value;
        sb_append(out, tr_name(t, id));
        i = end;
    } else {
        /* A term worth 0 (as9 reads ",X" this way). */
        if (!quiet && !(at(l, i) == '+' && !minus)) {
            if (i >= l->n || ch == ' ' || ch == '\t')
                tr_warning(t, col(c, start), "as9 reads a missing value as 0");
            else
                tr_warning(t, col(c, i), "as9 reads no value at '%c', and uses 0", ch);
        }
        if (i == start)
            e->empty = true;
        sb_appendc(out, '0');
    }
    if (minus)
        v = 0u - v;
    e->value = wrap(v);
    return i;
}

static int op_prec(int op)
{
    return op == '+' || op == '-' || op == '|' ? 2 : 1;
}

/*
 * Terms and operators, from `i`, strictly from left to right, into `e`
 * (initialized here). Returns where they end.
 */
static size_t operations(Ctx *c, size_t i, Ex *e, uint32_t star_off, bool quiet)
{
    const Line *l = c->l;
    ex_init(e);
    i = term(c, i, e, star_off, quiet);
    while (is_op(at(l, i))) {
        int op = at(l, i);
        size_t op_at = i++;
        Ex r;
        ex_init(&r);
        i = term(c, i, &r, star_off, false);
        if (e->prec > op_prec(op)) {
            StrBuf sb = STRBUF_INIT;
            sb_printf(&sb, "(%s)", sb_cstr(&e->text));
            sb_free(&e->text);
            e->text = sb;
        }
        if (op == '%')
            sb_append(&e->text, " .mod ");
        else
            sb_appendc(&e->text, (char)op);
        sb_appendn(&e->text, sb_cstr(&r.text), r.text.len);
        e->prec = op_prec(op);
        if ((op == '/' || op == '%') && r.known && r.value == 0)
            tr_error(c->t, col(c, op_at), "division by zero (as9 stops with an arithmetic exception)");
        if (e->known && r.known) {
            uint32_t a = (uint32_t)e->value, b = (uint32_t)r.value;
            switch (op) {
            case '+': e->value = wrap(a + b); break;
            case '-': e->value = wrap(a - b); break;
            case '*': e->value = wrap(a * b); break;
            case '&': e->value = wrap(a & b); break;
            case '|': e->value = wrap(a | b); break;
            case '^': e->value = wrap(a ^ b); break;
            default:
                if (r.value == 0 || (e->value == INT32_MIN && r.value == -1))
                    e->value = 0;
                else
                    e->value = op == '/' ? e->value / r.value : e->value % r.value;
                break;
            }
        }
        e->known = e->known && r.known;
        e->forward = e->forward || r.forward;
        e->star = e->star || r.star;
        e->empty = false;
        sb_free(&r.text);
    }
    return i;
}

/* An expression (eval), from `i`: an optional '<' or '>', then the operations. */
static size_t expr(Ctx *c, size_t i, Ex *e, uint32_t star_off, bool quiet)
{
    char force = 0;
    if (at(c->l, i) == '<' || at(c->l, i) == '>')
        force = c->l->s[i++];
    i = operations(c, i, e, star_off, quiet);
    e->force = force;
    return i;
}

/*
 * Append an 8-bit value. as9 keeps the low byte of whatever value it gets;
 * ca69 takes -128 to 255, so a value that isn't known to fit is written
 * with .lobyte().
 */
static void put_byte(Ctx *c, StrBuf *out, const Ex *e, size_t at_col)
{
    bool fits = e->known && e->value >= -128 && e->value <= 255;
    if (fits) {
        sb_appendn(out, sb_cstr(&e->text), e->text.len);
        return;
    }
    if (e->known && e->force != '<')
        tr_warning(c->t, at_col, "$%X doesn't fit in a byte: as9 keeps the low byte",
                   (unsigned)e->value);
    /* A term in parentheses already, such as (*-1), needs no more. */
    bool paren = e->prec == 0 && e->text.data[0] == '(';
    sb_printf(out, paren ? "%s%s" : "%s(%s)", tr_directive(c->t, ".lobyte"), sb_cstr(&e->text));
}

/* Writing a statement: its label, mnemonic and operand, and the comment from `rest`. */

static void put_label(Ctx *c)
{
    if (!c->f->label_end)
        return;
    tr_block(c->t);
    tr_define(c->t, tr_intern(c->t, c->l->s, c->f->label_end), false);
}

static void put_comment(Ctx *c, size_t rest)
{
    rest = skip_white(c->l, rest);
    if (rest < c->l->n)
        tr_comment(c->t, col(c, rest), c->l->s + rest, c->l->n - rest);
}

static bool ends_operand(int ch)
{
    return ch == 0 || ch == ' ' || ch == '\t' || ch == ';';
}

/*
 * After an operand ending at `rest`, the rest of the line is comment.
 * Returns where the comment starts: after a closing quote, which as9
 * leaves unread ("'R'"), and which the translation has already.
 */
static size_t check_end(Ctx *c, size_t rest)
{
    const Line *l = c->l;
    if (at(l, rest) == '\'' && rest >= 2 && at(l, rest - 2) == '\'' &&
        ends_operand(at(l, rest + 1)))
        return rest + 1;
    int ch = at(l, rest);
    if (!ends_operand(ch))
        tr_warning(c->t, col(c, rest),
                   "as9 ends the operand at '%c', and takes the rest of the line as comment", ch);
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

/* A label's definition, as install() checks it. */
static bool define(Ctx *c, size_t start, size_t end)
{
    const Line *l = c->l;
    if (!is_alpha(at(l, start))) {
        tr_error(c->t, col(c, start), "'%.*s' can't be a name: it must start with a letter, "
                 "'_' or '.'", (int)(end - start), l->s + start);
        return false;
    }
    for (size_t i = start; i < end; i++) {
        if (!is_alnum(at(l, i))) {
            tr_error(c->t, col(c, start), "as9 takes '%.*s' as a label, but no expression can "
                     "use it, and ca69 can't read it", (int)(end - start), l->s + start);
            return false;
        }
    }
    TrSym *s = tr_sym(c->t, tr_intern(c->t, l->s + start, end - start));
    if (s->seen) {
        tr_error(c->t, col(c, start), "'%.*s' is defined twice", (int)(end - start),
                 l->s + start);
        return false;
    }
    s->seen = true;
    return true;
}

/* Directives (pseudo.c). */

typedef enum Pseudo {
    PS_RMB, PS_ZMB, PS_FILL, PS_FCB, PS_FDB, PS_FCC, PS_ORG, PS_EQU, PS_OPT, PS_IGNORED
} Pseudo;

static const struct {
    const char *name;
    Pseudo op;
} pseudos[] = {
    { "bsz", PS_ZMB },  { "end", PS_IGNORED }, { "equ", PS_EQU },   { "fcb", PS_FCB },
    { "fcc", PS_FCC },  { "fdb", PS_FDB },     { "fill", PS_FILL }, { "nam", PS_IGNORED },
    { "name", PS_IGNORED }, { "opt", PS_OPT }, { "org", PS_ORG },   { "pag", PS_IGNORED },
    { "page", PS_IGNORED }, { "rmb", PS_RMB }, { "spc", PS_IGNORED }, { "ttl", PS_IGNORED },
    { "zmb", PS_ZMB },
};

/* A directive written as a comment: the label stays, the rest is comment. */
static void as_comment(Ctx *c)
{
    put_label(c);
    tr_comment(c->t, col(c, c->f->op), c->l->s + c->f->op, c->l->n - c->f->op);
    tr_end_line(c->t);
}

/* A value as9 needs in its first pass, before later symbols are defined. */
static bool first_pass_value(Ctx *c, const Ex *e, const char *what)
{
    if (e->forward) {
        tr_error(c->t, col(c, c->f->operand), "%s uses a symbol defined later: as9 takes it as "
                 "0 in its first pass, and then reports a phasing error or misplaces code", what);
        return false;
    }
    return true;
}

/* FCB and FDB: values separated by commas (and blanks after them). */
static void data_list(Ctx *c, int size)
{
    StrBuf operand = STRBUF_INIT;
    size_t i = c->f->operand;
    unsigned k = 0;
    for (;;) {
        i = skip_white(c->l, i);
        Ex e;
        size_t item = i;
        i = expr(c, i, &e, (uint32_t)(k * (unsigned)size), false);
        if (k++)
            sb_append(&operand, ", ");
        if (size == 1)
            put_byte(c, &operand, &e, col(c, item));
        else
            sb_appendn(&operand, sb_cstr(&e.text), e.text.len);
        sb_free(&e.text);
        if (at(c->l, i) != ',')
            break;
        i++;
    }
    i = check_end(c, i);
    size_t rest = skip_white(c->l, i);
    if (rest > i && at(c->l, rest) == ',')
        tr_warning(c->t, col(c, rest), "as9 ends the list at the blank before this ','");
    tr_block(c->t)->bytes = true;
    statement(c, tr_directive(c->t, size == 1 ? ".byte" : ".word"), sb_cstr(&operand), i);
    sb_free(&operand);
}

/* FCC: the first character is the delimiter. */
static void fcc(Ctx *c)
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
    if (i >= l->n) {
        tr_error(c->t, col(c, c->f->operand), "FCC's text has no closing '%c'", delim);
        return;
    }
    size_t end = i++;
    if (end == start) {
        as_comment(c);
        return;
    }
    StrBuf operand = STRBUF_INIT;
    bool in_string = false;
    for (size_t k = start; k < end; k++) {
        unsigned char ch = (unsigned char)l->s[k];
        bool plain = ch >= 0x20 && ch < 0x7F && ch != '"';
        if (plain && !in_string) {
            sb_append(&operand, operand.len ? ", \"" : "\"");
            in_string = true;
        } else if (!plain) {
            if (in_string)
                sb_appendc(&operand, '"');
            in_string = false;
            sb_printf(&operand, "%s$%02X", operand.len ? ", " : "", ch);
        }
        if (plain)
            sb_appendc(&operand, (char)ch);
    }
    if (in_string)
        sb_appendc(&operand, '"');
    tr_block(c->t)->bytes = true;
    statement(c, tr_directive(c->t, ".byte"), sb_cstr(&operand), i);
    sb_free(&operand);
}

static void org(Ctx *c)
{
    Ex e;
    size_t i = expr(c, c->f->operand, &e, 0, false);
    if (!first_pass_value(c, &e, "ORG")) {
        sb_free(&e.text);
        return;
    }
    if (!e.known) {
        tr_error(c->t, col(c, c->f->operand), "tr69 needs to know ORG's address: write it with "
                 "numbers, characters, and EQUs of those");
    } else if (e.value < 0 || e.value > 0xFFFF) {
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
        Ctx c2 = { c->t, c->l, &f };
        statement(&c2, tr_directive(c->t, ".org"), sb_cstr(&e.text), i);
    }
    sb_free(&e.text);
}

static void equ(Ctx *c)
{
    Ex e;
    size_t i = expr(c, c->f->operand, &e, 0, false);
    if (!c->f->label_end) {
        tr_error(c->t, col(c, c->f->op), "EQU needs a label");
    } else if (first_pass_value(c, &e, "EQU") && define(c, 0, c->f->label_end)) {
        i = check_end(c, i);
        StrId id = tr_intern(c->t, c->l->s, c->f->label_end);
        TrSym *s = tr_sym(c->t, id);
        s->known = e.known;
        s->value = e.value;
        if (e.star)
            tr_block(c->t);
        tr_define(c->t, id, true);
        tr_field(c->t, col(c, c->f->op), "=");
        tr_field(c->t, col(c, c->f->operand), sb_cstr(&e.text));
        put_comment(c, i);
        tr_end_line(c->t);
    }
    sb_free(&e.text);
}

/* head() (util.c): `word`, ignoring case, then the end or a delimiter. */
static bool head(const Line *l, size_t i, const char *word)
{
    size_t n = strlen(word);
    for (size_t k = 0; k < n; k++) {
        int ch = at(l, i + k);
        if (ch >= 'A' && ch <= 'Z')
            ch += 'a' - 'A';
        if (ch != word[k])
            return false;
    }
    int next = at(l, i + n);
    return next == 0 || strchr(" \t\n,+-];*", next) != NULL;
}

static void opt(Ctx *c)
{
    size_t i = c->f->operand;
    static const char *const others[] = { "c", "noc", "contc", "s", "cre", "bin", "s19" };
    const char *list = NULL;
    size_t len = 0;
    if (head(c->l, i, "l")) {
        list = "on";
        len = 1;
    } else if (head(c->l, i, "nol")) {
        list = "off";
        len = 3;
    }
    if (list) {
        StrBuf op = STRBUF_INIT;
        sb_append(&op, tr_directive(c->t, ".list"));
        put_label(c);
        tr_field(c->t, col(c, c->f->op), sb_cstr(&op));
        tr_field(c->t, col(c, i), tr_directive(c->t, list));
        put_comment(c, i + len);
        tr_end_line(c->t);
        sb_free(&op);
        return;
    }
    for (size_t k = 0; k < sizeof others / sizeof *others; k++) {
        if (head(c->l, i, others[k])) {
            as_comment(c);
            return;
        }
    }
    tr_error(c->t, col(c, i), "OPT has no option '%.*s'", (int)(c->l->n - i), c->l->s + i);
}

static void pseudo(Ctx *c, Pseudo op)
{
    Tr *t = c->t;
    if (op != PS_EQU && c->f->label_end && !define(c, 0, c->f->label_end))
        return;
    switch (op) {
    case PS_RMB:
    case PS_ZMB: {
        Ex e;
        size_t i = expr(c, c->f->operand, &e, 0, false);
        if (first_pass_value(c, &e, op == PS_RMB ? "RMB" : "ZMB")) {
            i = check_end(c, i);
            StrBuf operand = STRBUF_INIT;
            sb_append(&operand, sb_cstr(&e.text));
            if (op == PS_ZMB) {
                sb_append(&operand, ", 0");
                tr_block(t)->bytes = true;
            }
            statement(c, tr_directive(t, ".res"), sb_cstr(&operand), i);
            sb_free(&operand);
        }
        sb_free(&e.text);
        break;
    }
    case PS_FILL: {
        Ex v, n;
        size_t i = expr(c, c->f->operand, &v, 0, false);
        if (at(c->l, i) != ',') {
            tr_error(t, col(c, i), "FILL needs a value, a comma and a count");
            sb_free(&v.text);
            break;
        }
        i = expr(c, skip_white(c->l, i + 1), &n, 0, false);
        if (first_pass_value(c, &n, "FILL's count")) {
            i = check_end(c, i);
            StrBuf operand = STRBUF_INIT;
            sb_printf(&operand, "%s, ", sb_cstr(&n.text));
            put_byte(c, &operand, &v, col(c, c->f->operand));
            tr_block(t)->bytes = true;
            statement(c, tr_directive(t, ".res"), sb_cstr(&operand), i);
            sb_free(&operand);
        }
        sb_free(&v.text);
        sb_free(&n.text);
        break;
    }
    case PS_FCB:
        data_list(c, 1);
        break;
    case PS_FDB:
        data_list(c, 2);
        break;
    case PS_FCC:
        fcc(c);
        break;
    case PS_ORG:
        org(c);
        break;
    case PS_EQU:
        equ(c);
        break;
    case PS_OPT:
        opt(c);
        break;
    case PS_IGNORED:
        as_comment(c);
        break;
    }
}

/* Instructions (do9.c). */

enum { R_D, R_X, R_Y, R_U, R_S, R_PC, R_PCR, R_A, R_B, R_CC, R_DP, R_NONE };
static const char *const reg_names[] = { "d", "x", "y", "u", "s", "pc", "pcr",
                                          "a", "b", "cc", "dp" };

/* regnum(): the register named at `i`, or R_NONE; `len` is its name's length. */
static int regnum(const Line *l, size_t i, size_t *len)
{
    for (int r = 0; r < R_NONE; r++) {
        if (head(l, i, reg_names[r])) {
            *len = strlen(reg_names[r]);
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
 * The size prefix to write: the one given, or '>' for a symbol defined
 * later, for which as9 chooses the largest form.
 */
static char size_prefix(const Ex *e)
{
    return e->force ? e->force : e->forward ? '>' : 0;
}

/* An indexed operand (do_indexed), from `i`; returns where it ends. */
static size_t indexed(Ctx *c, size_t i, StrBuf *out)
{
    const Line *l = c->l;
    bool indirect = at(l, i) == '[';
    if (indirect) {
        sb_appendc(out, '[');
        i++;
        if (!memchr(l->s + i, ']', l->n - i))
            tr_error(c->t, col(c, i - 1), "the indirect operand has no ']'");
    }
    size_t len;
    int r = regnum(l, i, &len);
    if (r == R_A || r == R_B || r == R_D) {
        /* abd_index(): the accumulator, a comma, and the index register. */
        sb_appendn(out, l->s + i, 2);
        i += 2;
        if (!index_reg(regnum(l, i, &len)))
            tr_error(c->t, col(c, i), "an index register (X, Y, U or S) is needed here");
        sb_appendn(out, l->s + i, len);
        i += len;
    } else {
        size_t off = i;
        Ex e;
        i = expr(c, i, &e, 0, true);
        if (i < l->n)
            i++; /* the ',' */
        unsigned predec = 0, pstinc = 0;
        while (at(l, i) == '-') {
            predec++;
            i++;
        }
        size_t reg = i;
        int base = regnum(l, i, &len);
        while (is_alpha(at(l, i)))
            i++;
        size_t reg_end = i;
        while (at(l, i) == '+') {
            pstinc++;
            i++;
        }
        bool pc = base == R_PC || base == R_PCR;
        bool step = predec || pstinc;
        if (pc && step)
            tr_error(c->t, col(c, reg), "as9 can't increment or decrement PC");
        else if (!pc && !index_reg(base))
            tr_error(c->t, col(c, reg), "an index register (X, Y, U, S, PC or PCR) is needed here");
        else if (step && !e.empty && !(e.known && e.value == 0))
            tr_error(c->t, col(c, off), "an increment or decrement takes no offset (as9 allows 0)");
        else if (predec > 2 || pstinc > 2)
            tr_error(c->t, col(c, reg), "as9 increments and decrements by 1 or 2 only");
        else if (indirect && (predec == 1 || pstinc == 1))
            tr_error(c->t, col(c, reg), "an indirect operand increments or decrements by 2 only");
        else if (predec && pstinc)
            tr_error(c->t, col(c, reg), "as9 can't both increment and decrement");
        if (!step) {
            char prefix = size_prefix(&e);
            if (prefix)
                sb_appendc(out, prefix);
            if (!e.empty) {
                sb_appendn(out, sb_cstr(&e.text), e.text.len);
            } else if (pc || prefix) {
                /* ",PCR" is the address 0 to as9; ca69 wants the 0 written. */
                sb_appendc(out, '0');
                if (base == R_PCR)
                    tr_warning(c->t, col(c, off), "as9 reads the missing offset as 0, the "
                               "address 0");
            }
        }
        sb_free(&e.text);
        sb_appendc(out, ',');
        for (unsigned k = 0; k < predec; k++)
            sb_appendc(out, '-');
        sb_appendn(out, l->s + reg, reg_end - reg);
        for (unsigned k = 0; k < pstinc; k++)
            sb_appendc(out, '+');
    }
    if (indirect) {
        sb_appendc(out, ']');
        if (at(l, i) == ']')
            i++;
    }
    return i;
}

/* tfr and exg: two registers of the same size, and a comma. */
static size_t reg_pair(Ctx *c, size_t i, StrBuf *out)
{
    const Line *l = c->l;
    int r[2];
    size_t at_reg[2];
    for (int k = 0; k < 2; k++) {
        size_t len, start = i;
        at_reg[k] = i;
        r[k] = regnum(l, i, &len);
        if (r[k] == R_NONE) {
            tr_error(c->t, col(c, i), "a register name is needed here");
            return l->n;
        }
        while (is_alpha(at(l, i)))
            i++;
        sb_appendn(out, l->s + start, i - start);
        if (k == 0) {
            if (at(l, i) != ',') {
                tr_error(c->t, col(c, i), "a ',' is needed after the first register");
                return l->n;
            }
            sb_appendc(out, ',');
            i++;
        }
    }
    if (r[0] == R_PCR || r[1] == R_PCR)
        tr_error(c->t, col(c, at_reg[r[0] == R_PCR ? 0 : 1]),
                 "PCR can't be transferred or exchanged (PC can)");
    else if ((r[0] <= R_PC) != (r[1] <= R_PC))
        tr_error(c->t, col(c, at_reg[0]), "as9 transfers and exchanges only registers of the "
                 "same size");
    return i;
}

/* pshs, puls, pshu, pulu: registers separated by commas. */
static size_t reg_list(Ctx *c, const Opcode *op, size_t i, StrBuf *out)
{
    const Line *l = c->l;
    if (i >= l->n) {
        tr_error(c->t, col(c, c->f->op), "a register list is needed");
        return i;
    }
    /* The stack's own pointer can't be pushed or pulled. */
    int own = op->name[3] == 's' ? R_S : R_U;
    for (;;) {
        size_t len, start = i;
        int r = regnum(l, i, &len);
        if (r == R_NONE || r == R_PCR)
            tr_error(c->t, col(c, i), "'%.*s' isn't a register that can be pushed or pulled",
                     (int)(len ? len : 1), l->s + i);
        else if (r == own)
            tr_error(c->t, col(c, i), "'%s' can't %s %c", op->name,
                     op->name[1] == 's' ? "push" : "pull", own == R_S ? 'S' : 'U');
        while (i < l->n && is_alpha(at(l, i)))
            i++;
        sb_appendn(out, l->s + start, i - start);
        if (at(l, i) != ',')
            return i;
        sb_appendc(out, ',');
        i++;
    }
}

/* set_mode(): how the operand looks. */
enum { M_IMMED, M_IND, M_INDIR, M_OTHER };

static int set_mode(const Line *l, size_t i)
{
    if (at(l, i) == '#')
        return M_IMMED;
    for (size_t p = i; p < l->n && at(l, p) != ' ' && at(l, p) != '\t'; p++) {
        if (at(l, p) == ',')
            return M_IND;
    }
    return at(l, i) == '[' ? M_INDIR : M_OTHER;
}

/* An instruction with a memory operand: immediate, direct, indexed or extended. */
static size_t memory(Ctx *c, const Opcode *op, size_t i, StrBuf *out)
{
    const Line *l = c->l;
    int mode = set_mode(l, i);
    bool imm = op->mem[MEM_IMM] != OPCODE_NONE;
    bool imm_only = imm && op->mem[MEM_DIR] == OPCODE_NONE;
    bool idx_only = !imm && op->mem[MEM_DIR] == OPCODE_NONE;
    /* neg, com, ..., jmp, clr: as9 takes '#' there as part of a value. */
    bool grp2 = !imm && op->mem[MEM_DIR] < 0x10;
    /* lea: as9 skips a '#' and reads the rest as indexed. */
    if (idx_only && at(l, i) == '#') {
        i++;
        mode = M_IND;
    }
    if (imm_only && mode != M_IMMED) {
        tr_error(c->t, col(c, i), "'%s' needs an immediate operand", op->name);
        return l->n;
    }
    if (idx_only && mode != M_IND) {
        tr_error(c->t, col(c, i), "'%s' needs an indexed operand", op->name);
        return l->n;
    }
    if (mode == M_IMMED && !imm && !grp2) {
        tr_error(c->t, col(c, i), "'%s' has no immediate form", op->name);
        return l->n;
    }
    if (mode == M_IND)
        return indexed(c, i, out);
    Ex e;
    if (mode == M_IMMED && imm) {
        size_t start = i + 1;
        i = expr(c, start, &e, 0, false);
        sb_appendc(out, '#');
        if (op->imm_size == 1)
            put_byte(c, out, &e, col(c, start));
        else
            sb_appendn(out, sb_cstr(&e.text), e.text.len);
    } else if (mode == M_INDIR) {
        i = expr(c, i + 1, &e, 0, false);
        sb_printf(out, "[%s]", sb_cstr(&e.text));
        if (at(l, i) == ']')
            i++;
        else
            tr_error(c->t, col(c, i), "the indirect operand has no ']'");
    } else {
        i = expr(c, i, &e, 0, false);
        char prefix = size_prefix(&e);
        if (prefix)
            sb_appendc(out, prefix);
        sb_appendn(out, sb_cstr(&e.text), e.text.len);
    }
    sb_free(&e.text);
    return i;
}

/* The mnemonic `name`, in the case of the line's. */
static const char *mnemonic_case(Ctx *c, const char *name)
{
    return tr_directive(c->t, name);
}

static void instruction(Ctx *c, const Opcode *op)
{
    Tr *t = c->t;
    const Line *l = c->l;
    if (c->f->label_end && !define(c, 0, c->f->label_end))
        return;
    size_t i = c->f->operand;
    StrBuf operand = STRBUF_INIT;
    bool sys = strcmp(c->f->mnemonic, "sys") == 0;
    StrBuf name = STRBUF_INIT;
    if (sys || strcmp(c->f->mnemonic, "cpx") == 0)
        sb_append(&name, mnemonic_case(c, sys ? "swi" : "cmpx"));
    else
        sb_appendn(&name, l->s + c->f->op, c->f->op_end - c->f->op);

    if (sys) {
        /* swi, then the byte: '*' there is a byte past as9's. */
        Ex e;
        i = expr(c, i, &e, 1, false);
        put_byte(c, &operand, &e, col(c, c->f->operand));
        sb_free(&e.text);
    } else {
        switch (op->kind) {
        case OPND_NONE:
            break;
        case OPND_REL8:
        case OPND_REL16: {
            Ex e;
            i = expr(c, i, &e, 0, false);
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
    }
    if (op->kind != OPND_NONE || sys)
        i = check_end(c, i);
    tr_block(t)->bytes = true;
    if (sys) {
        put_label(c);
        tr_field(t, col(c, c->f->op), sb_cstr(&name));
        put_comment(c, i);
        tr_end_line(t);
        tr_field(t, col(c, c->f->op), tr_directive(t, ".byte"));
        tr_field(t, col(c, c->f->operand), sb_cstr(&operand));
        tr_end_line(t);
    } else {
        statement(c, sb_cstr(&name), sb_cstr(&operand), i);
    }
    sb_free(&operand);
    sb_free(&name);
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

static void translate_line(Tr *t, const Line *l)
{
    Fields f;
    if (!split(l, &f)) {
        /* A comment line ('*' becomes ';'), or an empty one. */
        if (l->n) {
            tr_append(t, ";", 1);
            tr_append(t, l->s + 1, l->n - 1);
        }
        tr_end_line(t);
        return;
    }
    Ctx c = { t, l, &f };
    t->upper = !has_lower(l->s + f.op, f.op_end - f.op);
    if (f.op == f.op_end) {
        /* No mnemonic: a label alone, then perhaps a comment. */
        if (f.label_end && !define(&c, 0, f.label_end))
            return;
        put_label(&c);
        put_comment(&c, f.operand);
        tr_end_line(t);
        return;
    }
    for (size_t k = 0; k < sizeof pseudos / sizeof *pseudos; k++) {
        if (strcmp(f.mnemonic, pseudos[k].name) == 0) {
            pseudo(&c, pseudos[k].op);
            return;
        }
    }
    const Opcode *op = opcode_find(strcmp(f.mnemonic, "cpx") == 0 ? "cmpx" : f.mnemonic);
    if (strcmp(f.mnemonic, "sys") == 0)
        op = opcode_find("swi");
    if (!op || op->cpu != CPU_6809) {
        tr_error(t, tr_column(l->s, f.op), "as9 has no mnemonic '%.*s'",
                 (int)(f.op_end - f.op), l->s + f.op);
        return;
    }
    instruction(&c, op);
}

/* Call fn for each line of each source, with t->pos set. */
static void each_line(Tr *t, const Tr69Source *srcs, size_t nsrcs,
                      void (*fn)(Tr *, const Line *))
{
    for (size_t s = 0; s < nsrcs; s++) {
        const char *p = srcs[s].text, *end = p + srcs[s].len;
        t->pos.file = srcfile_add(srcs[s].name);
        t->pos.line = 0;
        t->pos.col = 0;
        while (p < end) {
            const char *nl = memchr(p, '\n', (size_t)(end - p));
            const char *stop = nl ? nl : end;
            Line l = { p, (size_t)(stop - p) };
            /* as9 drops a '\r' before the '\n'. */
            if (nl && l.n && l.s[l.n - 1] == '\r')
                l.n--;
            t->pos.line++;
            fn(t, &l);
            p = nl ? nl + 1 : end;
        }
    }
}

/* Before translating: the names defined, and the column for tr69's own lines. */
static void find_definitions(Tr *t, const Line *l)
{
    Fields f;
    if (!split(l, &f))
        return;
    if (f.label_end) {
        bool name = is_alpha(at(l, 0));
        for (size_t i = 0; i < f.label_end; i++)
            name = name && is_alnum(at(l, i));
        if (name)
            tr_sym(t, tr_intern(t, l->s, f.label_end))->defined = true;
    }
    if (f.op != f.op_end && !t->indent)
        t->indent = tr_column(l->s, f.op);
}

void as9_translate(Tr *t, const Tr69Source *srcs, size_t nsrcs)
{
    t->indent = 0;
    each_line(t, srcs, nsrcs, find_definitions);
    if (!t->indent)
        t->indent = 8;
    each_line(t, srcs, nsrcs, translate_line);
}
