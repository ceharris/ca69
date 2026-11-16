#ifndef LD69_LINK_H
#define LD69_LINK_H

/*
 * Linking: object files and a configuration in, one image per memory area
 * out (docs/PLAN.md, "Linker").
 *
 * - Every segment of every object must be in the configuration's SEGMENTS.
 *   The pieces of a segment (one per object that has it) are concatenated
 *   in the order the objects were added, each aligned to its own
 *   alignment.
 * - Segments are placed in the order SEGMENTS lists them within each
 *   memory area, from the area's start or a segment's `start`, aligned to
 *   the segment's `align`. Gaps are filled with the area's `fillval`.
 * - Fixups are evaluated with each segment leaf the address of that
 *   object's piece, checked against the range of their kind, and stored.
 *
 * Each memory area is then written to its file, as a raw binary image
 * starting at the area's start address.
 *
 * Imports are not linked yet (milestone 2, task 7): an object that
 * imports a symbol is an error.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/objfile.h"
#include "ld69/config.h"

typedef struct LinkObject {
    char *name;         /* for messages; owned */
    ObjFile obj;
    uint32_t *seg_addr; /* per object segment: where it is placed */
    size_t *seg_area;   /* per object segment: its memory area */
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
    uint32_t start;     /* its address */
    uint32_t size;      /* in bytes, including gaps for alignment */
} LinkSegment;

/* A memory area's contents. */
typedef struct LinkArea {
    uint8_t *data;      /* the area's `size` bytes */
    uint32_t len;       /* how many to write: `size` with `fill = yes`,
                           otherwise up to the end of its last segment */
} LinkArea;

typedef struct Linker {
    const Config *cfg;
    LinkObject *objs;
    size_t nobjs;
    size_t objs_cap;
    LinkSegment *segs;  /* parallel to cfg->segs */
    LinkArea *areas;    /* parallel to cfg->mems; set by link_run */
} Linker;

void link_init(Linker *l, const Config *cfg);
void link_free(Linker *l);

/* Add an object, taking its contents (*obj is left empty). */
void link_add_object(Linker *l, ObjFile *obj, const char *name);

/* Read an object file and add it; false after reporting an error. */
bool link_read_object(Linker *l, const char *path);

/*
 * Place the segments and fill in the fixups, into Linker.areas. Returns
 * false after reporting every error found.
 */
bool link_run(Linker *l);

/*
 * Write each memory area that has a file to it, after link_run: `output`
 * for the output file (%O). Areas with the same file are written one
 * after another, in the order MEMORY lists them. False after reporting
 * an error.
 */
bool link_write(const Linker *l, const char *output);

#endif
