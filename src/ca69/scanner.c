#include "ca69/scanner.h"

#include <string.h>

#include "common/diag.h"

/* Character classes; deliberately locale-independent. */

static bool is_ident_start(int c)
{
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

static bool is_ident_char(int c)
{
    return is_ident_start(c) || (c >= '0' && c <= '9');
}

bool scanner_is_name(const char *text, size_t len)
{
    if (len == 0 || !is_ident_start((unsigned char)text[0]))
        return false;
    for (size_t i = 1; i < len; i++) {
        if (!is_ident_char((unsigned char)text[i]))
            return false;
    }
    return true;
}

static bool is_digit(int c)
{
    return c >= '0' && c <= '9';
}

static int digit_value(int c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

static bool is_blank(int c)
{
    return c == ' ' || c == '\t' || c == '\f' || c == '\v';
}

static int lower(int c)
{
    return (c >= 'A' && c <= 'Z') ? c - 'A' + 'a' : c;
}

/* Byte at pos + off, or -1 past the end. */
static int peek(const Scanner *s, size_t off)
{
    size_t i = s->pos + off;
    return i < s->len ? (unsigned char)s->buf[i] : -1;
}

static SrcPos pos_at(const Scanner *s, size_t offset)
{
    SrcPos p = { s->file, s->line, (uint32_t)(offset - s->line_start + 1) };
    return p;
}

void scanner_init(Scanner *s, StrPool *pool, uint32_t file, const char *buf, size_t len)
{
    s->buf = buf;
    s->len = len;
    s->pos = 0;
    s->line_start = 0;
    s->file = file;
    s->line = 1;
    s->pool = pool;
}

/* Operator keywords spelled as dot-words, matched case-insensitively. */
static const struct {
    const char *name;
    TokenKind kind;
} operator_words[] = {
    { ".and", TOK_AND },       { ".or", TOK_OR },         { ".xor", TOK_XOR },
    { ".not", TOK_BANG },      { ".mod", TOK_MOD },       { ".bitand", TOK_AMP },
    { ".bitor", TOK_BAR },     { ".bitxor", TOK_CARET },  { ".bitnot", TOK_TILDE },
    { ".shl", TOK_SHL },       { ".shr", TOK_SHR },
};

static TokenKind dot_word_kind(const char *text, size_t len)
{
    for (size_t i = 0; i < sizeof operator_words / sizeof operator_words[0]; i++) {
        const char *name = operator_words[i].name;
        if (strlen(name) != len)
            continue;
        size_t j = 0;
        while (j < len && lower((unsigned char)text[j]) == name[j])
            j++;
        if (j == len)
            return operator_words[i].kind;
    }
    return TOK_DOT_IDENT;
}

/*
 * Convert digits in the given base to tok->value. Returns false (after
 * reporting) if a digit is invalid or the value exceeds 32 bits.
 */
static bool convert_number(Token *tok, const char *digits, size_t n, unsigned base)
{
    uint64_t v = 0;
    for (size_t i = 0; i < n; i++) {
        int d = digit_value((unsigned char)digits[i]);
        if (d < 0 || (unsigned)d >= base)
            return false;
        v = v * base + (unsigned)d;
        if (v > 0xFFFFFFFFu) {
            diag_error(&tok->pos, "number is too large (more than 32 bits)");
            tok->kind = TOK_INVALID;
            return true; /* reported */
        }
    }
    tok->value = (uint32_t)v;
    tok->kind = TOK_INT;
    return true;
}

static void scan_word(Scanner *s)
{
    while (is_ident_char(peek(s, 0)))
        s->pos++;
}

/* A number starting with a decimal digit: decimal, or hex with an 'h' suffix. */
static void scan_decimal_or_suffixed(Scanner *s, Token *tok, size_t start)
{
    scan_word(s);
    const char *word = s->buf + start;
    size_t n = s->pos - start;
    bool ok;
    if (n >= 2 && lower((unsigned char)word[n - 1]) == 'h')
        ok = convert_number(tok, word, n - 1, 16);
    else
        ok = convert_number(tok, word, n, 10);
    if (!ok) {
        diag_error(&tok->pos, "invalid number '%.*s'", (int)n, word);
        tok->kind = TOK_INVALID;
    }
}

/* A number with a '$' or '%' prefix. */
static void scan_prefixed(Scanner *s, Token *tok, size_t start, unsigned base, const char *what)
{
    s->pos++; /* prefix */
    size_t digits = s->pos;
    scan_word(s);
    size_t n = s->pos - digits;
    if (n == 0 || !convert_number(tok, s->buf + digits, n, base)) {
        diag_error(&tok->pos, "invalid %s number '%.*s'", what, (int)(s->pos - start),
                   s->buf + start);
        tok->kind = TOK_INVALID;
    }
}

/*
 * Scan a quoted item up to the closing quote on the same line. Returns false
 * (after reporting) if it is unterminated; otherwise sets *body / *n to the
 * text between the quotes.
 */
static bool scan_quoted(Scanner *s, Token *tok, int quote, const char *what,
                        const char **body, size_t *n)
{
    s->pos++; /* opening quote */
    size_t start = s->pos;
    int c;
    while ((c = peek(s, 0)) != -1 && c != quote && c != '\n' && c != '\r')
        s->pos++;
    if (c != quote) {
        diag_error(&tok->pos, "unterminated %s", what);
        tok->kind = TOK_INVALID;
        return false;
    }
    *body = s->buf + start;
    *n = s->pos - start;
    s->pos++; /* closing quote */
    return true;
}

static void scan_char(Scanner *s, Token *tok)
{
    const char *body;
    size_t n;
    if (!scan_quoted(s, tok, '\'', "character constant", &body, &n))
        return;
    if (n != 1) {
        diag_error(&tok->pos, "character constant must contain exactly one character");
        tok->kind = TOK_INVALID;
        return;
    }
    tok->kind = TOK_CHAR;
    tok->value = (unsigned char)body[0];
}

static void scan_string(Scanner *s, Token *tok)
{
    const char *body;
    size_t n;
    if (!scan_quoted(s, tok, '"', "string", &body, &n))
        return;
    tok->kind = TOK_STRING;
    tok->str = strpool_intern_n(s->pool, body, n);
}

/* One- and two-character operators and punctuation. */
static TokenKind scan_punct(Scanner *s, int c)
{
    int next = peek(s, 1);
    TokenKind kind;
    size_t len = 1;

    switch (c) {
    case '+': kind = TOK_PLUS; break;
    case '-': kind = TOK_MINUS; break;
    case '*': kind = TOK_STAR; break;
    case '/': kind = TOK_SLASH; break;
    case '^': kind = TOK_CARET; break;
    case '~': kind = TOK_TILDE; break;
    case '!': kind = TOK_BANG; break;
    case '=': kind = TOK_EQ; break;
    case '(': kind = TOK_LPAREN; break;
    case ')': kind = TOK_RPAREN; break;
    case '[': kind = TOK_LBRACK; break;
    case ']': kind = TOK_RBRACK; break;
    case '{': kind = TOK_LBRACE; break;
    case '}': kind = TOK_RBRACE; break;
    case ',': kind = TOK_COMMA; break;
    case '#': kind = TOK_HASH; break;
    case '&':
        kind = next == '&' ? (len = 2, TOK_AND) : TOK_AMP;
        break;
    case '|':
        kind = next == '|' ? (len = 2, TOK_OR) : TOK_BAR;
        break;
    case '<':
        if (next == '<')
            kind = TOK_SHL, len = 2;
        else if (next == '=')
            kind = TOK_LE, len = 2;
        else if (next == '>')
            kind = TOK_NE, len = 2;
        else
            kind = TOK_LT;
        break;
    case '>':
        if (next == '>')
            kind = TOK_SHR, len = 2;
        else if (next == '=')
            kind = TOK_GE, len = 2;
        else
            kind = TOK_GT;
        break;
    case ':':
        if (next == ':')
            kind = TOK_DCOLON, len = 2;
        else if (next == '=')
            kind = TOK_ASSIGN, len = 2;
        else
            kind = TOK_COLON;
        break;
    default:
        return TOK_INVALID;
    }
    s->pos += len;
    return kind;
}

void scanner_next(Scanner *s, Token *tok)
{
    bool space = false;
    for (;;) {
        int c = peek(s, 0);
        if (is_blank(c)) {
            s->pos++;
            space = true;
        } else if (c == ';') {
            while ((c = peek(s, 0)) != -1 && c != '\n' && c != '\r')
                s->pos++;
        } else {
            break;
        }
    }

    size_t start = s->pos;
    memset(tok, 0, sizeof *tok);
    tok->pos = pos_at(s, start);
    tok->space_before = space || start == s->line_start;

    int c = peek(s, 0);
    if (c == -1) {
        if (s->pos > s->line_start) {
            /* The last line has no newline: end it anyway. */
            tok->kind = TOK_EOL;
            s->line_start = s->pos;
        } else {
            tok->kind = TOK_EOF;
        }
        return;
    }

    if (c == '\n' || c == '\r') {
        s->pos++;
        if (c == '\r' && peek(s, 0) == '\n')
            s->pos++;
        tok->kind = TOK_EOL;
        s->line++;
        s->line_start = s->pos;
        return;
    }

    if (is_ident_start(c) || ((c == '.' || c == '@') && is_ident_start(peek(s, 1)))) {
        s->pos++;
        scan_word(s);
        const char *text = s->buf + start;
        size_t len = s->pos - start;
        tok->str = strpool_intern_n(s->pool, text, len);
        if (c == '@')
            tok->kind = TOK_LOCAL_IDENT;
        else if (c == '.')
            tok->kind = dot_word_kind(text, len);
        else
            tok->kind = TOK_IDENT;
        return;
    }

    if (is_digit(c)) {
        scan_decimal_or_suffixed(s, tok, start);
        return;
    }
    if (c == '$') {
        scan_prefixed(s, tok, start, 16, "hexadecimal");
        return;
    }
    if (c == '%') {
        scan_prefixed(s, tok, start, 2, "binary");
        return;
    }
    if (c == '\'') {
        scan_char(s, tok);
        return;
    }
    if (c == '"') {
        scan_string(s, tok);
        return;
    }

    tok->kind = scan_punct(s, c);
    if (tok->kind == TOK_INVALID) {
        if (c >= 0x21 && c <= 0x7E)
            diag_error(&tok->pos, "invalid character '%c'", c);
        else
            diag_error(&tok->pos, "invalid character (byte $%02X)", (unsigned)c);
        s->pos++;
    }
}

void scanner_token_source(void *scanner, Token *tok)
{
    scanner_next(scanner, tok);
}

static const char *const kind_names[TOK_COUNT] = {
    [TOK_EOF] = "end of file",
    [TOK_EOL] = "end of line",
    [TOK_INVALID] = "invalid token",
    [TOK_IDENT] = "identifier",
    [TOK_LOCAL_IDENT] = "local identifier",
    [TOK_DOT_IDENT] = "directive",
    [TOK_INT] = "integer",
    [TOK_CHAR] = "character constant",
    [TOK_STRING] = "string",
    [TOK_PLUS] = "'+'",
    [TOK_MINUS] = "'-'",
    [TOK_STAR] = "'*'",
    [TOK_SLASH] = "'/'",
    [TOK_MOD] = "'.mod'",
    [TOK_AMP] = "'&'",
    [TOK_BAR] = "'|'",
    [TOK_CARET] = "'^'",
    [TOK_TILDE] = "'~'",
    [TOK_SHL] = "'<<'",
    [TOK_SHR] = "'>>'",
    [TOK_BANG] = "'!'",
    [TOK_AND] = "'&&'",
    [TOK_OR] = "'||'",
    [TOK_XOR] = "'.xor'",
    [TOK_EQ] = "'='",
    [TOK_NE] = "'<>'",
    [TOK_LT] = "'<'",
    [TOK_GT] = "'>'",
    [TOK_LE] = "'<='",
    [TOK_GE] = "'>='",
    [TOK_ASSIGN] = "':='",
    [TOK_LPAREN] = "'('",
    [TOK_RPAREN] = "')'",
    [TOK_LBRACK] = "'['",
    [TOK_RBRACK] = "']'",
    [TOK_LBRACE] = "'{'",
    [TOK_RBRACE] = "'}'",
    [TOK_COMMA] = "','",
    [TOK_COLON] = "':'",
    [TOK_DCOLON] = "'::'",
    [TOK_HASH] = "'#'",
};

const char *token_kind_name(TokenKind kind)
{
    if ((unsigned)kind < TOK_COUNT && kind_names[kind])
        return kind_names[kind];
    return "unknown token";
}

void token_describe(StrBuf *out, const StrPool *pool, const Token *tok)
{
    sb_append(out, token_kind_name(tok->kind));
    switch (tok->kind) {
    case TOK_IDENT:
    case TOK_LOCAL_IDENT:
    case TOK_DOT_IDENT:
        sb_printf(out, " '%s'", strpool_str(pool, tok->str));
        break;
    case TOK_INT:
    case TOK_CHAR:
        sb_printf(out, " %lu", (unsigned long)tok->value);
        break;
    case TOK_STRING:
        sb_printf(out, " \"%s\"", strpool_str(pool, tok->str));
        break;
    default:
        break;
    }
}
