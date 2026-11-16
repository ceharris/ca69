#ifndef CA69_INPUT_H
#define CA69_INPUT_H

/*
 * The sources being read: the main file, the files it includes and the
 * macro expansions it calls, innermost last. Tokens come from the
 * innermost source, ending with its TOK_EOF; the reader then calls
 * input_pop to go on in the source around it (so it can check what must
 * end with the source first). A macro expansion replays a list of tokens.
 *
 * Included files are found as ca65 finds them (checked with 2.19): in the
 * directory of each file being read, innermost first, then in each
 * include directory (-I) in order. The working directory isn't searched
 * unless it is one of those.
 */

#include <stdbool.h>
#include <stddef.h>

#include "ca69/scanner.h"
#include "common/strbuf.h"
#include "common/strpool.h"

/* Files may be nested this deep (the main file is 1), and macro expansions this deep. */
#define INPUT_MAX_FILES 32
#define INPUT_MAX_EXPANSIONS 256

typedef struct InputSource {
    bool is_file;
    /* A file: */
    Scanner scanner;
    StrBuf text;    /* the file's contents */
    char *dir;      /* its directory, ending in a separator, or "" */
    /* A macro expansion: */
    Token *toks;    /* owned */
    size_t ntoks;
    size_t next;    /* the next token to read */
    StrId macro;    /* the macro's name */
    SrcPos call;    /* where it was called */
} InputSource;

typedef struct InputStack {
    StrPool *pool;
    InputSource *srcs;
    size_t depth;   /* sources being read */
    size_t cap;
    size_t nfiles;  /* how many of them are files */
    size_t nexpansions;
} InputStack;

void input_init(InputStack *in, StrPool *pool);
void input_free(InputStack *in);

/*
 * Start reading a file called `name` (as given to the assembler, or the
 * path found by input_find) whose contents are `len` bytes of `text`
 * (copied).
 */
void input_push(InputStack *in, const char *name, const char *text, size_t len);

/*
 * Start reading an expansion of macro `macro` called at `call`: the
 * `ntoks` tokens of `toks` (taken over; allocated with the x* helpers).
 */
void input_push_tokens(InputStack *in, StrId macro, const SrcPos *call, Token *toks,
                       size_t ntoks);

/* The innermost source. */
InputSource *input_top(InputStack *in);

/* Stop reading the innermost source. */
void input_pop(InputStack *in);

/* A TokenSourceFn (tokreader.h) reading the innermost source. */
void input_token_source(void *stack, Token *tok);

/*
 * Find a file to include: `name` itself if it is absolute, otherwise the
 * first match in the search order above (expansions have no directory). Returns the path (caller frees)
 * or NULL.
 */
char *input_find(const InputStack *in, const char *const *dirs, size_t ndirs, const char *name);

#endif
