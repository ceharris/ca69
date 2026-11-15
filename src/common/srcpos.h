#ifndef CA69_SRCPOS_H
#define CA69_SRCPOS_H

#include <stddef.h>
#include <stdint.h>

/*
 * A position in a source file. Every token, expression, fragment and symbol
 * carries one, so that diagnostics, listings and (later) debug information
 * can refer back to the source.
 *
 * file: index into the source file table; 0 means "no file".
 * line: 1-based; 0 means unknown.
 * col:  1-based; 0 means unknown.
 */
typedef struct SrcPos {
    uint32_t file;
    uint32_t line;
    uint32_t col;
} SrcPos;

#define SRCPOS_NONE ((SrcPos){ 0, 0, 0 })

/*
 * Source file table. Registering the same name twice returns the same id.
 * Ids start at 1.
 */
uint32_t srcfile_add(const char *name);
const char *srcfile_name(uint32_t id); /* NULL for 0 or an unknown id */
size_t srcfile_count(void);
void srcfile_reset(void);

#endif
