#ifndef CA69_GOLDEN_H
#define CA69_GOLDEN_H

/*
 * Reader for golden instruction-encoding files (the .gold files in
 * tests/golden).
 * The format is described in tests/golden/README.md; tools/golden.py
 * implements the same rules and must be kept in sync with this reader.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/srcpos.h"

#define GOLDEN_MAX_BYTES 16

typedef enum GoldenCpu {
    GOLDEN_CPU_6809,
    GOLDEN_CPU_6309
} GoldenCpu;

typedef enum GoldenKind {
    GOLDEN_PENDING,  /* no expectation recorded yet */
    GOLDEN_EXPECT,   /* "=>": expectation agrees with lwasm */
    GOLDEN_OVERRIDE  /* "=!": expectation set by hand from the datasheets */
} GoldenKind;

typedef struct GoldenEqu {
    char *name;
    char *value; /* literal text, e.g. "$1234" */
} GoldenEqu;

typedef struct GoldenEntry {
    SrcPos pos;
    GoldenCpu cpu;
    uint32_t org;
    int32_t setdp;  /* page number, or -1 when not set */
    size_t nequ;    /* the first nequ entries of GoldenFile.equs apply */
    char *insn;     /* instruction text, without leading/trailing space */
    GoldenKind kind;
    bool error;     /* the instruction is expected to be rejected */
    uint8_t bytes[GOLDEN_MAX_BYTES];
    size_t nbytes;
    char *comment;  /* text after '#' on the expectation side, or NULL */
} GoldenEntry;

typedef struct GoldenFile {
    GoldenEntry *entries;
    size_t count;
    size_t cap;
    GoldenEqu *equs;
    size_t nequs;
    size_t equcap;
} GoldenFile;

void golden_init(GoldenFile *gf);
void golden_free(GoldenFile *gf);

/*
 * Parse golden-file text; `name` is used in diagnostics. Problems are
 * reported through diag; returns true when there were none.
 */
bool golden_parse(GoldenFile *gf, const char *name, const char *text);

/* Read and parse a file. */
bool golden_load(GoldenFile *gf, const char *path);

#endif
