/*
 * dbgfile_check DBGFILE MAPFILE: checks that a debug file (ld69
 * --dbgfile) puts each symbol's lines where the map (ld69 -m) puts the
 * symbol. Milestone 9's acceptance: the Mk2 ROM's debug file names its
 * sources' lines at the addresses mk2.map gives.
 *
 *   - Each export in the map's "Exports list by name" is a symbol of the
 *     debug file with the map's value.
 *   - Each label of the debug file is where its source says: a line of
 *     the file that defines it, at or after the line that does (the
 *     label's own line, or the next with bytes, as when a label is on a
 *     line of its own), made bytes starting at the label's address (its
 *     segment's start and the span's start in it). A label after its
 *     segment's last byte is left out.
 *   - Each span is within its segment.
 *
 * Prints nothing and exits 0 if all hold; otherwise prints what doesn't
 * and exits 1.
 */

#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/compiler.h"

#define MAX_IDS 4096

typedef struct Seg { long start, size; } Seg;
typedef struct Span { long seg, start, size; } Span;
typedef struct Line { char spans[256]; long file, line; } Line;
typedef struct Sym {
    char name[64], type[8], defs[256];
    long val, seg;
    bool has_val;
} Sym;

static Seg segs[MAX_IDS];
static Span spans[MAX_IDS * 4];
static Line lines[MAX_IDS * 4];
static Sym syms[MAX_IDS];
static long nsegs, nspans, nlines, nsyms;
static int failures;

/* The value of attribute `key` in a record's text (after its tab), or NULL. */
static const char *attr(const char *rec, const char *key, char *buf, size_t size)
{
    size_t klen = strlen(key);
    for (const char *p = rec; *p; p++) {
        if ((p == rec || p[-1] == ',' || p[-1] == '\t') && strncmp(p, key, klen) == 0 &&
            p[klen] == '=') {
            p += klen + 1;
            size_t n = 0;
            bool quoted = *p == '"';
            if (quoted)
                p++;
            while (*p && *p != '\n' && (quoted ? *p != '"' : *p != ',') && n + 1 < size)
                buf[n++] = *p++;
            buf[n] = '\0';
            return buf;
        }
    }
    return NULL;
}

static long num(const char *rec, const char *key)
{
    char buf[64];
    return attr(rec, key, buf, sizeof buf) ? strtol(buf, NULL, 0) : -1;
}

static void fail(const char *fmt, ...) CA69_PRINTF(1, 2);

static void fail(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    failures++;
}

static bool read_dbgfile(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        printf("can't read %s\n", path);
        return false;
    }
    char rec[1024], buf[256];
    while (fgets(rec, sizeof rec, f)) {
        long id = num(rec, "id");
        if (strncmp(rec, "seg\t", 4) == 0 && id >= 0 && id < MAX_IDS) {
            segs[id] = (Seg){ num(rec, "start"), num(rec, "size") };
            if (id >= nsegs)
                nsegs = id + 1;
        } else if (strncmp(rec, "span\t", 5) == 0 && id >= 0 && id < MAX_IDS * 4) {
            spans[id] = (Span){ num(rec, "seg"), num(rec, "start"), num(rec, "size") };
            if (id >= nspans)
                nspans = id + 1;
        } else if (strncmp(rec, "line\t", 5) == 0 && id >= 0 && id < MAX_IDS * 4) {
            Line *ln = &lines[id];
            if (!attr(rec, "span", ln->spans, sizeof ln->spans))
                ln->spans[0] = '\0';
            ln->file = num(rec, "file");
            ln->line = num(rec, "line");
            if (id >= nlines)
                nlines = id + 1;
        } else if (strncmp(rec, "sym\t", 4) == 0 && id >= 0 && id < MAX_IDS) {
            Sym *s = &syms[id];
            attr(rec, "name", s->name, sizeof s->name);
            attr(rec, "type", s->type, sizeof s->type);
            s->has_val = attr(rec, "val", buf, sizeof buf) != NULL;
            s->val = s->has_val ? strtol(buf, NULL, 0) : 0;
            s->seg = num(rec, "seg");
            if (!attr(rec, "def", s->defs, sizeof s->defs))
                s->defs[0] = '\0';
            if (id >= nsyms)
                nsyms = id + 1;
        }
    }
    fclose(f);
    return true;
}

/* Whether one of the spans in `list` ("3+7") starts at `start` in segment `seg`. */
static bool span_at(const char *list, long seg, long start)
{
    for (const char *p = list; *p;) {
        char *end;
        long id = strtol(p, &end, 10);
        if (end == p)
            break;
        if (id >= 0 && id < nspans && spans[id].seg == seg && spans[id].start == start)
            return true;
        p = *end == '+' ? end + 1 : end;
    }
    return false;
}

static void check_labels(void)
{
    for (long i = 0; i < nspans; i++) {
        const Span *sp = &spans[i];
        if (sp->seg < 0 || sp->seg >= nsegs || sp->start + sp->size > segs[sp->seg].size)
            fail("span %ld isn't within its segment", i);
    }
    long labels = 0;
    for (long i = 0; i < nsyms; i++) {
        const Sym *s = &syms[i];
        if (strcmp(s->type, "lab") != 0 || !s->has_val || s->seg < 0 || s->seg >= nsegs)
            continue;
        long start = s->val - segs[s->seg].start;
        long def = strtol(s->defs, NULL, 10);
        if (start == segs[s->seg].size || s->defs[0] == '\0' || def < 0 || def >= nlines)
            continue;
        bool found = false;
        for (long j = 0; j < nlines && !found; j++)
            found = lines[j].file == lines[def].file && lines[j].line >= lines[def].line &&
                    span_at(lines[j].spans, s->seg, start);
        if (!found)
            fail("label %s ($%04lX): no line from its own made bytes there", s->name, s->val);
        labels++;
    }
    if (labels == 0)
        fail("no labels to check");
}

static void check_map(const char *path)
{
    FILE *f = fopen(path, "r");
    if (!f) {
        fail("can't read %s", path);
        return;
    }
    char text[1024];
    bool in_list = false;
    long exports = 0;
    while (fgets(text, sizeof text, f)) {
        if (strncmp(text, "Exports list by name:", 21) == 0) {
            in_list = true;
            if (!fgets(text, sizeof text, f)) /* the underline */
                break;
            continue;
        }
        if (!in_list)
            continue;
        if (text[0] == '\n' || text[0] == '\r')
            break;
        /* Two to a line: NAME ADDR FLAGS */
        char name[2][64], flags[2][8];
        unsigned long addr[2];
        int n = sscanf(text, "%63s %lx %7s %63s %lx %7s", name[0], &addr[0], flags[0], name[1],
                       &addr[1], flags[1]);
        for (int k = 0; k + 2 < n; k += 3) {
            int j = k / 3;
            exports++;
            bool found = false;
            for (long i = 0; i < nsyms && !found; i++)
                found = syms[i].has_val && strcmp(syms[i].name, name[j]) == 0 &&
                        (unsigned long)syms[i].val == addr[j];
            if (!found)
                fail("export %s ($%04lX): no symbol of the debug file has that value", name[j],
                     addr[j]);
        }
    }
    fclose(f);
    if (exports == 0)
        fail("%s: no exports in the map", path);
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fputs("usage: dbgfile_check DBGFILE MAPFILE\n", stderr);
        return 2;
    }
    if (!read_dbgfile(argv[1]))
        return 1;
    if (nlines == 0 || nsyms == 0)
        fail("%s: no lines or no symbols", argv[1]);
    check_labels();
    check_map(argv[2]);
    return failures ? 1 : 0;
}
