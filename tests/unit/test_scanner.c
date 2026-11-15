#include <stdlib.h>
#include <string.h>

#include "ca69/scanner.h"
#include "common/diag.h"
#include "common/mem.h"
#include "common/strpool.h"
#include "test.h"

#define MAX_TOKENS 128

/* The result of scanning a string: its tokens and any errors reported. */
typedef struct Scan {
    StrPool pool;
    Token toks[MAX_TOKENS];
    size_t n;
    unsigned errors;
    char *last_error;
} Scan;

static Scan *current;

static void capture_sink(const Diag *d, void *ctx)
{
    (void)ctx;
    if (d->severity < DIAG_ERROR)
        return;
    current->errors++;
    free(current->last_error);
    current->last_error = xstrdup(d->message);
}

/* Scan all of `text`, up to and including TOK_EOF. */
static void scan(Scan *sc, const char *text)
{
    memset(sc, 0, sizeof *sc);
    strpool_init(&sc->pool);
    current = sc;
    diag_set_sink(capture_sink, NULL);

    Scanner s;
    scanner_init(&s, &sc->pool, srcfile_add("<test>"), text, strlen(text));
    do {
        if (sc->n == MAX_TOKENS) {
            test_fail_(__FILE__, __LINE__, "too many tokens");
            break;
        }
        scanner_next(&s, &sc->toks[sc->n]);
    } while (sc->toks[sc->n++].kind != TOK_EOF);

    diag_set_sink(NULL, NULL);
}

static void scan_free(Scan *sc)
{
    strpool_free(&sc->pool);
    free(sc->last_error);
}

static const char *str_of(Scan *sc, size_t i)
{
    return strpool_str(&sc->pool, sc->toks[i].str);
}

/* Check that the token kinds are exactly `kinds` (terminated by TOK_EOF). */
static void check_kinds(Scan *sc, const TokenKind *kinds, int line)
{
    size_t i = 0;
    for (; kinds[i] != TOK_EOF; i++) {
        if (i >= sc->n || sc->toks[i].kind != kinds[i]) {
            test_fail_(__FILE__, line, "token %zu: got %s, expected %s", i,
                       i < sc->n ? token_kind_name(sc->toks[i].kind) : "nothing",
                       token_kind_name(kinds[i]));
            return;
        }
    }
    if (i >= sc->n || sc->toks[i].kind != TOK_EOF)
        test_fail_(__FILE__, line, "expected end of file after %zu tokens", i);
}

#define CHECK_KINDS(sc, ...)                                        \
    do {                                                            \
        static const TokenKind kinds__[] = { __VA_ARGS__, TOK_EOF }; \
        check_kinds((sc), kinds__, __LINE__);                       \
    } while (0)

static void test_empty_input(void)
{
    Scan sc;
    scan(&sc, "");
    CHECK_INT_EQ(sc.n, 1);
    CHECK_INT_EQ(sc.toks[0].kind, TOK_EOF);
    scan_free(&sc);
}

static void test_simple_instruction(void)
{
    Scan sc;
    scan(&sc, "\tlda #$12\n");
    CHECK_KINDS(&sc, TOK_IDENT, TOK_HASH, TOK_INT, TOK_EOL);
    CHECK_STR_EQ(str_of(&sc, 0), "lda");
    CHECK_INT_EQ(sc.toks[2].value, 0x12);

    CHECK_INT_EQ(sc.toks[0].pos.line, 1);
    CHECK_INT_EQ(sc.toks[0].pos.col, 2);
    CHECK_INT_EQ(sc.toks[1].pos.col, 6);
    CHECK_INT_EQ(sc.toks[2].pos.col, 7);
    CHECK_INT_EQ(sc.toks[3].pos.col, 10);
    CHECK_INT_EQ(sc.toks[4].pos.line, 2);
    scan_free(&sc);
}

static void test_line_endings(void)
{
    Scan sc;
    scan(&sc, "a\nb\r\nc\rd");
    CHECK_KINDS(&sc, TOK_IDENT, TOK_EOL, TOK_IDENT, TOK_EOL, TOK_IDENT, TOK_EOL, TOK_IDENT,
                TOK_EOL);
    CHECK_INT_EQ(sc.toks[2].pos.line, 2);
    CHECK_INT_EQ(sc.toks[4].pos.line, 3);
    CHECK_INT_EQ(sc.toks[6].pos.line, 4);
    CHECK_INT_EQ(sc.toks[6].pos.col, 1);
    scan_free(&sc);
}

static void test_last_line_without_newline(void)
{
    Scan sc;
    scan(&sc, "rts ; done");
    CHECK_KINDS(&sc, TOK_IDENT, TOK_EOL);
    scan_free(&sc);

    scan(&sc, "nop\n   ");
    CHECK_KINDS(&sc, TOK_IDENT, TOK_EOL, TOK_EOL);
    scan_free(&sc);
}

static void test_comments(void)
{
    Scan sc;
    scan(&sc, "; whole line\n  lda ,x ; trailing \"not a string\n");
    CHECK_KINDS(&sc, TOK_EOL, TOK_IDENT, TOK_COMMA, TOK_IDENT, TOK_EOL);
    CHECK_INT_EQ(sc.errors, 0);
    scan_free(&sc);
}

static void test_numbers(void)
{
    Scan sc;
    scan(&sc, "0 123 $ff $FFFF %1010 0FFh 10H 4294967295 $FFFFFFFF");
    CHECK_KINDS(&sc, TOK_INT, TOK_INT, TOK_INT, TOK_INT, TOK_INT, TOK_INT, TOK_INT, TOK_INT,
                TOK_INT, TOK_EOL);
    static const uint32_t expect[] = { 0,    123,  0xFF,        0xFFFF,     10,
                                       0xFF, 0x10, 4294967295u, 0xFFFFFFFFu };
    for (size_t i = 0; i < sizeof expect / sizeof expect[0]; i++)
        CHECK_INT_EQ(sc.toks[i].value, expect[i]);
    CHECK_INT_EQ(sc.errors, 0);
    scan_free(&sc);
}

static void test_hex_suffix_needs_leading_digit(void)
{
    Scan sc;
    scan(&sc, "FFh");
    CHECK_KINDS(&sc, TOK_IDENT, TOK_EOL);
    scan_free(&sc);
}

static void test_bad_numbers(void)
{
    static const char *const bad[] = {
        "4294967296", "$100000000", "$", "$xyz", "%", "%102", "12ab", "0FFq",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        Scan sc;
        scan(&sc, bad[i]);
        CHECK_INT_EQ(sc.errors, 1);
        CHECK_INT_EQ(sc.toks[0].kind, TOK_INVALID);
        CHECK_INT_EQ(sc.toks[1].kind, TOK_EOL);
        scan_free(&sc);
    }
}

static void test_chars_and_strings(void)
{
    Scan sc;
    scan(&sc, "'A' ';' \"hello, world\" \"\" \"semi;colon\"");
    CHECK_KINDS(&sc, TOK_CHAR, TOK_CHAR, TOK_STRING, TOK_STRING, TOK_STRING, TOK_EOL);
    CHECK_INT_EQ(sc.toks[0].value, 'A');
    CHECK_INT_EQ(sc.toks[1].value, ';');
    CHECK_STR_EQ(str_of(&sc, 2), "hello, world");
    CHECK_STR_EQ(str_of(&sc, 3), "");
    CHECK_STR_EQ(str_of(&sc, 4), "semi;colon");
    CHECK_INT_EQ(sc.errors, 0);
    scan_free(&sc);
}

static void test_bad_chars_and_strings(void)
{
    Scan sc;
    scan(&sc, "''");
    CHECK_INT_EQ(sc.errors, 1);
    CHECK_INT_EQ(sc.toks[0].kind, TOK_INVALID);
    scan_free(&sc);

    scan(&sc, "'AB'");
    CHECK_INT_EQ(sc.errors, 1);
    CHECK_STR_EQ(sc.last_error, "character constant must contain exactly one character");
    scan_free(&sc);

    scan(&sc, "\"abc\nlda");
    CHECK_KINDS(&sc, TOK_INVALID, TOK_EOL, TOK_IDENT, TOK_EOL);
    CHECK_STR_EQ(sc.last_error, "unterminated string");
    scan_free(&sc);

    scan(&sc, "'A");
    CHECK_STR_EQ(sc.last_error, "unterminated character constant");
    scan_free(&sc);
}

static void test_identifiers(void)
{
    Scan sc;
    scan(&sc, "foo _bar B16 @loop .byte .LoByte dp");
    CHECK_KINDS(&sc, TOK_IDENT, TOK_IDENT, TOK_IDENT, TOK_LOCAL_IDENT, TOK_DOT_IDENT,
                TOK_DOT_IDENT, TOK_IDENT, TOK_EOL);
    CHECK_STR_EQ(str_of(&sc, 1), "_bar");
    CHECK_STR_EQ(str_of(&sc, 2), "B16");
    CHECK_STR_EQ(str_of(&sc, 3), "@loop");
    CHECK_STR_EQ(str_of(&sc, 5), ".LoByte");
    scan_free(&sc);
}

static void test_identifiers_are_interned(void)
{
    Scan sc;
    scan(&sc, "count count Count");
    CHECK_INT_EQ(sc.toks[0].str, sc.toks[1].str);
    CHECK(sc.toks[0].str != sc.toks[2].str); /* symbols are case-sensitive */
    scan_free(&sc);
}

static void test_operator_words(void)
{
    Scan sc;
    scan(&sc, ".and .OR .xor .not .mod .bitand .bitor .bitxor .bitnot .shl .Shr");
    CHECK_KINDS(&sc, TOK_AND, TOK_OR, TOK_XOR, TOK_BANG, TOK_MOD, TOK_AMP, TOK_BAR,
                TOK_CARET, TOK_TILDE, TOK_SHL, TOK_SHR, TOK_EOL);
    CHECK_STR_EQ(str_of(&sc, 1), ".OR");
    scan_free(&sc);
}

static void test_operators_and_punctuation(void)
{
    Scan sc;
    scan(&sc, "+ - * / & && | || ^ ~ ! = <> < <= << > >= >> ( ) [ ] { } , : :: := #");
    CHECK_KINDS(&sc, TOK_PLUS, TOK_MINUS, TOK_STAR, TOK_SLASH, TOK_AMP, TOK_AND, TOK_BAR,
                TOK_OR, TOK_CARET, TOK_TILDE, TOK_BANG, TOK_EQ, TOK_NE, TOK_LT, TOK_LE,
                TOK_SHL, TOK_GT, TOK_GE, TOK_SHR, TOK_LPAREN, TOK_RPAREN, TOK_LBRACK,
                TOK_RBRACK, TOK_LBRACE, TOK_RBRACE, TOK_COMMA, TOK_COLON, TOK_DCOLON,
                TOK_ASSIGN, TOK_HASH, TOK_EOL);
    CHECK_INT_EQ(sc.errors, 0);
    scan_free(&sc);
}

static void test_6809_operands(void)
{
    Scan sc;
    scan(&sc, "lda [,--x]\nldd <<1,y\nleax table,pcr\nsta ,u++\n");
    CHECK_KINDS(&sc,
                TOK_IDENT, TOK_LBRACK, TOK_COMMA, TOK_MINUS, TOK_MINUS, TOK_IDENT, TOK_RBRACK,
                TOK_EOL,
                TOK_IDENT, TOK_SHL, TOK_INT, TOK_COMMA, TOK_IDENT, TOK_EOL,
                TOK_IDENT, TOK_IDENT, TOK_COMMA, TOK_IDENT, TOK_EOL,
                TOK_IDENT, TOK_COMMA, TOK_IDENT, TOK_PLUS, TOK_PLUS, TOK_EOL);
    scan_free(&sc);
}

static void test_space_before(void)
{
    Scan sc;
    /* An unnamed-label reference vs. a size prefix followed by -1. */
    scan(&sc, "bne :-\nlda b8:-1,x\n");
    CHECK_KINDS(&sc, TOK_IDENT, TOK_COLON, TOK_MINUS, TOK_EOL,
                TOK_IDENT, TOK_IDENT, TOK_COLON, TOK_MINUS, TOK_INT, TOK_COMMA, TOK_IDENT,
                TOK_EOL);
    CHECK(sc.toks[0].space_before);  /* start of line */
    CHECK(sc.toks[1].space_before);  /* ':' */
    CHECK(!sc.toks[2].space_before); /* '-' adjacent to ':' */
    CHECK(sc.toks[5].space_before);  /* 'b8' */
    CHECK(!sc.toks[6].space_before); /* ':' adjacent to 'b8' */
    scan_free(&sc);
}

static void test_invalid_characters(void)
{
    Scan sc;
    scan(&sc, "lda ?\nlda `x\n\x01");
    CHECK_KINDS(&sc, TOK_IDENT, TOK_INVALID, TOK_EOL, TOK_IDENT, TOK_INVALID, TOK_IDENT,
                TOK_EOL, TOK_INVALID, TOK_EOL);
    CHECK_INT_EQ(sc.errors, 3);
    CHECK_STR_EQ(sc.last_error, "invalid character (byte $01)");
    scan_free(&sc);

    scan(&sc, ". @ .5");
    CHECK_KINDS(&sc, TOK_INVALID, TOK_INVALID, TOK_INVALID, TOK_INT, TOK_EOL);
    scan_free(&sc);
}

static void test_eof_repeats(void)
{
    StrPool pool;
    strpool_init(&pool);
    Scanner s;
    scanner_init(&s, &pool, 0, "x", 1);
    Token tok;
    scanner_next(&s, &tok);
    scanner_next(&s, &tok);
    CHECK_INT_EQ(tok.kind, TOK_EOL);
    scanner_next(&s, &tok);
    CHECK_INT_EQ(tok.kind, TOK_EOF);
    scanner_next(&s, &tok);
    CHECK_INT_EQ(tok.kind, TOK_EOF);
    strpool_free(&pool);
}

static void test_describe(void)
{
    Scan sc;
    scan(&sc, "lda 18 'A' \"hi\" ,");
    StrBuf sb = STRBUF_INIT;
    token_describe(&sb, &sc.pool, &sc.toks[0]);
    CHECK_STR_EQ(sb_cstr(&sb), "identifier 'lda'");
    sb_clear(&sb);
    token_describe(&sb, &sc.pool, &sc.toks[1]);
    CHECK_STR_EQ(sb_cstr(&sb), "integer 18");
    sb_clear(&sb);
    token_describe(&sb, &sc.pool, &sc.toks[2]);
    CHECK_STR_EQ(sb_cstr(&sb), "character constant 65");
    sb_clear(&sb);
    token_describe(&sb, &sc.pool, &sc.toks[3]);
    CHECK_STR_EQ(sb_cstr(&sb), "string \"hi\"");
    sb_clear(&sb);
    token_describe(&sb, &sc.pool, &sc.toks[4]);
    CHECK_STR_EQ(sb_cstr(&sb), "','");
    sb_free(&sb);
    scan_free(&sc);
}

int main(void)
{
    RUN_TEST(test_empty_input);
    RUN_TEST(test_simple_instruction);
    RUN_TEST(test_line_endings);
    RUN_TEST(test_last_line_without_newline);
    RUN_TEST(test_comments);
    RUN_TEST(test_numbers);
    RUN_TEST(test_hex_suffix_needs_leading_digit);
    RUN_TEST(test_bad_numbers);
    RUN_TEST(test_chars_and_strings);
    RUN_TEST(test_bad_chars_and_strings);
    RUN_TEST(test_identifiers);
    RUN_TEST(test_identifiers_are_interned);
    RUN_TEST(test_operator_words);
    RUN_TEST(test_operators_and_punctuation);
    RUN_TEST(test_6809_operands);
    RUN_TEST(test_space_before);
    RUN_TEST(test_invalid_characters);
    RUN_TEST(test_eof_repeats);
    RUN_TEST(test_describe);
    return test_finish();
}
