#ifndef LD69_CONFIG_H
#define LD69_CONFIG_H

/*
 * Linker configuration: the ld65 config syntax, with the milestone 2
 * subset of the MEMORY and SEGMENTS sections, the FILES section, and the
 * SYMBOLS and FEATURES sections (docs/PLAN.md, "Linker", "Milestone 4
 * outputs" and "Linker features and debug information (milestone 9)").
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
 * A segment runs where it loads unless `run = AREA` says where it runs:
 * its bytes are then in its load area, at its load address, and its
 * labels have addresses in its run area (code copies it there). `start`,
 * `offset` (from the run area's start) and `align` give its run address,
 * `align_load` its load address. Its `fillval` fills the space inside it
 * (`.res` space and the padding between its pieces); by default, its
 * load area's.
 *
 * FILES gives the format of a file that MEMORY writes: bin (or binary,
 * the default), srec, ihex or flex. Each file's format may be given once.
 * Section, attribute and keyword names (yes, ro, ...) are matched
 * ignoring case; memory area and segment names are not. Commas between
 * attributes are optional, and `#` starts a comment. A section may appear
 * more than once, and in any order: segments may name memory areas
 * defined later, and FILES may name files before MEMORY does.
 *
 *     SYMBOLS {
 *         __STACKSIZE__: type = weak, value = $200;
 *         top: type = export, value = $8000 - __STACKSIZE__;
 *         main: type = import;
 *     }
 *     FEATURES {
 *         STARTADDRESS: default = $1000;
 *     }
 *
 * Numeric values are expressions, as in ld65: numbers, symbol names and
 * %S, with + - * /, unary + and -, and parentheses. %S is the start
 * address where it is read: -S's, else that of a STARTADDRESS earlier in
 * the file, else $200 (as in ld65). A value without names is computed
 * when the file is read; one that names a symbol (the leaves of its
 * expression are names in Config.pool) is kept (Config.pending) until the
 * linker knows the symbols' values (config_resolve). SYMBOLS defines symbols with `type = export` or
 * `weak` (defined unless something else defines the name), or imports
 * them with `type = import`; `addrsize = direct` or `absolute` (`abs`)
 * gives a symbol's address size. ld69 -D adds symbols too
 * (config_define).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "common/expr.h"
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
    CFG_FORMAT_IHEX, /* Intel HEX (types 00 and 01) */
    CFG_FORMAT_FLEX  /* a FLEX binary (records $02 and $16) */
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
    bool define;       /* define __NAME_START__, __NAME_SIZE__, __NAME_LAST__
                          and __NAME_FILEOFFS__ */
} CfgMemory;

typedef struct CfgSegment {
    StrId name;
    SrcPos pos;
    size_t load;       /* index into Config.mems: where its bytes are */
    size_t run;        /* index into Config.mems: where it runs (`run`, else `load`) */
    bool writable;     /* type = rw or bss, or no type (as in ld65, where
                          only `type = ro` makes a segment read-only); the
                          debug file says which */
    bool bss;          /* type = bss: no initialized bytes */
    uint32_t align;    /* a power of two, for its run address; default 1 */
    uint32_t align_load; /* a power of two, for its load address if it runs
                            elsewhere; default 1 */
    bool has_start;
    uint32_t start;    /* has_start: a fixed run address, 0 to $FFFF */
    bool has_offset;
    uint32_t offset;   /* has_offset: a fixed run address, from its run area's start */
    bool has_fillval;
    uint8_t fillval;   /* has_fillval: for the space inside it (else its load area's) */
    bool optional;     /* not an error if no object has the segment */
    bool define;       /* define __NAME_LOAD__, __NAME_RUN__ and __NAME_SIZE__ */
} CfgSegment;

/* %S without -S or STARTADDRESS, as in ld65. */
#define CFG_DEFAULT_START_ADDRESS 0x200

typedef enum CfgSymKind {
    CFG_SYM_EXPORT,    /* type = export */
    CFG_SYM_IMPORT,    /* type = import */
    CFG_SYM_WEAK,      /* type = weak: unless something else defines it */
    CFG_SYM_DEFINE     /* ld69 -D */
} CfgSymKind;

/* A symbol of SYMBOLS, or one defined with -D. */
typedef struct CfgSymbol {
    StrId name;
    SrcPos pos;        /* of the name (none for -D) */
    CfgSymKind kind;
    bool direct;       /* addrsize = direct */
    Expr *value;       /* not for an import; owned */
} CfgSymbol;

/* A memory area's or segment's value that names symbols, not yet computed. */
typedef struct CfgPending {
    bool segment;      /* a segment's (else a memory area's) */
    size_t index;      /* into Config.segs or Config.mems */
    int attr;          /* which attribute (private to config.c) */
    Expr *expr;        /* owned */
    SrcPos pos;        /* of the value */
} CfgPending;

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
    CfgSymbol *syms;   /* -D's, then SYMBOLS's, in order */
    size_t nsyms;
    size_t syms_cap;
    CfgPending *pending;
    size_t npending;
    size_t pending_cap;
    uint32_t start_address; /* %S, as far as the file has been read */
    bool start_address_set; /* by -S (config_set_start_address) */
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

/* Define a symbol (ld69 -D), before the file is parsed. */
void config_define(Config *cfg, const char *name, int32_t value);

/* Set %S (ld69 -S), before the file is parsed; it overrides STARTADDRESS. */
void config_set_start_address(Config *cfg, uint32_t address);

/* What config_resolve's lookup finds for a name. */
typedef enum CfgLookup {
    CFG_LOOKUP_OK,           /* *value is set */
    CFG_LOOKUP_UNDEFINED,    /* nothing defines it */
    CFG_LOOKUP_NOT_CONSTANT, /* it depends on where segments are placed */
    CFG_LOOKUP_ERROR         /* an error has been reported */
} CfgLookup;

typedef CfgLookup (*CfgLookupFn)(void *ctx, const char *name, int32_t *value);

/*
 * Evaluate a configuration expression (a SYMBOLS value), finding each
 * name's value with `lookup`. A name that nothing
 * defines is reported at its position; one that isn't constant is
 * reported too if `what` names the value ("start of memory area 'RAM'"),
 * and is otherwise CFG_LOOKUP_NOT_CONSTANT without a message.
 */
CfgLookup config_eval(const Config *cfg, const Expr *e, CfgLookupFn lookup, void *ctx,
                      const char *what, int32_t *value);

/*
 * Compute the pending values, finding each name's value with `lookup`,
 * and check them as the parser checks numbers. Returns false after
 * reporting every problem.
 */
bool config_resolve(Config *cfg, CfgLookupFn lookup, void *ctx);

/* The memory area or segment with a name, or -1. */
long config_find_memory(const Config *cfg, const char *name);
long config_find_segment(const Config *cfg, const char *name);

/* The format of the file memory area `m` is written to. */
CfgFormat config_format(const Config *cfg, size_t m);

#endif
