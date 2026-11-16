#ifndef LD69_CONFIG_H
#define LD69_CONFIG_H

/*
 * Linker configuration: the ld65 config syntax, with the milestone 2
 * subset of the MEMORY and SEGMENTS sections (docs/PLAN.md, "Linker").
 *
 *     MEMORY {
 *         ROM: start = $8000, size = $8000, file = %O, fill = yes;
 *     }
 *     SEGMENTS {
 *         CODE: load = ROM, type = ro;
 *     }
 *
 * Section, attribute and keyword names (yes, ro, ...) are matched
 * ignoring case; memory area and segment names are not. Commas between
 * attributes are optional, and `#` starts a comment. A section may appear
 * more than once, and segments may name memory areas defined later.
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

#endif
