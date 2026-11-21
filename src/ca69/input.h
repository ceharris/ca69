#ifndef CA69_INPUT_H
#define CA69_INPUT_H

/*
 * The sources being read: the main file, the files it includes, and the
 * expansions of macros, `.repeat`s and `.define`s, innermost last. Tokens
 * come from the innermost source, ending with its TOK_EOF; the reader then
 * calls input_pop to go on in the source around it (so it can check what
 * must end with the source first), or for a `.repeat`, input_next_pass.
 * An expansion replays a list of tokens.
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

/* What a source is. */
typedef enum InputKind {
    INPUT_FILE,
    INPUT_MACRO,  /* a macro's expansion */
    INPUT_REPEAT, /* a `.repeat`'s body, replayed once for each pass */
    INPUT_DEFINE, /* a `.define`'s replacement, inside a line */
    INPUT_RESULT  /* the result of a token function (tokfunc.h), likewise */
} InputKind;

/*
 * Whether a source of `kind` comes and goes inside a line: it ends
 * without a TOK_EOF of its own, and conditionals don't count it.
 */
bool input_kind_inline(InputKind kind);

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
    InputKind kind;
    uint32_t dbg_act; /* 1 + the debug information's activation of the line
                         it is reading (dbginfo.h), or 0 */
    /* A file: */
    Scanner scanner;
    StrBuf text;    /* the file's contents */
    char *dir;      /* its directory, ending in a separator, or "" */
    size_t line_off; /* the offset of the next line's text */
    uint32_t nlines; /* lines started so far */
    SrcPos *map;     /* its line map (input_set_line_map), or NULL; owned */
    /* An expansion: */
    Token *toks;    /* owned */
    size_t ntoks;
    size_t next;    /* the next token to read */
    StrId macro;    /* the macro's, define's or token function's name */
    SrcPos call;    /* where it was called (a `.repeat`: the directive) */
    InputLineStart *starts; /* where each line starts; owned */
    size_t nstarts;
    size_t next_start;
    /* A `.repeat`: */
    Token *body;    /* the body, which toks is made from; owned */
    StrId counter;  /* the counter's name, or 0 */
    uint32_t pass;  /* the pass being read, from 0 */
    uint32_t passes;
} InputSource;

typedef struct InputStack {
    StrPool *pool;
    InputSource *srcs;
    size_t depth;   /* sources being read */
    size_t cap;
    size_t nfiles;  /* how many of them are files */
    size_t nexpansions;
    size_t ninline; /* how many come and go inside a line (input_kind_inline) */
    const ScanOptions *scan; /* how files are read; NULL for the defaults */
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
 * Give the file just pushed a line map: line n of its text is reported
 * as map[n - 1] (copied), in positions and to the listing. For a
 * translated source (tr69), whose positions are the original's.
 */
void input_set_line_map(InputStack *in, const SrcPos *map, size_t nmap);

/*
 * Start reading an expansion of macro `macro` called at `call`: the
 * `ntoks` tokens of `toks`, whose lines start as `starts` says (each
 * line's first token, in order). Takes over `toks` and `starts`
 * (allocated with the x* helpers).
 */
void input_push_tokens(InputStack *in, StrId macro, const SrcPos *call, Token *toks,
                       size_t ntoks, InputLineStart *starts, size_t nstarts);

/*
 * Start reading `passes` (at least 1) passes of a `.repeat` at `pos`
 * whose body is the `ntoks` tokens of `body`, with lines starting as
 * `starts` says. In each pass, an identifier `counter` (if not 0) is the
 * pass's number. Takes over `body` and `starts`.
 */
void input_push_repeat(InputStack *in, const SrcPos *pos, Token *body, size_t ntoks,
                       InputLineStart *starts, size_t nstarts, StrId counter,
                       uint32_t passes);

/*
 * If the innermost source is a `.repeat` with passes left, start its next
 * pass and return true.
 */
bool input_next_pass(InputStack *in);

/*
 * Start reading the replacement of `.define` `name` used at `call`: the
 * `ntoks` tokens of `toks`, which it takes over.
 */
void input_push_define(InputStack *in, StrId name, const SrcPos *call, Token *toks,
                       size_t ntoks);

/* Likewise, the result of token function `name` (".left") called at `call`. */
void input_push_result(InputStack *in, StrId name, const SrcPos *call, Token *toks,
                       size_t ntoks);

/*
 * How deep the sources being read are, not counting those that come and
 * go inside a line.
 */
size_t input_level(const InputStack *in);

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
