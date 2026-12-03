#ifndef CA69_TR69_H
#define CA69_TR69_H

/*
 * Translating legacy 6809 sources into ca69 sources (milestone 7; the
 * design is in docs/PLAN.md, "Translating legacy sources"). The library is
 * used by tr69, which writes the translation to a file, and (later) by
 * ca69 --dialect, which assembles it as it is made.
 *
 * The translation keeps the original's names, layout and comments, and
 * rewrites only what ca69 reads differently, so that it assembles and
 * links to the bytes the legacy assembler made, at the same addresses.
 * Each ORG starts a segment of its own at a fixed address, and the
 * translation comes with a linker configuration that places them.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/srcpos.h"
#include "common/strbuf.h"

/* The legacy assemblers whose sources can be translated. */
typedef enum Tr69Dialect {
    TR69_DIALECT_AS9, /* the Motorola freeware 6809 assembler */
    TR69_DIALECT_A09, /* a09, L. C. Benschop's and Hermann Seib's assembler */
    TR69_DIALECT_ASMB /* ASMB, TSC's 6809 assembler under FLEX */
} Tr69Dialect;

/* The dialect called `name` ("as9", "a09", "asmb"), or false if there is none. */
bool tr69_find_dialect(const char *name, Tr69Dialect *dialect);

/* The dialect's name. */
const char *tr69_dialect_name(Tr69Dialect dialect);

/* What features the dialect has, for messages: "it has parentheses". */
const char *tr69_features_note(Tr69Dialect dialect);

/*
 * A value given before the first line: a symbol (a09's -D), or the text
 * of a command-line parameter, &A, &B or &C (asmb's).
 */
typedef struct Tr69Define {
    const char *name;
    int32_t value;    /* a09's */
    const char *text; /* asmb's; NULL is "" */
} Tr69Define;

/*
 * Parse -D's argument for the asmb dialect, NAME[=TEXT], NAME being A, B
 * or C (a command-line parameter of ASMB's), into `d`, its name and text
 * pointing into a copy of `arg` in `*name`, which the caller frees. False
 * if it isn't one.
 */
bool tr69_parse_parameter(const char *arg, Tr69Define *d, char **name);

typedef struct Tr69Options {
    Tr69Dialect dialect;
    bool parentheses; /* the parentheses feature: '(' and ')' group terms */
    const Tr69Define *defines; /* a09's: -D NAME=VALUE; asmb's: -D A=TEXT */
    size_t ndefines;
} Tr69Options;

/*
 * Enable the dialect feature called `name` ("parentheses"): an extension
 * to what the legacy assembler reads, for sources written with another
 * assembler in mind. False if the dialect (opt->dialect) has no such
 * feature.
 */
bool tr69_set_feature(Tr69Options *opt, const char *name);

/* A source file to translate: its name (for messages) and its text. */
typedef struct Tr69Source {
    const char *name;
    const char *text;
    size_t len;
} Tr69Source;

typedef struct Tr69Output {
    StrBuf text;     /* the translated source */
    SrcPos *lines;   /* for each line of `text`, the source line it came
                        from (col 0); {0, 0, 0} for tr69's own lines */
    size_t nlines;
    size_t cap;
    StrBuf config;   /* the linker configuration */
} Tr69Output;

void tr69_output_init(Tr69Output *out);
void tr69_output_free(Tr69Output *out);

/*
 * Translate the sources, read as one (as the legacy assembler reads the
 * files on its command line), into `out`. Problems are reported through
 * diag, at the original's file and line. Returns false if there were
 * errors, when `out` is incomplete.
 */
bool tr69_translate(const Tr69Options *opt, const Tr69Source *srcs, size_t nsrcs,
                    Tr69Output *out);

#endif
