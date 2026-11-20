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
 *
 * How text is read can change as it is read (ScanOptions): `.feature`,
 * `.case`, `.linecont` and `.localchar` change the options a scanner
 * points to, and each change applies from the next token it scans.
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
    TOK_LOCAL_IDENT, /* @foo: cheap local label (str includes the '@', or
                        the local character in use) */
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

/*
 * How text is read (docs/PLAN.md, "How text is read"). By default, as in
 * ca65, all are off and local_char is '@'.
 */
typedef struct ScanOptions {
    char local_char;            /* starts a cheap local: '@' or '?' (.localchar) */
    bool ignore_case;           /* names are upper-cased (.case -, -i) */
    bool line_continuations;    /* a backslash ending a line joins the next to it */
    bool string_escapes;        /* \\ \' \" \t \r \n \xNN in strings */
    bool c_comments;            /* C comments, which may span lines */
    bool underline_in_numbers;  /* '_' between a number's digits */
    bool loose_string_term;     /* strings in '' too; one character is a character constant */
    bool loose_char_term;       /* a one-character string is a character constant
                                   (in expressions: the parser's, not the scanner's) */
    bool missing_char_term;     /* 'a without its closing quote */
    bool at_in_identifiers;     /* '@' in names, not first */
    bool dollar_in_identifiers; /* '$' likewise */
    bool leading_dot_in_identifiers; /* .name is a name if it isn't a keyword */
} ScanOptions;

/* Set `o` to ca65's defaults. */
void scan_options_init(ScanOptions *o);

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
    uint32_t line;     /* the current line, counted in the text */
    uint32_t tok_line; /* the line, in the text, the last token started on */
    StrPool *pool;
    const ScanOptions *opts; /* never NULL */
    const SrcPos *map; /* with a line map, each line's position, else NULL */
    size_t nmap;
} Scanner;

/*
 * Prepare to scan `len` bytes at `buf`, which must stay valid while
 * scanning. `file` is the source file id used in token positions. The
 * options are ca65's defaults until scanner_set_options.
 */
void scanner_init(Scanner *s, StrPool *pool, uint32_t file, const char *buf, size_t len);

/*
 * Scan with the options at `opts` (which must stay valid), as they are
 * when each token is scanned.
 */
void scanner_set_options(Scanner *s, const ScanOptions *opts);

/*
 * Give the text's lines the positions in `map` (`nmap` entries, which
 * must stay valid): line n of the text is reported as map[n - 1]'s file
 * and line, keeping the column in the text. Used for a translated source
 * (tr69), so that positions are the original's.
 */
void scanner_set_line_map(Scanner *s, const SrcPos *map, size_t nmap);

/* The position of line `line` of the text (col 0), through the line map if any. */
SrcPos scanner_line_pos(const Scanner *s, uint32_t line);

/* Scan the next token. After TOK_EOF, keeps returning TOK_EOF. */
void scanner_next(Scanner *s, Token *tok);

/* scanner_next with a TokenSourceFn signature; `scanner` is a Scanner *. */
void scanner_token_source(void *scanner, Token *tok);

/* Whether the `len` bytes at `text` make a name (an identifier) with options `opts`. */
bool scanner_is_name(const ScanOptions *opts, const char *text, size_t len);

/*
 * Whether `text` (with its '.') is a keyword: one of ca65's directives,
 * functions and operators, or one of ca69's own. With
 * leading_dot_in_identifiers, other words with a leading dot are names.
 */
bool scanner_is_keyword(const char *text, size_t len);

/* A short description for diagnostics, e.g. "identifier" or "'+'". */
const char *token_kind_name(TokenKind kind);

/*
 * Append a description of the token including its payload, e.g.
 * "identifier 'lda'", "integer 18", "string \"hi\"".
 */
void token_describe(StrBuf *out, const StrPool *pool, const Token *tok);

#endif
