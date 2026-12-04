#ifndef CA69_BLOCKS_H
#define CA69_BLOCKS_H

/*
 * Blocks (-A): with AsmOptions.org_blocks, each `.org` starts a segment
 * of its own (asm.h), which the linker places at its address. This
 * checks them once they are laid out, and writes the linker
 * configuration that places them.
 */

#include "ca69/asm.h"
#include "common/strbuf.h"

/*
 * Report each block that overlaps one before it in the source, at its
 * `.org`, with a note at the other. Reserved space counts.
 */
void blocks_check(Asm *a);

/*
 * Append to `out` the linker configuration of the blocks of `a`, after a
 * successful assembly of `source`: one memory area, MAIN, from the lowest
 * block's address to $FFFF, written to %O as `format` (bin, srec or
 * ihex) with `fill` (0 to $FF) between blocks, and each block's segment
 * in it at its address. Empty blocks are left out.
 */
void blocks_config(const Asm *a, const char *source, const char *format, unsigned fill,
                   StrBuf *out);

#endif
