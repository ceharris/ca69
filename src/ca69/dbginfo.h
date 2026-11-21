#ifndef CA69_DBGINFO_H
#define CA69_DBGINFO_H

/*
 * What the assembler records for the object's debug information (ca69
 * -g; docs/OBJECT.md, "Symbols", "Lines", "Scopes", "File sizes"), which
 * objout.c writes. It is recorded whether or not -g is given, since
 * `.debuginfo` may turn it on anywhere.
 *
 * Lines are recorded as ca65 records them. While a statement is
 * assembled, these lines are active:
 *
 *   - the line of the innermost file being read. A line that calls a
 *     macro, or ends a `.repeat`, stays active while the expansion is
 *     read, so it has all the expansion's bytes;
 *   - in each macro expansion being read, the line of the macro's body
 *     it is at: a MACRO line whose count is the number of expansions
 *     open, this one included;
 *   - in each `.repeat` being read, the line of its body: a SOURCE line
 *     whose count is the number of `.repeat`s open.
 *
 * A line is its file, line number, type and count: the same body line
 * in two expansions is one line. Each time a line becomes active is an
 * activation; the bytes made while it is active are, in each segment,
 * one span. Each statement records the activations active when it starts
 * (a set), and once layout has placed its bytes, objout.c works out the
 * spans. A symbol's definitions and references record the set active
 * too, which gives the lines that define and refer to it.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ca69/input.h"
#include "common/srcpos.h"

/* No set of activations. */
#define DBG_NONE UINT32_MAX

typedef struct DbgLine {
    SrcPos pos;      /* its file and line (col 0) */
    bool macro;      /* a line of a macro's body (else of a file or a `.repeat`) */
    uint32_t count;  /* see above */
} DbgLine;

/* A definition of a symbol (`def`), or a reference to one, with the set active then. */
typedef struct DbgUse {
    uint32_t sym;    /* its handle */
    uint32_t set;    /* the set (DbgInfo.sets) */
    bool def;
} DbgUse;

/* A .proc or .scope: the statements made while it was open. */
typedef struct DbgScope {
    bool recorded;   /* opened by asm_open_scope */
    size_t first;    /* the statements from `first` to `end` (not included) */
    size_t end;
    uint32_t label;  /* a .proc's label, or 0 */
} DbgScope;

/* The size of a source file read: the main file, an included file, an .incbin's. */
typedef struct DbgFile {
    uint32_t file;   /* srcfile id */
    uint32_t size;
} DbgFile;

typedef struct DbgInfo {
    DbgLine *lines;
    size_t nlines;
    size_t lines_cap;
    uint32_t *hash;  /* open addressing: 1 + a line, or 0 */
    size_t hash_cap; /* a power of two, or 0 */
    uint32_t *acts;  /* activation -> its line */
    size_t nacts;
    size_t acts_cap;
    uint32_t *sets;  /* each set: its count, then its activations */
    size_t nsets;    /* (the length of the array) */
    size_t sets_cap;
    uint32_t last_set; /* the set made last, or DBG_NONE */
    DbgUse *uses;
    size_t nuses;
    size_t uses_cap;
    DbgScope *scopes; /* by the symbol table's scope index */
    size_t nscopes;
    DbgFile *files;
    size_t nfiles;
    size_t files_cap;
} DbgInfo;

void dbg_init(DbgInfo *d);
void dbg_free(DbgInfo *d);

/* Record a source file read, `size` bytes, unless it was read before. */
void dbg_file(DbgInfo *d, uint32_t file, size_t size);

/*
 * The innermost source of `in` has started reading `line`
 * (InputStack.on_line): make its line active.
 */
void dbg_line(DbgInfo *d, InputStack *in, const InputLine *line);

/* The set of activations active now (for a statement), or DBG_NONE if none is. */
uint32_t dbg_set(DbgInfo *d, const InputStack *in);

/* Symbol `sym` is defined (`def`) or referred to now. */
void dbg_use(DbgInfo *d, const InputStack *in, uint32_t sym, bool def);

/* Scope `scope` (the symbol table's) opens, with the `.proc` label `label` (or 0), before statement `stmt`. */
void dbg_open_scope(DbgInfo *d, uint32_t scope, uint32_t label, size_t stmt);

/* Scope `scope` closes, before statement `stmt`. */
void dbg_close_scope(DbgInfo *d, uint32_t scope, size_t stmt);

#endif
