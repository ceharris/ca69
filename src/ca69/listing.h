#ifndef CA69_LISTING_H
#define CA69_LISTING_H

/*
 * The listing (`ca69 -l file`; docs/PLAN.md, "Milestone 4 outputs").
 * While assembling, the assembler records each line the input stack
 * starts reading (input.h): its text, include depth, whether `.list`
 * shows it, and where its segment's next byte goes. Each statement
 * records the line its bytes are listed with (AsmStmt.line). After
 * layout, each line gets its address, and the listing is written as ca65
 * writes it:
 *
 *     0000r 1    86 01        start:  lda #1
 *
 * the address (`r` if relocatable), the include depth (with a `+` for
 * each level of macro expansion), up to 4 bytes (`rr` for those the
 * linker fills in, `xx` for uninitialized ones), and the line as written.
 * A line with more bytes continues on lines of their own, up to the
 * line's limit. The columns before the line are 24 characters wide, as
 * in ca65, so that tabs in the line line up as they do in the source.
 *
 * With `.pagelength` or --pagelength, the listing is split into pages as
 * ca65 splits it: each page after the first starts with a form feed and
 * the header again, which names the file of the page's last line before
 * it (`Current file`).
 *
 * By default, as in ca65, an expansion's lines aren't listed, and the
 * line that calls the macro shows the expansion's bytes. With
 * --list-expansions, the expansion's lines are listed after the call
 * (with the text of the macro's body) and show their own bytes.
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "ca69/input.h"
#include "common/srcpos.h"
#include "common/strbuf.h"

/* No line: a statement that isn't listed (AsmStmt.line). */
#define LISTING_NONE ((size_t)-1)

/* The default limit on the bytes listed for a line (ca65's). */
#define LISTING_DEFAULT_BYTES 12

/* The lines a page can have (ca65's limits). */
#define LISTING_MIN_PAGE 32
#define LISTING_MAX_PAGE 127

typedef struct ListLine {
    SrcPos pos;       /* its file and line */
    size_t text;      /* its text, in Listing.text */
    size_t len;
    uint32_t depth;   /* include depth (the main file is 1) */
    uint32_t level;   /* levels of macro expansion */
    bool shown;       /* `.list` shows it */
    uint32_t limit;   /* bytes listed at most; 0 for no limit */
    size_t seg;       /* where its segment's next byte went when it was */
    size_t frag;      /* read: segment, fragment and offset into */
    size_t offset;    /* the segment's code */
    uint16_t addr;    /* after asm_assemble: its address */
    bool absolute;    /* after asm_assemble: in an `.org` region */
} ListLine;

/* Where the text of each line of a source file is (for expansions). */
typedef struct ListFile {
    size_t *text;     /* line n's in Listing.text: text[2n-2], length text[2n-1] */
    uint32_t nlines;
    size_t cap;
} ListFile;

typedef struct Listing {
    bool on;          /* a listing is being made (-l) */
    bool expansions;  /* --list-expansions */
    int counter;      /* `.list`: lines are shown while it is above 0 */
    uint32_t limit;   /* `.listbytes`: for lines read from here on */
    uint32_t page_length; /* lines a page, header included; 0 for no
                             pages (the last `.pagelength` decides) */
    ListLine *lines;
    size_t nlines;
    size_t lines_cap;
    StrBuf text;      /* the files' lines */
    ListFile *files;  /* by source file id */
    size_t nfiles;
    size_t target;    /* the line statements are listed with, or LISTING_NONE */
} Listing;

/*
 * Start a listing (`on`), listing expansions if `expansions`, with at
 * most `limit` bytes a line (0 for no limit). Without `on`, `.list` and
 * `.listbytes` are checked but change nothing.
 */
void listing_init(Listing *l, bool on, bool expansions, uint32_t limit);
void listing_free(Listing *l);

/*
 * Record a line the input stack started reading (InputStack.on_line),
 * at include depth `depth` and in `level` macro expansions, while the
 * segment's next byte goes to `seg`, `frag`, `offset`. Statements from
 * here on are listed with it, unless it is a line of an expansion and
 * expansions aren't listed.
 */
void listing_line(Listing *l, const InputLine *in, uint32_t depth, uint32_t level, size_t seg,
                  size_t frag, size_t offset);

/* `.list on` (or `+`): show lines, including this one. */
void listing_enable(Listing *l);

/* `.list off` (or `-`); false if the counter is already 0. */
bool listing_disable(Listing *l);

struct Asm;

/*
 * After a successful asm_assemble: write the listing of `a`, whose main
 * file is called `main_name`, to `path`. False after reporting an error.
 */
bool listing_write(const struct Asm *a, const char *main_name, const char *path);

#endif
