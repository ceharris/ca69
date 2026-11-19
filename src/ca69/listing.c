#include "ca69/listing.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ca69/asm.h"
#include "common/fileio.h"
#include "common/mem.h"
#include "version.h"

void listing_init(Listing *l, bool on, bool expansions, uint32_t limit)
{
    memset(l, 0, sizeof *l);
    l->on = on;
    l->expansions = expansions;
    l->counter = on ? 1 : 0;
    l->limit = limit;
    sb_init(&l->text);
    l->target = LISTING_NONE;
}

void listing_free(Listing *l)
{
    for (size_t i = 0; i < l->nfiles; i++)
        free(l->files[i].text);
    free(l->files);
    free(l->lines);
    sb_free(&l->text);
    memset(l, 0, sizeof *l);
    l->target = LISTING_NONE;
}

/* Keep the text of a file's line, for the expansions of macros defined on it. */
static void keep_text(Listing *l, const InputLine *in, size_t *text)
{
    uint32_t id = in->pos.file;
    if (id >= l->nfiles) {
        size_t cap = l->nfiles;
        l->files = xgrow(l->files, &cap, (size_t)id + 1, sizeof *l->files);
        memset(l->files + l->nfiles, 0, (cap - l->nfiles) * sizeof *l->files);
        l->nfiles = cap;
    }
    ListFile *f = &l->files[id];
    *text = l->text.len;
    sb_appendn(&l->text, in->text, in->len);
    /* A file read again (included twice) has the same lines; a translated
       source's own lines (tr69's) have none in the original. */
    if (in->pos.line <= f->nlines)
        return;
    f->text = xgrow(f->text, &f->cap, (size_t)in->pos.line * 2, sizeof *f->text);
    f->text[2 * in->pos.line - 2] = *text;
    f->text[2 * in->pos.line - 1] = in->len;
    f->nlines = in->pos.line;
}

void listing_line(Listing *l, const InputLine *in, uint32_t depth, uint32_t level, size_t seg,
                  size_t frag, size_t offset)
{
    if (!l->on)
        return;
    size_t text = 0, len = 0;
    if (in->text) {
        keep_text(l, in, &text);
        len = in->len;
    } else if (in->pos.file < l->nfiles && in->pos.line <= l->files[in->pos.file].nlines) {
        const ListFile *f = &l->files[in->pos.file];
        text = f->text[2 * in->pos.line - 2];
        len = f->text[2 * in->pos.line - 1];
    }
    if (level > 0 && !l->expansions)
        return;
    l->lines = xgrow(l->lines, &l->lines_cap, l->nlines + 1, sizeof *l->lines);
    ListLine *line = &l->lines[l->nlines];
    memset(line, 0, sizeof *line);
    line->pos = in->pos;
    line->text = text;
    line->len = len;
    line->depth = depth;
    line->level = level;
    line->shown = l->counter > 0;
    line->limit = l->limit;
    line->seg = seg;
    line->frag = frag;
    line->offset = offset;
    l->target = l->nlines++;
}

void listing_enable(Listing *l)
{
    if (!l->on)
        return;
    /* As in ca65, the line that turns the listing on is listed. */
    if (l->counter++ == 0 && l->target != LISTING_NONE)
        l->lines[l->target].shown = true;
}

bool listing_disable(Listing *l)
{
    if (!l->on)
        return true;
    if (l->counter == 0)
        return false;
    l->counter--;
    return true;
}

/* ---- Writing ---- */

/* A byte as listed: two hex digits, "rr" or "xx". */
typedef struct ListByte {
    char s[3];
} ListByte;

/* Append the bytes of statement `st` to `*bytes`, until there are `max` (0: no limit). */
static void stmt_bytes(const Asm *a, const AsmStmt *st, uint32_t max, ListByte **bytes,
                       size_t *n, size_t *cap)
{
    const AsmSegment *sg = &a->segs[st->seg];
    for (size_t j = 0; j < st->len && (max == 0 || *n < max); j++) {
        size_t at = st->offset + j;
        *bytes = xgrow(*bytes, cap, *n + 1, sizeof **bytes);
        ListByte *b = &(*bytes)[(*n)++];
        if (asm_linked_byte(a, st->seg, at))
            memcpy(b->s, "rr", 3);
        else if (!asm_initialized_byte(a, st->seg, at))
            memcpy(b->s, "xx", 3);
        else
            snprintf(b->s, sizeof b->s, "%02X", (unsigned)sg->code[at]);
    }
}

/* The listing being written, and where its page is. */
typedef struct Writer {
    StrBuf out;
    const char *main_name;
    uint32_t page_length; /* 0 for no pages */
    uint32_t rows;        /* written on this page, the header's included */
    uint32_t file;        /* the file of the last line written */
} Writer;

/* The header at the top of each page, naming the file being listed. */
static void put_header(Writer *w, const char *file)
{
    sb_printf(&w->out, "ca69 V%s\nMain file   : %s\nCurrent file: %s\n\n",
              CA69_VERSION_STRING, w->main_name, file);
    w->rows = 4;
}

/*
 * One line of the listing: the address, the depth and `nbytes` bytes, then
 * `text` (may be empty). Trailing blanks of the columns aren't written.
 * A full page is followed by a new one, as in ca65, once there is another
 * line to write on it.
 */
static void put_row(Writer *w, const ListLine *line, uint16_t addr, const ListByte *bytes,
                    size_t nbytes, const char *text, size_t len)
{
    if (w->page_length && w->rows >= w->page_length) {
        const char *file = srcfile_name(w->file);
        sb_appendc(&w->out, '\f');
        put_header(w, file ? file : w->main_name);
    }
    w->rows++;
    w->file = line->pos.file;
    StrBuf *out = &w->out;
    size_t start = out->len;
    char depth[32];
    size_t d = 0;
    d += (size_t)snprintf(depth, sizeof depth, "%lu", (unsigned long)line->depth);
    for (uint32_t i = 0; i < line->level && d + 1 < sizeof depth; i++)
        depth[d++] = '+';
    depth[d] = '\0';
    sb_printf(out, "%04X%c %-4s ", (unsigned)addr, line->absolute ? ' ' : 'r', depth);
    for (size_t i = 0; i < 4; i++) {
        if (i < nbytes)
            sb_printf(out, "%s ", bytes[i].s);
        else
            sb_append(out, "   ");
    }
    sb_appendc(out, ' ');
    if (len) {
        sb_appendn(out, text, len);
    } else {
        while (out->len > start && sb_cstr(out)[out->len - 1] == ' ')
            out->len--;
    }
    sb_appendc(out, '\n');
}

bool listing_write(const Asm *a, const char *main_name, const char *path)
{
    const Listing *l = &a->list;
    Writer w = { STRBUF_INIT, main_name, l->page_length, 0, 0 };
    put_header(&w, main_name);

    ListByte *bytes = NULL;
    size_t bytes_cap = 0;
    size_t st = 0;
    for (size_t i = 0; i < l->nlines; i++) {
        const ListLine *line = &l->lines[i];
        size_t n = 0;
        for (; st < a->nstmts && (a->stmts[st].line <= i || a->stmts[st].line == LISTING_NONE);
             st++) {
            if (a->stmts[st].line == i && line->shown)
                stmt_bytes(a, &a->stmts[st], line->limit, &bytes, &n, &bytes_cap);
        }
        if (!line->shown)
            continue;
        const char *text = sb_cstr(&l->text) + line->text;
        put_row(&w, line, line->addr, bytes, n < 4 ? n : 4, text, line->len);
        for (size_t k = 4; k < n; k += 4) {
            size_t row = n - k < 4 ? n - k : 4;
            put_row(&w, line, (uint16_t)(line->addr + k), bytes + k, row, "", 0);
        }
    }
    free(bytes);
    bool ok = write_file(path, sb_cstr(&w.out), w.out.len);
    sb_free(&w.out);
    return ok;
}
