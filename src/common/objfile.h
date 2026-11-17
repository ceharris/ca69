#ifndef CA69_OBJFILE_H
#define CA69_OBJFILE_H

/*
 * Object files: an in-memory model, and its encoding (docs/OBJECT.md).
 *
 * An object holds the segments of one assembled source file (their bytes,
 * which may be uninitialized, and fixups for the values the linker fills
 * in), the symbols it imports, and the symbols it exports with their
 * values.
 *
 * Expressions are ordinary Expr trees (common/expr.h) whose leaves are
 * constants, imports (EXPR_SYMBOL, `sym` an index into `imports`) and
 * segments (EXPR_SEGMENT, `sym` an index into `segs`). Positions are
 * ordinary SrcPos values: the encoder writes the names of the source
 * files they refer to, and the decoder registers those names with
 * srcfile_add.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/expr.h"
#include "common/srcpos.h"
#include "common/strbuf.h"
#include "common/strpool.h"

#define OBJ_MAJOR 1
#define OBJ_MINOR 0

/* Largest segment, and deepest expression, in an object file. */
#define OBJ_MAX_SEGMENT_SIZE 0x10000u
#define OBJ_MAX_EXPR_DEPTH 1000

typedef enum ObjAddrSize {
    OBJ_ADDR_ABSOLUTE = 0,
    OBJ_ADDR_DIRECT = 1
} ObjAddrSize;

/* How a fixup stores its value; see the table in docs/OBJECT.md. */
typedef enum ObjFixupKind {
    OBJ_FIX_BYTE = 1,    /* 8 bits: -128 to 255 */
    OBJ_FIX_SBYTE = 2,   /* 8 bits: -128 to 127 */
    OBJ_FIX_WORD = 3,    /* 16 bits: -32768 to 65535 */
    OBJ_FIX_WRAP16 = 4,  /* 16 bits: any value, modulo 65536 */
    OBJ_FIX_LONG = 5,    /* 32 bits: any value */
    OBJ_FIX_OFFSET5 = 6, /* low 5 bits of the byte: -16 to 15 */
    OBJ_FIX_DIRECT = 7   /* low 8 bits of an address: 0 to 65535 */
} ObjFixupKind;

typedef struct ObjFixup {
    uint32_t offset;   /* of the value in the segment */
    ObjFixupKind kind;
    SrcPos pos;        /* of the operand */
    Expr *expr;        /* owned */
} ObjFixup;

/* `len` initialized bytes of a segment, from `offset`. */
typedef struct ObjRun {
    uint32_t offset;
    uint32_t len;      /* never 0 */
} ObjRun;

typedef struct ObjSegment {
    StrId name;        /* in ObjFile.pool */
    ObjAddrSize addrsize;
    uint32_t align;    /* a power of two */
    uint8_t *data;     /* `size` bytes, 0 where uninitialized; owned */
    uint32_t size;
    ObjRun *runs;      /* the initialized bytes: in order, neither
                          overlapping nor adjacent */
    size_t nruns;
    size_t runs_cap;
    ObjFixup *fixups;  /* each in a run */
    size_t nfixups;
    size_t fixups_cap;
} ObjSegment;

typedef struct ObjImport {
    StrId name;
    ObjAddrSize addrsize;
    SrcPos pos;        /* of the .import */
} ObjImport;

/* What an exported symbol is (for the linker's map). */
typedef enum ObjExportKind {
    OBJ_EXPORT_LABEL = 1,    /* name: */
    OBJ_EXPORT_CONSTANT = 2  /* name = value */
} ObjExportKind;

typedef struct ObjExport {
    StrId name;
    ObjAddrSize addrsize;
    ObjExportKind kind;
    SrcPos pos;        /* of its definition */
    Expr *expr;        /* its value; owned */
} ObjExport;

/* A label that isn't exported, for the linker's label file (ca69 -g). */
typedef struct ObjLabel {
    StrId name;        /* as written: a cheap local with its '@' */
    SrcPos pos;        /* where it is defined */
    Expr *expr;        /* its address; owned */
} ObjLabel;

typedef enum ObjAssertKind {
    OBJ_ASSERT_EXPR = 1, /* an expression that must not be 0 */
    OBJ_ASSERT_PAGE = 2  /* an address that must be in a direct page (.setdp) */
} ObjAssertKind;

/* What a failed assertion is. */
typedef enum ObjAssertAction {
    OBJ_ASSERT_ERROR = 1,
    OBJ_ASSERT_WARNING = 2
} ObjAssertAction;

/* A condition the linker checks once segments are placed. */
typedef struct ObjAssert {
    ObjAssertKind kind;
    ObjAssertAction action;
    SrcPos pos;        /* of the expression */
    Expr *expr;        /* owned */
    StrId message;     /* EXPR: in ObjFile.pool; empty for none */
    StrId segment;     /* PAGE: the segment whose page it is, or empty */
    uint8_t page;      /* PAGE, without a segment: the page */
} ObjAssert;

typedef struct ObjFile {
    StrPool pool;      /* names */
    ObjSegment *segs;
    size_t nsegs;
    size_t segs_cap;
    ObjImport *imports;
    size_t nimports;
    size_t imports_cap;
    ObjExport *exports;
    size_t nexports;
    size_t exports_cap;
    ObjAssert *asserts;
    size_t nasserts;
    size_t asserts_cap;
    ObjLabel *labels;
    size_t nlabels;
    size_t labels_cap;
} ObjFile;

void obj_init(ObjFile *obj);
void obj_free(ObjFile *obj);

/*
 * Add a segment of `size` bytes; returns its index. With `data`, they are
 * a copy of it, all initialized; with NULL, all are uninitialized, and
 * obj_add_run gives some of them values.
 */
size_t obj_add_segment(ObjFile *obj, const char *name, ObjAddrSize addrsize, uint32_t align,
                       const uint8_t *data, uint32_t size);

/*
 * Initialize `len` bytes of segment `seg` from `offset` with a copy of
 * `data`. Runs are added in order: `offset` is at or after the end of the
 * last run (one that starts there extends it), and the bytes lie within
 * the segment. Nothing happens if `len` is 0.
 */
void obj_add_run(ObjFile *obj, size_t seg, uint32_t offset, const uint8_t *data, uint32_t len);

/* Whether the `len` bytes of `s` from `offset` are all initialized. */
bool obj_initialized(const ObjSegment *s, uint32_t offset, uint32_t len);

/* Add a fixup to segment `seg`; takes ownership of `expr`. */
void obj_add_fixup(ObjFile *obj, size_t seg, uint32_t offset, ObjFixupKind kind, Expr *expr,
                   const SrcPos *pos);

/* Add an import; returns its index. */
size_t obj_add_import(ObjFile *obj, const char *name, ObjAddrSize addrsize, const SrcPos *pos);

/* Add an export; takes ownership of `expr`. */
void obj_add_export(ObjFile *obj, const char *name, ObjAddrSize addrsize, ObjExportKind kind,
                    Expr *expr, const SrcPos *pos);

/*
 * Add an assertion of kind OBJ_ASSERT_EXPR; takes ownership of `expr`.
 * `message` may be empty, for none.
 */
void obj_add_assert(ObjFile *obj, ObjAssertAction action, Expr *expr, const char *message,
                    const SrcPos *pos);

/*
 * Add an assertion of kind OBJ_ASSERT_PAGE, an error if it fails; takes
 * ownership of `expr`. The page is the one segment `segment` starts in,
 * or if `segment` is empty, `page`.
 */
void obj_add_page_assert(ObjFile *obj, Expr *expr, const char *segment, uint8_t page,
                         const SrcPos *pos);

/* Add a label (not exported); takes ownership of `expr`. */
void obj_add_label(ObjFile *obj, const char *name, Expr *expr, const SrcPos *pos);

/* The number of bytes a fixup's value occupies (OFFSET5: the one byte). */
unsigned obj_fixup_width(ObjFixupKind kind);

/* "BYTE", "SBYTE", ...; "?" for an unknown kind. */
const char *obj_fixup_kind_name(ObjFixupKind kind);

/*
 * Append the encoded object to `out`. Returns false after reporting an
 * error if an expression has a leaf other than a constant, an import or a
 * segment of the object (a bug in the caller).
 */
bool obj_encode(const ObjFile *obj, StrBuf *out);

/*
 * Decode an object into `obj` (initialized and empty). `name` is used in
 * error messages. Returns false after reporting the first problem, if
 * the data isn't a valid object file; `obj` then holds what was decoded
 * so far, and must still be freed.
 */
bool obj_decode(ObjFile *obj, const char *name, const uint8_t *data, size_t len);

/*
 * Append a readable description of an object (what od69 prints): one line
 * per segment, row of bytes, range of uninitialized bytes, fixup, import,
 * export and assertion. Expressions are in
 * prefix form, with imports by name and segments as [NAME].
 */
void obj_print(StrBuf *out, const ObjFile *obj);

/* Encode and write to a file; false after reporting an error. */
bool obj_write(const ObjFile *obj, const char *path);

/* Read and decode a file; false after reporting an error. */
bool obj_read(ObjFile *obj, const char *path);

#endif
