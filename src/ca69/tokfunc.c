#include "ca69/tokfunc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ca69/asm.h"
#include "ca69/cond.h"
#include "common/diag.h"
#include "common/mem.h"
#include "common/strbuf.h"

/* A growable list of tokens. */
typedef struct TokenList {
    Token *toks;
    size_t n;
    size_t cap;
} TokenList;

static void add_token(TokenList *l, const Token *t)
{
    l->toks = xgrow(l->toks, &l->cap, l->n + 1, sizeof *l->toks);
    l->toks[l->n++] = *t;
}

static bool ends_line(const Token *t)
{
    return t->kind == TOK_EOL || t->kind == TOK_EOF;
}

/*
 * Read `l` (taken over), then the current token, before the rest of the
 * input; the first of them becomes current. `fn` is the function that
 * gave the list.
 */
static void push_result(Asm *a, const Token *fn, TokenList *l)
{
    if (asm_cur(a)->kind != TOK_EOF)
        add_token(l, asm_cur(a)); /* (at a source's end, it gives TOK_EOF again) */
    if (l->n == 0) {
        free(l->toks);
        return;
    }
    input_push_result(&a->input, fn->str, &fn->pos, l->toks, l->n);
    asm_advance(a);
}

/*
 * After an error has been reported (or for TOK_INVALID, which has been):
 * skip the rest of the line, without running the functions in it, and
 * make the current token TOK_INVALID, at `pos`, before the line's end.
 */
static void give_up(Asm *a, const SrcPos *pos)
{
    a->funcs_off++;
    while (!ends_line(asm_cur(a)))
        asm_advance(a);
    a->funcs_off--;
    Token bad;
    memset(&bad, 0, sizeof bad);
    bad.kind = TOK_INVALID;
    bad.pos = *pos;
    TokenList l = { NULL, 0, 0 };
    add_token(&l, &bad);
    Token fn;
    memset(&fn, 0, sizeof fn);
    fn.pos = *pos;
    push_result(a, &fn, &l);
}

/* Step past a token of `kind`, or report that `what` was expected and give up. */
static bool expect(Asm *a, TokenKind kind, const char *what, const SrcPos *pos)
{
    if (asm_cur(a)->kind == kind) {
        asm_advance(a);
        return true;
    }
    asm_expected(a, what);
    give_up(a, pos);
    return false;
}

/* A constant argument, as asm_constant; gives up if it isn't one. */
static bool constant(Asm *a, const char *what, const Token *fn, int32_t *value)
{
    if (asm_constant(a, what, value))
        return true;
    give_up(a, &fn->pos);
    return false;
}

/*
 * The function's `)`, the current token, becomes `kind` (a string, or a
 * name) with the text of `sb` (freed).
 */
static void finish(Asm *a, const Token *fn, TokenKind kind, StrBuf *sb)
{
    if (asm_cur(a)->kind != TOK_RPAREN) {
        asm_expected(a, "')'");
        sb_free(sb);
        give_up(a, &fn->pos);
        return;
    }
    Token t;
    memset(&t, 0, sizeof t);
    t.kind = kind;
    t.pos = fn->pos;
    t.space_before = fn->space_before;
    t.str = strpool_intern_n(&a->pool, sb->len ? sb_cstr(sb) : "", sb->len);
    sb_free(sb);
    a->in.cur = t;
}

/* A string argument, appended to `sb`. */
static bool string_arg(Asm *a, const Token *fn, StrBuf *sb)
{
    const Token *t = asm_cur(a);
    if (t->kind != TOK_STRING) {
        asm_expected(a, "a string");
        give_up(a, &fn->pos);
        return false;
    }
    sb_appendn(sb, strpool_str(&a->pool, t->str), strpool_len(&a->pool, t->str));
    asm_advance(a);
    return true;
}

/* .concat(string, ...) */
static void fn_concat(Asm *a, const Token *fn)
{
    if (!expect(a, TOK_LPAREN, "'('", &fn->pos))
        return;
    StrBuf sb = STRBUF_INIT;
    for (;;) {
        if (!string_arg(a, fn, &sb)) {
            sb_free(&sb);
            return;
        }
        if (asm_cur(a)->kind != TOK_COMMA)
            break;
        asm_advance(a);
    }
    finish(a, fn, TOK_STRING, &sb);
}

/*
 * .ident(string): a name, or with the local character ('@') first, a
 * cheap local. With `.case -`, upper-cased, as the scanner does.
 */
static void fn_ident(Asm *a, const Token *fn)
{
    if (!expect(a, TOK_LPAREN, "'('", &fn->pos))
        return;
    SrcPos at = asm_cur(a)->pos;
    StrBuf sb = STRBUF_INIT;
    if (!string_arg(a, fn, &sb)) {
        sb_free(&sb);
        return;
    }
    const ScanOptions *o = &a->opt.scan;
    const char *text = sb.len ? sb_cstr(&sb) : "";
    bool local = sb.len > 0 && text[0] == o->local_char;
    if (memchr(text, '\0', sb.len) ||
        !scanner_is_name(o, text + local, sb.len - (local ? 1 : 0))) {
        diag_error(&at, "\"%s\" isn't a name, so '.ident' can't make one of it", text);
        sb_free(&sb);
        give_up(a, &fn->pos);
        return;
    }
    if (o->ignore_case) {
        for (char *c = sb.data; c < sb.data + sb.len; c++) {
            if (*c >= 'a' && *c <= 'z')
                *c = (char)(*c - 'a' + 'A');
        }
    }
    finish(a, fn, local ? TOK_LOCAL_IDENT : TOK_IDENT, &sb);
}

/*
 * The tokens of `.left`, `.mid` and `.right`, after their counts: those
 * numbered `start` to `start + count - 1`, from 0, up to the `)`, or in
 * `{}`, which aren't kept (they can then include commas). Steps past the
 * `)`. As in ca65, `(` and `)` don't nest: the first `)` ends them.
 */
static bool token_args(Asm *a, const Token *fn, size_t start, size_t count, TokenList *l)
{
    TokenKind term = TOK_RPAREN;
    if (asm_cur(a)->kind == TOK_LBRACE) {
        term = TOK_RBRACE;
        asm_advance(a);
    }
    for (size_t i = 0; asm_cur(a)->kind != term; i++) {
        if (asm_cur(a)->kind == TOK_INVALID || ends_line(asm_cur(a))) {
            asm_expected(a, term == TOK_RBRACE ? "'}'" : "')'");
            give_up(a, &fn->pos);
            return false;
        }
        if (i >= start && i - start < count)
            add_token(l, asm_cur(a));
        asm_advance(a);
    }
    asm_advance(a);
    return term == TOK_RPAREN || expect(a, TOK_RPAREN, "')'", &fn->pos);
}

/* A count for `.left`, `.mid` or `.right`; negative counts are 0, as in ca65. */
static bool count_arg(Asm *a, const Token *fn, const char *what, size_t *count)
{
    int32_t v;
    if (!constant(a, what, fn, &v))
        return false;
    *count = v < 0 ? 0 : (size_t)v;
    return expect(a, TOK_COMMA, "','", &fn->pos);
}

/* .left(count, tokens), .mid(start, count, tokens), .right(count, tokens) */
static void fn_part(Asm *a, const Token *fn, char which)
{
    if (!expect(a, TOK_LPAREN, "'('", &fn->pos))
        return;
    size_t start = 0, count;
    if (which == 'm') {
        if (!count_arg(a, fn, "the start", &start))
            return;
        if (start > 100)
            start = 0; /* silently, as in ca65 */
    }
    if (!count_arg(a, fn, "the count", &count))
        return;
    TokenList l = { NULL, 0, 0 };
    if (!token_args(a, fn, which == 'r' ? 0 : start, which == 'r' ? (size_t)-1 : count, &l)) {
        free(l.toks);
        return;
    }
    if (which == 'r' && l.n > count) {
        memmove(l.toks, l.toks + (l.n - count), count * sizeof *l.toks);
        l.n = count;
    }
    push_result(a, fn, &l);
}

/* .string(name) or .string(constant) */
static void fn_string(Asm *a, const Token *fn)
{
    if (!expect(a, TOK_LPAREN, "'('", &fn->pos))
        return;
    StrBuf sb = STRBUF_INIT;
    const Token *t = asm_cur(a);
    if (t->kind == TOK_LOCAL_IDENT) {
        sb_append(&sb, strpool_str(&a->pool, t->str));
        asm_advance(a);
    } else if (t->kind == TOK_IDENT || t->kind == TOK_DCOLON) {
        /* A name with its scopes as written, valid or not (`sc::`), as in ca65. */
        bool dcolon;
        do {
            t = asm_cur(a);
            dcolon = t->kind == TOK_DCOLON;
            sb_append(&sb, dcolon ? "::" : strpool_str(&a->pool, t->str));
            asm_advance(a);
        } while (asm_cur(a)->kind == (dcolon ? TOK_IDENT : TOK_DCOLON));
    } else {
        int32_t v;
        if (!constant(a, "the argument", fn, &v)) {
            sb_free(&sb);
            return;
        }
        sb_printf(&sb, "%ld", (long)v);
    }
    finish(a, fn, TOK_STRING, &sb);
}

/* ---- .sprintf ---- */

/* One conversion of a format: %[flags][width][.precision]conversion */
typedef struct Spec {
    bool minus, plus, space, hash, zero;
    size_t width;
    bool has_prec;
    size_t prec;
    char conv;
} Spec;

static void pad(StrBuf *sb, char c, size_t n)
{
    while (n-- > 0)
        sb_appendc(sb, c);
}

/* Digits in the format, saturating rather than overflowing. */
static size_t digits(const char *f, size_t len, size_t *i)
{
    size_t n = 0;
    while (*i < len && f[*i] >= '0' && f[*i] <= '9') {
        if (n < 100000)
            n = n * 10 + (size_t)(f[*i] - '0');
        (*i)++;
    }
    return n;
}

/*
 * Format `value` as C's printf would (decided: ca65 2.19 pads strings on
 * the wrong side and takes %x as signed), as a 32-bit value.
 */
static void format_int(StrBuf *out, const Spec *s, int32_t value)
{
    char lead[3];
    size_t nlead = 0;
    uint32_t u = (uint32_t)value;
    unsigned base = 10;
    if (s->conv == 'd' || s->conv == 'i') {
        if (value < 0) {
            lead[nlead++] = '-';
            u = 0u - u;
        } else if (s->plus) {
            lead[nlead++] = '+';
        } else if (s->space) {
            lead[nlead++] = ' ';
        }
    } else if (s->conv == 'o') {
        base = 8;
    } else if (s->conv == 'x' || s->conv == 'X') {
        base = 16;
    }
    const char *set = s->conv == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
    char rev[32];
    size_t nd = 0;
    for (; u; u /= base)
        rev[nd++] = set[u % base];
    size_t prec = s->has_prec ? s->prec : 1;
    if (s->hash && base == 16 && nd > 0) {
        lead[nlead++] = '0';
        lead[nlead++] = s->conv;
    } else if (s->hash && base == 8 && prec <= nd) {
        prec = nd + 1; /* a 0 first */
    }
    size_t zeros = prec > nd ? prec - nd : 0;
    size_t len = nlead + zeros + nd;
    size_t fill = s->width > len ? s->width - len : 0;
    bool zero_fill = s->zero && !s->minus && !s->has_prec;
    if (!s->minus && !zero_fill)
        pad(out, ' ', fill);
    sb_appendn(out, lead, nlead);
    if (zero_fill)
        pad(out, '0', fill);
    pad(out, '0', zeros);
    while (nd > 0)
        sb_appendc(out, rev[--nd]);
    if (s->minus)
        pad(out, ' ', fill);
}

static void format_text(StrBuf *out, const Spec *s, const char *text, size_t len)
{
    if (s->has_prec && s->prec < len)
        len = s->prec;
    size_t fill = s->width > len ? s->width - len : 0;
    if (!s->minus)
        pad(out, ' ', fill);
    sb_appendn(out, text, len);
    if (s->minus)
        pad(out, ' ', fill);
}

/* One argument of `.sprintf`, for conversion `s`, formatted into `out`. */
static bool sprintf_arg(Asm *a, const Token *fn, const Spec *s, StrBuf *out)
{
    if (!expect(a, TOK_COMMA, "',' and an argument", &fn->pos))
        return false;
    if (s->conv == 's') {
        StrBuf text = STRBUF_INIT;
        bool ok = string_arg(a, fn, &text);
        if (ok)
            format_text(out, s, text.len ? sb_cstr(&text) : "", text.len);
        sb_free(&text);
        return ok;
    }
    SrcPos at = asm_cur(a)->pos;
    int32_t v;
    if (!constant(a, "the argument", fn, &v))
        return false;
    if (s->conv == 'c') {
        if (v < 1 || v > 255) {
            diag_error(&at, "the character must be from 1 to 255, not %ld", (long)v);
            give_up(a, &fn->pos);
            return false;
        }
        char c = (char)v;
        format_text(out, s, &c, 1);
    } else {
        format_int(out, s, v);
    }
    return true;
}

/* .sprintf(format, argument, ...) */
static void fn_sprintf(Asm *a, const Token *fn)
{
    if (!expect(a, TOK_LPAREN, "'('", &fn->pos))
        return;
    SrcPos at = asm_cur(a)->pos;
    StrBuf format = STRBUF_INIT; /* a copy: the pool may move */
    if (!string_arg(a, fn, &format)) {
        sb_free(&format);
        return;
    }
    const char *f = format.len ? sb_cstr(&format) : "";
    size_t len = format.len;
    StrBuf out = STRBUF_INIT;
    bool ok = true;
    for (size_t i = 0; ok && i < len;) {
        if (f[i] != '%') {
            sb_appendc(&out, f[i++]);
            continue;
        }
        i++;
        if (i < len && f[i] == '%') {
            sb_appendc(&out, f[i++]);
            continue;
        }
        Spec s;
        memset(&s, 0, sizeof s);
        for (; i < len && f[i] && strchr("-+ #0", f[i]); i++) {
            switch (f[i]) {
            case '-': s.minus = true; break;
            case '+': s.plus = true; break;
            case ' ': s.space = true; break;
            case '#': s.hash = true; break;
            default: s.zero = true; break;
            }
        }
        s.width = digits(f, len, &i);
        if (i < len && f[i] == '.') {
            i++;
            s.has_prec = true;
            s.prec = digits(f, len, &i);
        }
        s.conv = i < len ? f[i++] : '\0';
        if (!s.conv || !strchr("diouxXsc", s.conv)) {
            if (s.conv && s.conv >= ' ' && s.conv <= '~')
                diag_error(&at, "'.sprintf' has no conversion '%c'; it has d i o u x X s c",
                           s.conv);
            else
                diag_error(&at, "the format ends inside a conversion");
            give_up(a, &fn->pos);
            ok = false;
            break;
        }
        ok = sprintf_arg(a, fn, &s, &out);
    }
    sb_free(&format);
    if (ok)
        finish(a, fn, TOK_STRING, &out);
    else
        sb_free(&out);
}

/* ---- The filter ---- */

void tokfunc_filter(void *asm_, TokenReader *r)
{
    Asm *a = asm_;
    if (r->cur.kind != TOK_DOT_IDENT || a->funcs_off || !cond_active(a))
        return;
    Token fn = r->cur;
    if (asm_is_directive(a, &fn, ".concat")) {
        asm_advance(a);
        fn_concat(a, &fn);
    } else if (asm_is_directive(a, &fn, ".ident")) {
        asm_advance(a);
        fn_ident(a, &fn);
    } else if (asm_is_directive(a, &fn, ".left")) {
        asm_advance(a);
        fn_part(a, &fn, 'l');
    } else if (asm_is_directive(a, &fn, ".mid")) {
        asm_advance(a);
        fn_part(a, &fn, 'm');
    } else if (asm_is_directive(a, &fn, ".right")) {
        asm_advance(a);
        fn_part(a, &fn, 'r');
    } else if (asm_is_directive(a, &fn, ".sprintf")) {
        asm_advance(a);
        fn_sprintf(a, &fn);
    } else if (asm_is_directive(a, &fn, ".string")) {
        asm_advance(a);
        fn_string(a, &fn);
    }
}
