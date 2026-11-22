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

/*
 * Debug information (ca69 -g): the symbols of the source, the lines that
 * made bytes or define or use symbols, the scopes, and the sizes of the
 * files read. The linker uses the labels for its label file (ld69 -Ln)
 * and all of it for its debug file (--dbgfile).
 */

/* `size` bytes of segment `seg` from `offset`, made by a line or in a scope. */
typedef struct ObjSpan {
    uint32_t seg;      /* index into segs */
    uint32_t offset;
    uint32_t size;     /* never 0 */
} ObjSpan;

typedef enum ObjLineType {
    OBJ_LINE_SOURCE = 0, /* a line of a file, or of a `.repeat`'s body */
    OBJ_LINE_MACRO = 2   /* a line of a macro's body, in an expansion */
} ObjLineType;

typedef struct ObjLine {
    SrcPos pos;        /* its file and line (col 0) */
    ObjLineType type;
    uint32_t count;    /* MACRO: the macro expansions open; SOURCE: the
                          `.repeat`s open (0 for a file's line) */
    ObjSpan *spans;    /* the bytes it made; owned */
    size_t nspans;
    size_t spans_cap;
} ObjLine;

typedef enum ObjScopeKind {
    OBJ_SCOPE_FILE = 0,   /* the file's: scope 0, and only it */
    OBJ_SCOPE_PLAIN = 1,  /* .scope */
    OBJ_SCOPE_PROC = 2,   /* .proc */
    OBJ_SCOPE_STRUCT = 3, /* .struct or .union */
    OBJ_SCOPE_ENUM = 4    /* .enum */
} ObjScopeKind;

typedef struct ObjScope {
    StrId name;        /* empty for the file's and anonymous scopes */
    ObjScopeKind kind;
    uint32_t parent;   /* 1 + the index of the scope it is in; 0 for the file's */
    uint32_t size;     /* in bytes (a structure's, or the bytes put in the
                          segment it opened in); 0 for an enum */
    uint32_t sym;      /* 1 + the index of the symbol naming it (a .proc's
                          label), or 0 */
    ObjSpan *spans;    /* the bytes made in it; owned */
    size_t nspans;
    size_t spans_cap;
} ObjScope;

typedef enum ObjSymKind {
    OBJ_SYM_LABEL = 1,     /* name: */
    OBJ_SYM_CONSTANT = 2,  /* name = value, .set, a structure or enum member */
    OBJ_SYM_IMPORT = 3     /* .import */
} ObjSymKind;

typedef struct ObjSymbol {
    StrId name;        /* its own, without its scopes: a cheap local with
                          its '@' */
    ObjSymKind kind;
    ObjAddrSize addrsize;
    bool exported;
    uint32_t scope;    /* index into scopes */
    uint32_t parent;   /* a cheap local: 1 + the index of the symbol it
                          belongs to; 0 for none */
    uint32_t size;     /* in bytes: a label's line's, a member's; 0 for none */
    SrcPos pos;        /* where it is defined (an import: its .import) */
    uint32_t *lines;   /* indices into lines: ndefs that define it, then
                          nrefs that refer to it; owned */
    size_t ndefs;
    size_t nrefs;
    Expr *expr;        /* LABEL, CONSTANT: its value, or NULL if it can't be
                          written (it names an import the object hasn't
                          got); owned */
    uint32_t import;   /* IMPORT: index into imports */
} ObjSymbol;

/* The size of a source file read (in the file table). */
typedef struct ObjFileSize {
    uint32_t file;     /* srcfile id */
    uint32_t size;
} ObjFileSize;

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
    uint32_t *files;   /* source files (srcfile ids), each once: the file
                          assembled first (ca69 always adds it), then any
                          others. The encoder writes these first in the
                          file table, then each other file a position
                          names; the decoder gives the whole table. */
    size_t nfiles;
    size_t files_cap;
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
    ObjSymbol *syms;   /* debug information (ca69 -g) */
    size_t nsyms;
    size_t syms_cap;
    ObjLine *lines;
    size_t nlines;
    size_t lines_cap;
    ObjScope *scopes;
    size_t nscopes;
    size_t scopes_cap;
    ObjFileSize *file_sizes;
    size_t nfile_sizes;
    size_t file_sizes_cap;
} ObjFile;

void obj_init(ObjFile *obj);
void obj_free(ObjFile *obj);

/* Add a source file (a srcfile id) to `files`, unless it is there already. */
void obj_add_file(ObjFile *obj, uint32_t file);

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

/*
 * Add a symbol to the debug information; takes ownership of `expr` (NULL
 * for an import, or a value that can't be written). The caller fills in
 * the rest: `scope` (0 now), `parent`, `size`, `exported`, `import` and
 * the lines (obj_symbol_lines).
 */
ObjSymbol *obj_add_symbol(ObjFile *obj, const char *name, ObjSymKind kind, ObjAddrSize addrsize,
                          Expr *expr, const SrcPos *pos);

/* Give a symbol the lines defining it (`defs`) and referring to it (`refs`), copied. */
void obj_symbol_lines(ObjSymbol *sym, const uint32_t *defs, size_t ndefs, const uint32_t *refs,
                      size_t nrefs);

/* Add a line; returns its index. */
size_t obj_add_line(ObjFile *obj, const SrcPos *pos, ObjLineType type, uint32_t count);

/* Add a scope (scope 0 is the file's); returns its index. */
size_t obj_add_scope(ObjFile *obj, const char *name, ObjScopeKind kind, uint32_t parent,
                     uint32_t size, uint32_t sym);

/* Add a span to a line's or scope's list (nothing if `size` is 0). */
void obj_add_span(ObjSpan **spans, size_t *n, size_t *cap, uint32_t seg, uint32_t offset,
                  uint32_t size);

/* Record the size of the source file `file` (a srcfile id). */
void obj_add_file_size(ObjFile *obj, uint32_t file, uint32_t size);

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
 * export and assertion, then the debug information: file sizes, scopes,
 * lines and symbols. Expressions are in
 * prefix form, with imports by name and segments as [NAME].
 */
void obj_print(StrBuf *out, const ObjFile *obj);

/* Encode and write to a file; false after reporting an error. */
bool obj_write(const ObjFile *obj, const char *path);

/* Read and decode a file; false after reporting an error. */
bool obj_read(ObjFile *obj, const char *path);

#endif
