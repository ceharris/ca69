#ifndef CA69_SCANNER_H
#define CA69_SCANNER_H

/*
 * Scanner: turns source text into tokens following ca65's lexical rules.
 *
 * The scanner is context-free. Constructs whose meaning depends on context
 * are assembled by the parser from simpler tokens:
 *
 *   - unnamed-label references (`:+`, `:--`) are a TOK_COLON followed by
 *     adjacent TOK_PLUS / TOK_MINUS tokens;
 *   - size prefixes (`dp:`, `ext:`, `b5:`, `b8:`, `b16:`) are a TOK_IDENT
 *     followed by TOK_COLON;
 *   - `<`, `>` and `<<` are size-forcing operators or expression operators
 *     depending on their position and the `lt_gt_bytes` feature.
 *
 * Token.space_before tells the parser whether tokens are adjacent.
 *
 * Tokens are self-contained: identifier and string text is interned in a
 * StrPool, so a token stays valid after its source buffer is gone (macro
 * bodies are stored and replayed as tokens).
 *
 * Every line ends with TOK_EOL, including a last line without a newline,
 * and the input ends with TOK_EOF.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/srcpos.h"
#include "common/strbuf.h"
#include "common/strpool.h"

typedef enum TokenKind {
    TOK_EOF,
    TOK_EOL,
    TOK_INVALID, /* malformed input; an error has already been reported */

    TOK_IDENT,       /* foo */
    TOK_LOCAL_IDENT, /* @foo: cheap local label (str includes the '@') */
    TOK_DOT_IDENT,   /* .byte, .lobyte: directive or pseudo-function
                        (str includes the '.') */
    TOK_INT,         /* 123, $7f, %1010, 0FFh */
    TOK_CHAR,        /* 'a' */
    TOK_STRING,      /* "text" (str is the contents, without quotes) */

    /* Operators. The word forms (.and, .mod, ...) map onto these too. */
    TOK_PLUS,   /* + */
    TOK_MINUS,  /* - */
    TOK_STAR,   /* * (multiply, or the program counter) */
    TOK_SLASH,  /* / */
    TOK_MOD,    /* .mod */
    TOK_AMP,    /* & .bitand */
    TOK_BAR,    /* | .bitor */
    TOK_CARET,  /* ^ .bitxor */
    TOK_TILDE,  /* ~ .bitnot */
    TOK_SHL,    /* << .shl */
    TOK_SHR,    /* >> .shr */
    TOK_BANG,   /* ! .not */
    TOK_AND,    /* && .and */
    TOK_OR,     /* || .or */
    TOK_XOR,    /* .xor */
    TOK_EQ,     /* = */
    TOK_NE,     /* <> */
    TOK_LT,     /* < */
    TOK_GT,     /* > */
    TOK_LE,     /* <= */
    TOK_GE,     /* >= */
    TOK_ASSIGN, /* := */

    /* Punctuation */
    TOK_LPAREN, /* ( */
    TOK_RPAREN, /* ) */
    TOK_LBRACK, /* [ */
    TOK_RBRACK, /* ] */
    TOK_LBRACE, /* { */
    TOK_RBRACE, /* } */
    TOK_COMMA,  /* , */
    TOK_COLON,  /* : */
    TOK_DCOLON, /* :: */
    TOK_HASH,   /* # */

    TOK_COUNT
} TokenKind;

typedef struct Token {
    TokenKind kind;
    SrcPos pos;
    bool space_before; /* whitespace or the start of the line precedes it */
    uint32_t value;    /* TOK_INT, TOK_CHAR */
    StrId str;         /* identifier text as written; TOK_STRING contents;
                          operator keywords keep their spelling too */
} Token;

typedef struct Scanner {
    const char *buf;
    size_t len;
    size_t pos;
    size_t line_start; /* offset of the first byte of the current line */
    uint32_t file;
    uint32_t line;
    StrPool *pool;
} Scanner;

/*
 * Prepare to scan `len` bytes at `buf`, which must stay valid while
 * scanning. `file` is the source file id used in token positions.
 */
void scanner_init(Scanner *s, StrPool *pool, uint32_t file, const char *buf, size_t len);

/* Scan the next token. After TOK_EOF, keeps returning TOK_EOF. */
void scanner_next(Scanner *s, Token *tok);

/* scanner_next with a TokenSourceFn signature; `scanner` is a Scanner *. */
void scanner_token_source(void *scanner, Token *tok);

/* Whether the `len` bytes at `text` make a name (an identifier). */
bool scanner_is_name(const char *text, size_t len);

/* A short description for diagnostics, e.g. "identifier" or "'+'". */
const char *token_kind_name(TokenKind kind);

/*
 * Append a description of the token including its payload, e.g.
 * "identifier 'lda'", "integer 18", "string \"hi\"".
 */
void token_describe(StrBuf *out, const StrPool *pool, const Token *tok);

#endif
