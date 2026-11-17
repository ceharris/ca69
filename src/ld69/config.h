#ifndef LD69_CONFIG_H
#define LD69_CONFIG_H

/*
 * Linker configuration: the ld65 config syntax, with the milestone 2
 * subset of the MEMORY and SEGMENTS sections and the FILES section
 * (docs/PLAN.md, "Linker" and "Milestone 4 outputs").
 *
 *     MEMORY {
 *         ROM: start = $8000, size = $8000, file = %O, fill = yes;
 *     }
 *     FILES {
 *         %O: format = ihex;
 *     }
 *     SEGMENTS {
 *         CODE: load = ROM, type = ro;
 *     }
 *
 * FILES gives the format of a file that MEMORY writes: bin (or binary,
 * the default), srec or ihex. Each file's format may be given once.
 * Section, attribute and keyword names (yes, ro, ...) are matched
 * ignoring case; memory area and segment names are not. Commas between
 * attributes are optional, and `#` starts a comment. A section may appear
 * more than once, and in any order: segments may name memory areas
 * defined later, and FILES may name files before MEMORY does.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/srcpos.h"
#include "common/strpool.h"

/* Where a memory area's bytes are written. */
typedef enum CfgFile {
    CFG_FILE_OUTPUT, /* the output file (-o): `file = %O`, or no `file` */
    CFG_FILE_NAMED,  /* `file = "name"` */
    CFG_FILE_NONE    /* `file = ""`: not written */
} CfgFile;

/* How a file is written. */
typedef enum CfgFormat {
    CFG_FORMAT_BIN,  /* a raw binary image */
    CFG_FORMAT_SREC, /* Motorola S-records (S1, S9) */
    CFG_FORMAT_IHEX  /* Intel HEX (types 00 and 01) */
} CfgFormat;

/* A file's entry in FILES. */
typedef struct CfgFileFormat {
    CfgFile file;      /* CFG_FILE_OUTPUT (%O), or a named file */
    StrId name;        /* the name, if not %O ("" for CFG_FILE_NONE) */
    SrcPos pos;        /* of the file name */
    bool has_format;
    CfgFormat format;
    SrcPos format_pos; /* of `format`, if given */
} CfgFileFormat;

typedef struct CfgMemory {
    StrId name;        /* in Config.pool */
    SrcPos pos;        /* of the name */
    uint32_t start;    /* 0 to $FFFF */
    uint32_t size;     /* start + size is at most $10000 */
    CfgFile file;
    StrId file_name;   /* CFG_FILE_NAMED */
    bool fill;         /* pad the output to `size` */
    uint8_t fillval;   /* default 0 */
    bool writable;     /* type = rw; default ro */
} CfgMemory;

typedef struct CfgSegment {
    StrId name;
    SrcPos pos;
    size_t load;       /* index into Config.mems */
    bool writable;     /* type = rw or bss; default ro */
    bool bss;          /* type = bss: no initialized bytes */
    uint32_t align;    /* a power of two; default 1 */
    bool has_start;
    uint32_t start;    /* has_start: a fixed address, 0 to $FFFF */
    bool optional;     /* not an error if no object has the segment */
    bool define;       /* define __NAME_LOAD__ and __NAME_SIZE__ */
} CfgSegment;

typedef struct Config {
    StrPool pool;      /* names */
    CfgMemory *mems;   /* in the order the config defines them */
    size_t nmems;
    size_t mems_cap;
    CfgSegment *segs;
    size_t nsegs;
    size_t segs_cap;
    CfgFileFormat *files;
    size_t nfiles;
    size_t files_cap;
} Config;

void config_init(Config *cfg);
void config_free(Config *cfg);

/*
 * Parse configuration text into `cfg` (initialized and empty). `name`
 * names the file in error messages. Returns false after reporting every
 * problem found; parsing stops at the first syntax error.
 */
bool config_parse(Config *cfg, const char *name, const char *text, size_t len);

/* Read and parse a file; false after reporting an error. */
bool config_read(Config *cfg, const char *path);

/* The memory area or segment with a name, or -1. */
long config_find_memory(const Config *cfg, const char *name);
long config_find_segment(const Config *cfg, const char *name);

/* The format of the file memory area `m` is written to. */
CfgFormat config_format(const Config *cfg, size_t m);

#endif
