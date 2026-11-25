#include "ca69/scanner.h"

#include <stdlib.h>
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

/* A character in a name, after its first, with options `o`. */
static bool is_name_char(const ScanOptions *o, int c)
{
    return is_ident_char(c) || (c == '@' && o->at_in_identifiers) ||
           (c == '$' && o->dollar_in_identifiers);
}

bool scanner_is_name(const ScanOptions *opts, const char *text, size_t len)
{
    if (len == 0 || !is_ident_start((unsigned char)text[0]))
        return false;
    for (size_t i = 1; i < len; i++) {
        if (!is_name_char(opts, (unsigned char)text[i]))
            return false;
    }
    return true;
}

void scan_options_init(ScanOptions *o)
{
    memset(o, 0, sizeof *o);
    o->local_char = '@';
}

static const ScanOptions default_options = { .local_char = '@' };

/*
 * The keywords: ca65 2.19's (its scanner's DotKeywords), then ca69's own,
 * all sorted. Each has an entry in the manual's directive reference
 * (docs/manual/src/ca69-directives.md), which the test manual_ca69_keywords
 * checks.
 */
static const char *const keywords[] = {
    ".a16", ".a8", ".addr", ".addrsize", ".align", ".and", ".asciiz", ".asize", ".assert",
    ".autoimport", ".bank", ".bankbyte", ".bankbytes", ".bitand", ".bitnot", ".bitor",
    ".bitxor", ".blank", ".bss", ".byt", ".byte", ".case", ".charmap", ".code", ".concat",
    ".condes", ".const", ".constructor", ".cpu", ".data", ".dbg", ".dbyt", ".debuginfo",
    ".def", ".define", ".defined", ".definedmacro", ".delmac", ".delmacro", ".destructor",
    ".dword", ".else", ".elseif", ".end", ".endenum", ".endif", ".endmac", ".endmacro",
    ".endproc", ".endrep", ".endrepeat", ".endscope", ".endstruct", ".endunion", ".enum",
    ".error", ".exitmac", ".exitmacro", ".export", ".exportdp", ".exportzp", ".faraddr",
    ".fatal", ".feature", ".fileopt", ".fopt", ".forceimport", ".forceword", ".global",
    ".globaldp", ".globalzp", ".hibyte", ".hibytes", ".hiword", ".i16", ".i8", ".ident",
    ".if", ".ifblank", ".ifconst", ".ifdef", ".ifnblank", ".ifnconst", ".ifndef", ".ifnref",
    ".ifp02", ".ifp4510", ".ifp816", ".ifpc02", ".ifpdtv", ".ifpsc02", ".ifref", ".import",
    ".importdp", ".importzp", ".incbin", ".include", ".interruptor", ".isize", ".ismnem",
    ".ismnemonic", ".left", ".linecont", ".list", ".listbytes", ".literal", ".lobyte",
    ".lobytes", ".local", ".localchar", ".loword", ".mac", ".macpack", ".macro", ".match",
    ".max", ".mid", ".min", ".mod", ".not", ".null", ".or", ".org", ".out", ".p02", ".p4510",
    ".p816", ".pagelen", ".pagelength", ".paramcount", ".pc02", ".pdtv", ".popcharmap",
    ".popcpu", ".popseg", ".proc", ".psc02", ".pushcharmap", ".pushcpu", ".pushseg", ".ref",
    ".referenced", ".referto", ".refto", ".reloc", ".repeat", ".res", ".right", ".rodata",
    ".scope", ".segment", ".set", ".setcpu", ".setdp", ".shl", ".shr", ".sizeof", ".smart",
    ".sprintf", ".strat", ".string", ".strlen", ".struct", ".tag", ".tcount", ".time",
    ".undef", ".undefine", ".union", ".version", ".warning", ".word", ".xmatch", ".xor",
    ".zeropage",
};

static int compare_keyword(const void *key, const void *entry)
{
    return strcmp((const char *)key, *(const char *const *)entry);
}

bool scanner_is_keyword(const char *text, size_t len)
{
    char lower[16];
    if (len >= sizeof lower)
        return false;
    for (size_t i = 0; i < len; i++) {
        char c = text[i];
        lower[i] = (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
    }
    lower[len] = '\0';
    return bsearch(lower, keywords, sizeof keywords / sizeof keywords[0], sizeof keywords[0],
                   compare_keyword) != NULL;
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

SrcPos scanner_line_pos(const Scanner *s, uint32_t line)
{
    if (s->map && s->nmap && line >= 1) {
        /* Lines past the map (the end of the file) go on from its last. */
        size_t i = line <= s->nmap ? line - 1 : s->nmap - 1;
        SrcPos p = s->map[i];
        if (line > s->nmap && p.line)
            p.line += (uint32_t)(line - s->nmap);
        p.col = 0;
        return p;
    }
    SrcPos p = { s->file, line, 0 };
    return p;
}

static SrcPos pos_at(const Scanner *s, size_t offset)
{
    SrcPos p = scanner_line_pos(s, s->line);
    p.col = (uint32_t)(offset - s->line_start + 1);
    return p;
}

void scanner_set_line_map(Scanner *s, const SrcPos *map, size_t nmap)
{
    s->map = map;
    s->nmap = nmap;
}

void scanner_init(Scanner *s, StrPool *pool, uint32_t file, const char *buf, size_t len)
{
    s->buf = buf;
    s->len = len;
    s->pos = 0;
    s->line_start = 0;
    s->file = file;
    s->line = 1;
    s->tok_line = 1;
    s->pool = pool;
    s->opts = &default_options;
    s->map = NULL;
    s->nmap = 0;
}

void scanner_set_options(Scanner *s, const ScanOptions *opts)
{
    s->opts = opts ? opts : &default_options;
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
 * Convert digits in the given base to tok->value. Returns false if a
 * digit is invalid, or (after reporting) true if the value exceeds 32
 * bits. With underline_in_numbers, '_' may come between digits.
 */
static bool convert_number(const Scanner *s, Token *tok, const char *digits, size_t n,
                           unsigned base)
{
    bool underlines = s->opts->underline_in_numbers;
    if (underlines && n > 0 && (digits[0] == '_' || digits[n - 1] == '_'))
        return false;
    uint64_t v = 0;
    for (size_t i = 0; i < n; i++) {
        if (underlines && digits[i] == '_')
            continue;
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
        ok = convert_number(s, tok, word, n - 1, 16);
    else
        ok = convert_number(s, tok, word, n, 10);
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
    if (n == 0 || !convert_number(s, tok, s->buf + digits, n, base)) {
        diag_error(&tok->pos, "invalid %s number '%.*s'", what, (int)(s->pos - start),
                   s->buf + start);
        tok->kind = TOK_INVALID;
    }
}

/*
 * The character an escape sequence (after its '\') stands for, or -1
 * after reporting that it isn't one.
 */
static int scan_escape(Scanner *s, const Token *tok)
{
    int c = peek(s, 0);
    if (c == -1 || c == '\n' || c == '\r')
        return -1; /* the string is unterminated, which is reported */
    switch (c) {
    case '\\':
    case '\'':
    case '"':
        s->pos++;
        return c;
    case 't': s->pos++; return '\t';
    case 'r': s->pos++; return '\r';
    case 'n': s->pos++; return '\n';
    case 'x': {
        int hi = digit_value(peek(s, 1)), lo = hi < 0 ? -1 : digit_value(peek(s, 2));
        if (lo >= 0) {
            s->pos += 3;
            return hi * 16 + lo;
        }
        break;
    }
    default:
        break;
    }
    diag_error(&tok->pos, "a string can't have the escape sequence '\\%c' (it can have "
               "\\\\ \\' \\\" \\t \\r \\n \\xNN)", c >= 0x21 && c <= 0x7E ? c : '?');
    return -1;
}

/*
 * A string in `quote`s, which may be empty. With string_escapes, a '\'
 * starts an escape sequence.
 */
static void scan_string(Scanner *s, Token *tok, int quote)
{
    StrBuf text = STRBUF_INIT;
    bool ok = true;
    s->pos++; /* opening quote */
    for (;;) {
        int c = peek(s, 0);
        if (c == -1 || c == '\n' || c == '\r') {
            diag_error(&tok->pos, "unterminated string");
            ok = false;
            break;
        }
        s->pos++;
        if (c == quote)
            break;
        if (c == '\\' && s->opts->string_escapes) {
            c = scan_escape(s, tok);
            if (c < 0) {
                ok = false;
                continue;
            }
        }
        sb_appendc(&text, (char)c);
    }
    if (ok) {
        tok->kind = TOK_STRING;
        tok->str = strpool_intern_n(s->pool, sb_cstr(&text), text.len);
    } else {
        tok->kind = TOK_INVALID;
    }
    sb_free(&text);
}

/*
 * A character constant, 'a'. With loose_string_term, a string in '' (one
 * character is a character constant); with missing_char_term, the closing
 * quote may be left out.
 */
static void scan_char(Scanner *s, Token *tok)
{
    if (s->opts->loose_string_term) {
        scan_string(s, tok, '\'');
        if (tok->kind == TOK_STRING && strpool_len(s->pool, tok->str) == 1) {
            tok->kind = TOK_CHAR;
            tok->value = (unsigned char)strpool_str(s->pool, tok->str)[0];
            tok->str = 0;
        }
        return;
    }
    int c = peek(s, 1);
    if (s->opts->missing_char_term && c >= 0x20 && c != 0x7F && c != '\'' &&
        peek(s, 2) != '\'') {
        s->pos += 2;
        tok->kind = TOK_CHAR;
        tok->value = (unsigned)c;
        return;
    }
    s->pos++; /* opening quote */
    size_t start = s->pos;
    while ((c = peek(s, 0)) != -1 && c != '\'' && c != '\n' && c != '\r')
        s->pos++;
    if (c != '\'') {
        diag_error(&tok->pos, "unterminated character constant");
        tok->kind = TOK_INVALID;
        return;
    }
    size_t n = s->pos - start;
    s->pos++; /* closing quote */
    if (n != 1) {
        diag_error(&tok->pos, "character constant must contain exactly one character");
        tok->kind = TOK_INVALID;
        return;
    }
    tok->kind = TOK_CHAR;
    tok->value = (unsigned char)s->buf[start];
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

/* Step past a line's end at pos (\n, \r\n or \r), into the next line. */
static void next_line(Scanner *s)
{
    if (peek(s, 0) == '\r' && peek(s, 1) == '\n')
        s->pos++;
    s->pos++;
    s->line++;
    s->line_start = s->pos;
}

/* Skip a C comment starting at pos, across lines. */
static void skip_c_comment(Scanner *s)
{
    SrcPos start = pos_at(s, s->pos);
    s->pos += 2;
    for (;;) {
        int c = peek(s, 0);
        if (c == -1) {
            diag_error(&start, "unterminated comment");
            return;
        }
        if (c == '*' && peek(s, 1) == '/') {
            s->pos += 2;
            return;
        }
        if (c == '\n' || c == '\r')
            next_line(s);
        else
            s->pos++;
    }
}

/*
 * Skip a backslash at pos that continues the line (line_continuations),
 * or report that it isn't at the line's end.
 */
static void skip_continuation(Scanner *s)
{
    int c = peek(s, 1);
    if (c != '\n' && c != '\r') {
        SrcPos pos = pos_at(s, s->pos);
        diag_error(&pos, "a '\\' that continues a line must end it");
        s->pos++;
        return;
    }
    s->pos++;
    next_line(s);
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
        } else if (c == '/' && peek(s, 1) == '*' && s->opts->c_comments) {
            skip_c_comment(s);
            space = true;
        } else if (c == '\\' && s->opts->line_continuations) {
            skip_continuation(s);
            space = true;
        } else {
            break;
        }
    }

    size_t start = s->pos;
    memset(tok, 0, sizeof *tok);
    tok->pos = pos_at(s, start);
    s->tok_line = s->line;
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
        tok->kind = TOK_EOL;
        next_line(s);
        return;
    }

    const ScanOptions *o = s->opts;
    if (is_ident_start(c) || (c == '.' && is_ident_start(peek(s, 1))) ||
        (c == o->local_char && is_name_char(o, peek(s, 1)))) {
        s->pos++;
        while (is_name_char(o, peek(s, 0)))
            s->pos++;
        const char *text = s->buf + start;
        size_t len = s->pos - start;
        if (c == o->local_char)
            tok->kind = TOK_LOCAL_IDENT;
        else if (c == '.')
            tok->kind = dot_word_kind(text, len);
        else
            tok->kind = TOK_IDENT;
        if (tok->kind == TOK_DOT_IDENT && o->leading_dot_in_identifiers &&
            !scanner_is_keyword(text, len))
            tok->kind = TOK_IDENT;
        if (o->ignore_case && tok->kind != TOK_DOT_IDENT) {
            /* As ca65 does, names are upper-cased. */
            StrBuf up = STRBUF_INIT;
            for (size_t i = 0; i < len; i++) {
                char ch = text[i];
                sb_appendc(&up, (ch >= 'a' && ch <= 'z') ? (char)(ch - 'a' + 'A') : ch);
            }
            tok->str = strpool_intern_n(s->pool, sb_cstr(&up), up.len);
            sb_free(&up);
        } else {
            tok->str = strpool_intern_n(s->pool, text, len);
        }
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
        scan_string(s, tok, '"');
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
