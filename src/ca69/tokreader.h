#ifndef CA69_TOKREADER_H
#define CA69_TOKREADER_H

/*
 * A token stream with one token of lookahead. Parsers read tokens through
 * this rather than from the scanner directly, so the same parser can later
 * read replayed macro bodies.
 */

#include <stdbool.h>

#include "ca69/scanner.h"

/* Produces the next token from some source. */
typedef void (*TokenSourceFn)(void *source, Token *tok);

struct TokenReader;

/*
 * Called as each token becomes the current one. It may replace it, or
 * read on (with tokreader_advance) and leave another token current.
 */
typedef void (*TokenFilterFn)(void *ctx, struct TokenReader *r);

typedef struct TokenReader {
    TokenSourceFn next;
    void *source;
    TokenFilterFn filter; /* if set */
    void *filter_ctx;
    Token cur;   /* the current token */
    Token ahead; /* valid when has_ahead */
    bool has_ahead;
} TokenReader;

/* Start reading from a source; the first token becomes current. */
void tokreader_init(TokenReader *r, TokenSourceFn next, void *source);

/*
 * Pass each token through `filter` as it becomes current, starting with
 * the current one. Tokens already read ahead aren't filtered until they
 * become current.
 */
void tokreader_set_filter(TokenReader *r, TokenFilterFn filter, void *ctx);

/* Move to the next token. */
void tokreader_advance(TokenReader *r);

/* The token after the current one, without consuming anything. */
const Token *tokreader_peek(TokenReader *r);

#endif
