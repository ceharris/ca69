#ifndef CA69_INPUT_H
#define CA69_INPUT_H

/*
 * The source files being read: the main file, and the files it includes,
 * innermost last. Tokens come from the innermost file, ending with its
 * TOK_EOF; the reader then calls input_pop to go on in the file that
 * included it (so it can check what must end with the file first).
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

/* Includes may be nested this deep (the main file is depth 1). */
#define INPUT_MAX_DEPTH 32

typedef struct InputFile {
    Scanner scanner;
    StrBuf text;    /* the file's contents */
    char *dir;      /* its directory, ending in a separator, or "" */
} InputFile;

typedef struct InputStack {
    StrPool *pool;
    InputFile *files;
    size_t depth;
    size_t cap;
} InputStack;

void input_init(InputStack *in, StrPool *pool);
void input_free(InputStack *in);

/*
 * Start reading a file called `name` (as given to the assembler, or the
 * path found by input_find) whose contents are `len` bytes of `text`
 * (copied).
 */
void input_push(InputStack *in, const char *name, const char *text, size_t len);

/* Stop reading the innermost file. */
void input_pop(InputStack *in);

/* A TokenSourceFn (tokreader.h) reading the innermost file. */
void input_token_source(void *stack, Token *tok);

/*
 * Find a file to include: `name` itself if it is absolute, otherwise the
 * first match in the search order above. Returns the path (caller frees)
 * or NULL.
 */
char *input_find(const InputStack *in, const char *const *dirs, size_t ndirs, const char *name);

#endif
