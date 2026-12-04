#include "ca69/blocks.h"

#include <stdint.h>
#include <stdlib.h>

#include "common/diag.h"
#include "common/mem.h"
#include "common/strpool.h"

/* A block's length, reserved space included (its segment once laid out). */
static uint32_t block_len(const AsmSegment *sg)
{
    return (uint32_t)sg->ncode;
}

void blocks_check(Asm *a)
{
    for (size_t j = 0; j < a->nsegs; j++) {
        const AsmSegment *later = &a->segs[j];
        uint32_t lstart = later->org, lend = lstart + block_len(later);
        if (!later->block || lend == lstart)
            continue;
        for (size_t i = 0; i < j; i++) {
            const AsmSegment *sg = &a->segs[i];
            uint32_t start = sg->org, end = start + block_len(sg);
            if (!sg->block || end == start || end <= lstart || lend <= start)
                continue;
            diag_error(&later->pos, "block $%04lX-$%04lX overlaps block $%04lX-$%04lX",
                       (unsigned long)lstart, (unsigned long)(lend - 1), (unsigned long)start,
                       (unsigned long)(end - 1));
            diag_note(&sg->pos, "block $%04lX-$%04lX starts here", (unsigned long)start,
                      (unsigned long)(end - 1));
            break;
        }
    }
}

/* qsort: blocks by address. */
static int by_address(const void *x, const void *y)
{
    const AsmSegment *const *p = x, *const *q = y;
    return ((*p)->org > (*q)->org) - ((*p)->org < (*q)->org);
}

void blocks_config(const Asm *a, const char *source, const char *format, unsigned fill,
                   StrBuf *out)
{
    const AsmSegment **blocks = xcalloc(a->nsegs + 1, sizeof *blocks);
    size_t n = 0;
    for (size_t i = 0; i < a->nsegs; i++) {
        if (a->segs[i].block && block_len(&a->segs[i]) > 0)
            blocks[n++] = &a->segs[i];
    }
    qsort(blocks, n, sizeof *blocks, by_address);
    uint32_t start = n ? blocks[0]->org : 0;

    sb_printf(out,
              "# Linker configuration for the blocks of %s,\n"
              "# written by ca69 -A: each block placed at the address of its .org.\n",
              source);
    sb_printf(out,
              "MEMORY {\n"
              "    MAIN: start = $%04lX, size = $%04lX, file = %%O, fillval = $%02X;\n"
              "}\n",
              (unsigned long)start, (unsigned long)(0x10000 - start), fill);
    sb_append(out, "SEGMENTS {\n");
    for (size_t i = 0; i < n; i++)
        sb_printf(out, "    %s: load = MAIN, type = rw, start = $%04X;\n",
                  strpool_str(&a->pool, blocks[i]->name), (unsigned)blocks[i]->org);
    sb_printf(out,
              "}\n"
              "FILES {\n"
              "    %%O: format = %s;\n"
              "}\n",
              format);
    free(blocks);
}
