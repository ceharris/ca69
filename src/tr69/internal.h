#ifndef CA69_TR69_INTERNAL_H
#define CA69_TR69_INTERNAL_H

/*
 * What the dialects share (tr69.c): the translated text and its line
 * map, built a line at a time with each field at a column; the symbols;
 * and the ORG blocks, which become segments and the linker
 * configuration. A dialect (as9.c, a09.c) reads the sources and calls these.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/compiler.h"
#include "common/srcpos.h"
#include "common/strbuf.h"
#include "common/strpool.h"
#include "tr69/tr69.h"

/* A source line, without its line end. Past its end, it reads as NULs. */
typedef struct TrLine {
    const char *s;
    size_t n;
} TrLine;

static inline int tr_at(const TrLine *l, size_t i)
{
    return i < l->n ? (unsigned char)l->s[i] : 0;
}

typedef struct TrSym {
    bool defined; /* defined somewhere in the sources (found before translating) */
    bool seen;    /* its definition has been translated */
    bool known;   /* its value is known to the translator (seen, and an EQU of
                     numbers, characters and such EQUs) */
    bool taken;   /* the result of renaming another name */
    bool variable; /* a09: defined with SET more than once */
    unsigned defs; /* a09, asmb: how many lines define it (in the lines assembled) */
    bool ranged;  /* asmb: lo and hi hold the range of ca69's value, when not known */
    int32_t lo;
    int32_t hi;
    int32_t value;
    StrId out;    /* the name written for it; 0 until worked out */
    StrId spelling; /* a09: for a name's first 32 characters, the name first defined
                       with them, in full; 0 if none */
} TrSym;

/* An ORG block: a segment of its own, at a fixed address. */
typedef struct TrBlock {
    uint32_t addr;
    char name[24];
    bool bytes; /* holds bytes, not only reserved space */
    bool space; /* asmb: reserves space (RMB) */
    bool optional; /* may be empty, holding only labels: optional = yes */
} TrBlock;

typedef struct Tr {
    const Tr69Options *opt;
    bool fold_case; /* names are case-insensitive: the translation starts with .case - */
    bool flex;      /* the linker configuration writes a FLEX binary, not S-records */
    bool transfer;  /* the translation exports TR_TRANSFER, the transfer address */
    void *dialect;  /* the dialect's own state, while it translates */
    StrPool pool;
    TrSym *syms; /* indexed by StrId */
    size_t symcap;
    TrBlock *blocks;
    size_t nblocks;
    size_t blockcap;
    bool dollar;   /* a name written has a '$' */
    bool dot;      /* a name written starts with '.' */
    bool upper;    /* write directives in upper case (the line's mnemonic is) */
    size_t indent; /* column for tr69's own statements */
    SrcPos pos;    /* the source line being translated */
    const SrcPos *map_at; /* if not NULL, the source line the line map gives for the lines
                             written (asmb: a macro call's, for the lines of its expansion) */
    StrBuf body;   /* the translation, without its first lines */
    SrcPos *map;   /* the source line of each line of `body` */
    size_t nmap;
    size_t mapcap;
    StrBuf cur;    /* the output line being built */
    size_t col;    /* its width so far */
} Tr;

/* The column (from 0) of s[off], with tabs every 8 columns. */
size_t tr_column(const char *s, size_t off);

/*
 * Call `fn` for each line of each source, in order, with t->pos set to
 * the line. A '\r' before a line's '\n' is dropped. When `fn` returns
 * false, the rest of that file is passed to `skipped` instead (a09's END),
 * if it isn't NULL.
 */
void tr_each_line(Tr *t, const Tr69Source *srcs, size_t nsrcs,
                  bool (*fn)(Tr *, const TrLine *), void (*skipped)(Tr *, const TrLine *));

/* Report at the current line, column `col` (from 0), or no column if SIZE_MAX. */
void tr_error(Tr *t, size_t col, const char *fmt, ...) CA69_PRINTF(3, 4);
void tr_warning(Tr *t, size_t col, const char *fmt, ...) CA69_PRINTF(3, 4);

/*
 * Building output lines. tr_field pads the line to `col` (with at least
 * one space after earlier text) and appends `text`. tr_comment adds a
 * comment, putting "; " before text that doesn't start with ';' so that
 * the text stays at `col` where there is room. tr_end_line finishes the
 * line, for the current source line.
 */
void tr_field(Tr *t, size_t col, const char *text);
void tr_append(Tr *t, const char *text, size_t len); /* no padding */
void tr_fieldn(Tr *t, size_t col, const char *text, size_t len);
void tr_comment(Tr *t, size_t col, const char *text, size_t len);
void tr_end_line(Tr *t);

/* A directive's name (".byte") in the case of the line's mnemonic. */
const char *tr_directive(Tr *t, const char *name);

/* Symbols. */
StrId tr_intern(Tr *t, const char *s, size_t len);
TrSym *tr_sym(Tr *t, StrId id);
/* The name ca69 reads for `id`, renamed if it has to be. */
const char *tr_name(Tr *t, StrId id);
/* Write the definition of `id`, at column 0: "name:", or "::name:" when the
   name is a mnemonic. With `equ`, without the colon. */
void tr_define(Tr *t, StrId id, bool equ);

/*
 * ORG blocks. tr_block starts the block at 0 if no ORG came first (lines
 * of its own before the current one). tr_org starts a block at `addr`,
 * writing its .segment line; the caller writes the .org.
 */
TrBlock *tr_block(Tr *t);
void tr_org(Tr *t, uint32_t addr);

/* Write the definition of the name `name` (as tr_define does). */
void tr_define_name(Tr *t, const char *name, bool equ);

/* The symbol for the transfer address (asmb's END), for ld69's -e. */
#define TR_TRANSFER "__TRANSFER"

/* Dialects. */
void as9_translate(Tr *t, const Tr69Source *srcs, size_t nsrcs);
void a09_translate(Tr *t, const Tr69Source *srcs, size_t nsrcs);
void asmb_translate(Tr *t, const Tr69Source *srcs, size_t nsrcs);

#endif
