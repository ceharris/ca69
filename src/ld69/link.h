#ifndef LD69_LINK_H
#define LD69_LINK_H

/*
 * Linking: object files and a configuration in, one image per memory area
 * out (docs/PLAN.md, "Linker").
 *
 * - Objects are added in command-line order. A library is searched where
 *   it is added, as ld65 does (docs/PLAN.md, "Libraries (milestone 8)"):
 *   a member is linked if it exports a name that something already linked
 *   imports (or -u forces) and nothing linked exports, and the members are
 *   gone through again until none is added. The members linked are added
 *   then, in library order, named `lib(member)`.
 *
 * - Every segment of every object must be in the configuration's SEGMENTS.
 *   The pieces of a segment (one per object that has it) are concatenated
 *   in the order the objects were added, each aligned to its own
 *   alignment.
 * - Segments are placed in the order SEGMENTS lists them within each
 *   memory area, from the area's start or a segment's `start` or
 *   `offset`, aligned to the segment's `align`. A segment with `run =
 *   AREA` is placed so in its run area, where its labels are, and also
 *   in its load area (aligned to its `align_load`), where its bytes are;
 *   it takes up space in both. Gaps between segments are filled with the
 *   area's `fillval`, and a segment's uninitialized bytes and the
 *   padding between its pieces with its own (by default, its load
 *   area's). A segment of type bss may have no initialized bytes.
 * - A segment is direct when its objects say so, and they must agree. A
 *   direct segment must lie within one 256-byte page.
 * - Fixups are evaluated with each segment leaf the address of that
 *   object's piece, checked against the range of their kind, and stored.
 * - Then each object's assertions are evaluated the same way: one whose
 *   value is 0 is an error or a warning, as it says, and a page assertion
 *   (.setdp) whose address isn't in its page is an error.
 *
 * Each memory area is then written to its file, in the file's format
 * (FILES). As a raw binary image (bin), it starts at the area's start
 * address and ends at its last initialized byte (or at its end, with
 * `fill = yes`). As S-records (srec), Intel HEX (ihex) or a FLEX binary
 * (flex), only its initialized bytes are written, at their addresses:
 * not the gaps between segments, uninitialized bytes or `fill = yes`
 * padding. Records hold at most 16 bytes (255 in a FLEX binary), and a
 * new one starts where initialized bytes resume after a gap; lines end
 * with CR LF on every platform. Each hex file ends with its end record,
 * an S9 or the Intel HEX type 01 record. The entry point (-e), if one is
 * given, is a FLEX binary's transfer address (its last record, $16, which
 * is left out without one), the S9 record's address (else 0), and is
 * written in a type 05 record before the Intel HEX end
 * record (else there is none); every such file has it.
 *
 * Symbols: those defined with -D and SYMBOLS's exports; for each memory
 * area with `define = yes` __NAME_START__, __NAME_SIZE__, __NAME_LAST__
 * (the address after its last segment) and __NAME_FILEOFFS__ (its
 * offset in its file); for each segment with `define = yes`
 * __NAME_LOAD__ and __NAME_RUN__ (its load and run addresses) and
 * __NAME_SIZE__; each
 * object's exports; and SYMBOLS's weak symbols that nothing else
 * defines. Every import (an object's, -u's or SYMBOLS's) must name one
 * of them, and no name may be defined twice. -D's symbols and SYMBOLS's
 * exports and imports count in library searches, as in ld65; the
 * others are made after them. The configuration's symbols are absolute
 * unless SYMBOLS says `addrsize = direct`; an import declared direct
 * that names an absolute symbol is a warning (as in ld65).
 *
 * The configuration's values that name symbols (a memory area's start,
 * say) are computed before the segments are placed (config_resolve), so
 * they may name only symbols whose values don't depend on placement: -D's,
 * constants of SYMBOLS or of objects.
 * An export's value is computed when an expression first needs it, so
 * it may depend on imports (but not on itself). After the fixups and
 * assertions, every export that nothing used is computed too, so that an
 * error in one fails the link whether or not a map is asked for.
 *
 * The map file (link_write_map, map.c) lists each object's pieces of
 * segments, the segments, the exports and the imports, as ld65's does.
 * The label file (link_write_labels) lists every export, then the labels
 * of objects assembled with `ca69 -g`. The debug file
 * (link_write_dbgfile) is cc65's, as ld65 writes it.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/libfile.h"
#include "common/objfile.h"
#include "ld69/config.h"

typedef struct LinkObject {
    char *name;         /* for messages; owned */
    char *module;       /* its module name (the debug file's): the object
                           file's name without its directories, or the
                           library member's; owned */
    size_t lib;         /* 1 + the index in Linker.libs of the library it
                           is from, or 0 */
    ObjFile obj;
    uint32_t *seg_addr; /* per object segment: where it is placed (runs) */
    uint32_t *seg_fill; /* per object segment: alignment padding before it */
    size_t *seg_area;   /* per object segment: the memory area its bytes are in */
    uint32_t *seg_load; /* per object segment: the address of its bytes there */
    size_t *import_sym; /* per import: index into Linker.syms */
} LinkObject;

/* An object's part of a segment. */
typedef struct LinkPiece {
    size_t obj;         /* index into Linker.objs */
    size_t seg;         /* index into that object's segments */
} LinkPiece;

/* A segment of the configuration, as placed. */
typedef struct LinkSegment {
    LinkPiece *pieces;
    size_t npieces;
    size_t pieces_cap;
    ObjAddrSize addrsize; /* its first piece's */
    uint32_t start;     /* its (run) address */
    uint32_t load;      /* its load address: `start` unless it runs elsewhere */
    uint32_t size;      /* in bytes, including gaps for alignment */
    bool run_placed;    /* `start` and `size` are set */
} LinkSegment;

/* A memory area's contents. */
typedef struct LinkArea {
    uint8_t *data;      /* the area's `size` bytes */
    bool *init;         /* per byte: initialized by an object */
    uint32_t len;       /* how many to write: `size` with `fill = yes`,
                           otherwise up to its last initialized byte */
} LinkArea;

typedef enum LinkSymState {
    LSYM_PENDING,       /* not computed yet */
    LSYM_BUSY,          /* being computed (to find a symbol that depends on itself) */
    LSYM_DONE,          /* `value` is set */
    LSYM_FAILED         /* an error has been reported */
} LinkSymState;

/* The configuration's symbols have this as their object. */
#define LINK_CONFIG ((size_t)-1)

/* What a symbol of the configuration (LinkSymbol.obj == LINK_CONFIG) is. */
typedef enum LinkGen {
    LGEN_SYMBOL,        /* a SYMBOLS or -D symbol: exp indexes Config.syms */
    LGEN_SEG_LOAD,      /* a segment's: exp indexes Config.segs */
    LGEN_SEG_RUN,
    LGEN_SEG_SIZE,
    LGEN_MEM_START,     /* a memory area's: exp indexes Config.mems */
    LGEN_MEM_SIZE,
    LGEN_MEM_LAST,
    LGEN_MEM_FILEOFFS
} LinkGen;

/* Label-file formats (-Ln, --label-format). */
typedef enum LabelFormat {
    LABELS_GENERIC,     /* NAME=0xVALUE, scoped names qualified */
    LABELS_VICE         /* al 00VALUE .NAME, plain names (VICE's, as ld65's) */
} LabelFormat;

/* A symbol that imports can name. */
typedef struct LinkSymbol {
    StrId name;         /* in Linker.names */
    size_t obj;         /* the exporting object, or LINK_CONFIG */
    size_t exp;         /* index into that object's exports (or see LinkGen) */
    LinkGen gen;        /* for LINK_CONFIG */
    SrcPos pos;         /* of its definition */
    ObjAddrSize addrsize;
    bool label;         /* a label, not a constant */
    bool referenced;    /* an import names it */
    LinkSymState state;
    int32_t value;
} LinkSymbol;

/* An import forced on the command line (-u). */
typedef struct LinkForced {
    StrId name;         /* in Linker.names */
    ObjAddrSize addrsize;
} LinkForced;

typedef struct Linker {
    Config *cfg;        /* its pending values are computed by link_run */
    LinkObject *objs;
    size_t nobjs;
    size_t objs_cap;
    LinkSegment *segs;  /* parallel to cfg->segs */
    LinkArea *areas;    /* parallel to cfg->mems; set by link_run */
    uint32_t *area_end; /* parallel to cfg->mems: the address after its last segment */
    bool placed;        /* the segments are placed and the areas filled */
    StrPool names;      /* symbol names */
    LinkSymbol *syms;
    size_t nsyms;
    size_t syms_cap;
    size_t *sym_of;     /* per name in `names`: 1 + index into syms, or 0 */
    size_t sym_of_cap;
    uint8_t *name_use;  /* per name in `names`: imported or exported so far
                           (LINK_IMPORTED, LINK_EXPORTED), for library searches */
    size_t name_use_cap;
    LinkForced *forced;
    size_t nforced;
    size_t forced_cap;
    char **libs;        /* the libraries members are linked from, in the
                           order they are added; owned */
    size_t nlibs;
    size_t libs_cap;
    bool has_entry;     /* an entry point is given (-e) */
    bool entry_named;   /* ... as a symbol, entry_name; else as `entry` */
    StrId entry_name;   /* in `names` */
    uint32_t entry;     /* its address, after link_run */
} Linker;

/*
 * Start a link with a configuration (read already: its -D symbols and
 * SYMBOLS's exports and imports count from the first library searched).
 */
void link_init(Linker *l, Config *cfg);
void link_free(Linker *l);

/* Add an object, taking its contents (*obj is left empty). */
void link_add_object(Linker *l, ObjFile *obj, const char *name);

/*
 * Search a library, adding the members needed so far (see above); `name`
 * is the library's, for messages and the map. False after reporting an
 * error (a member that isn't a valid object).
 */
bool link_add_library(Linker *l, const LibFile *lib, const char *name);

/*
 * Read an object file or a library (told apart by their magic) and add
 * it; false after reporting an error.
 */
bool link_read_file(Linker *l, const char *path);

/*
 * Import `name` as if an object did (ld69 -u), before any object is
 * added: it pulls in the library member that exports it, and must be
 * exported by something.
 */
void link_force_import(Linker *l, const char *name, ObjAddrSize addrsize);

/*
 * Give the entry point (-e), before any object is added: a symbol, which
 * counts as an import (as -u's: it pulls in the library member that
 * exports it, and must be exported by something), or an address. Its
 * value must be an address ($0000 to $FFFF).
 */
void link_set_entry_symbol(Linker *l, const char *name);
void link_set_entry_address(Linker *l, uint32_t addr);

/*
 * Place the segments and fill in the fixups, into Linker.areas. Returns
 * false after reporting every error found.
 */
bool link_run(Linker *l);

/*
 * The value of a symbol after a successful link_run: true and *value
 * set, or false if it isn't defined or (after reporting) has an error.
 */
bool link_symbol_value(Linker *l, const char *name, int32_t *value);

/*
 * Write each memory area that has a file to it, after link_run: `output`
 * for the output file (%O). Areas with the same file are written one
 * after another, in the order MEMORY lists them (in S-records or Intel
 * HEX, followed by one end record). False after reporting an error.
 */
bool link_write(const Linker *l, const char *output);

/*
 * Write the map file to `path` after a successful link_run (map.c): only
 * what is used (non-empty pieces and segments, exports that something
 * imports), or with `verbose` (-vm), everything. False after reporting
 * an error.
 */
bool link_write_map(const Linker *l, const char *path, bool verbose);

/*
 * Write the label file to `path` after a successful link_run (map.c):
 * one line for each export (in the order of the objects and of the
 * exports in each, the configuration's symbols first), then for each
 * label of each object. In the generic format a line is `NAME=0xVALUE`
 * (at least 4 hex digits; a scoped label's name qualified, `pr::inner`);
 * in VICE's, `al 00VALUE .NAME` (at least 6 hex digits; the plain name,
 * `.inner`). False after reporting an error.
 */
bool link_write_labels(Linker *l, const char *path, LabelFormat format);

/*
 * Write the debug file to `path` after a successful link_run (dbgfile.c),
 * in cc65's format, version 2.0, as ld65 --dbgfile writes it: the source
 * files, libraries, modules and segments, and from objects assembled with
 * `ca69 -g`, their lines, spans, scopes and symbols. `output` is the
 * output file (%O), for the segments' files. False after reporting an
 * error.
 */
bool link_write_dbgfile(Linker *l, const char *path, const char *output);

/* The file memory area `m` is written to (`output` for %O), or NULL if none. */
const char *link_area_file(const Linker *l, size_t m, const char *output);

/*
 * Where memory area `m`'s bytes start in its file, after link_run: the
 * bytes written for the areas before it there (its __NAME_FILEOFFS__).
 * In S-records and Intel HEX, the offset in the image the records hold.
 */
uint32_t link_area_offset(const Linker *l, size_t m);

/*
 * Evaluate `e`, an expression of object `obj`, after link_run; reports
 * errors.
 */
EvalStatus link_eval(Linker *l, size_t obj, const Expr *e, int32_t *value);

#endif
