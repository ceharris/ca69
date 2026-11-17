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
 * directory given for the kind of file (-I for `.include`,
 * --bin-include-dir for `.incbin`) in order. The working directory isn't
 * searched unless it is one of those.
 *
 * For the listing, the stack can report each line as it starts reading
 * it: when it reads the line's first token (every line has one, its
 * TOK_EOL at least). A line of a macro expansion is reported as the line
 * of the macro's body it comes from.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ca69/scanner.h"
#include "common/strbuf.h"
#include "common/strpool.h"

/* Files may be nested this deep (the main file is 1), and macro expansions this deep. */
#define INPUT_MAX_FILES 32
#define INPUT_MAX_EXPANSIONS 256

/* A line the stack has started reading (InputStack.on_line). */
typedef struct InputLine {
    SrcPos pos;       /* its file and line (col 0); in an expansion, the
                         body's line */
    const char *text; /* a file's line as written, without its end; NULL
                         in an expansion */
    size_t len;
} InputLine;

typedef void (*InputLineFn)(void *ctx, const InputLine *line);

/* Where a line of a macro expansion starts: at token `tok`, from the body's line at `pos`. */
typedef struct InputLineStart {
    size_t tok;
    SrcPos pos;
} InputLineStart;

typedef struct InputSource {
    bool is_file;
    /* A file: */
    Scanner scanner;
    StrBuf text;    /* the file's contents */
    char *dir;      /* its directory, ending in a separator, or "" */
    size_t line_off; /* the offset of the next line's text */
    uint32_t nlines; /* lines started so far */
    /* A macro expansion: */
    Token *toks;    /* owned */
    size_t ntoks;
    size_t next;    /* the next token to read */
    StrId macro;    /* the macro's name */
    SrcPos call;    /* where it was called */
    InputLineStart *starts; /* where each line starts; owned */
    size_t nstarts;
    size_t next_start;
} InputSource;

typedef struct InputStack {
    StrPool *pool;
    InputSource *srcs;
    size_t depth;   /* sources being read */
    size_t cap;
    size_t nfiles;  /* how many of them are files */
    size_t nexpansions;
    InputLineFn on_line; /* if set, called as each line is started */
    void *line_ctx;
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
 * `ntoks` tokens of `toks`, whose lines start as `starts` says (each
 * line's first token, in order). Takes over `toks` and `starts`
 * (allocated with the x* helpers).
 */
void input_push_tokens(InputStack *in, StrId macro, const SrcPos *call, Token *toks,
                       size_t ntoks, InputLineStart *starts, size_t nstarts);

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
