/*
 * The map file (ld69 -m) and the label file (-Ln).
 *
 * The map is in ld65's layout with 4-digit addresses (docs/PLAN.md,
 * "Milestone 4 outputs"):
 *
 *     Modules list       each object's pieces of segments
 *     Segment list       each segment's start, end, size and alignment
 *     Exports list by name, then by value, two to a line
 *     Imports list       each export and the objects that import it
 *
 * Lines have no trailing blanks.
 */

#include <stdlib.h>
#include <string.h>

#include "common/fileio.h"
#include "common/mem.h"
#include "common/srcpos.h"
#include "common/strbuf.h"
#include "ld69/link.h"

static void heading(StrBuf *out, const char *title)
{
    sb_printf(out, "%s\n", title);
    for (size_t i = 0; title[i]; i++)
        sb_appendc(out, '-');
    sb_appendc(out, '\n');
}

/* Each object, and its pieces of segments in the order the object has them. */
static void modules(StrBuf *out, const Linker *l, bool verbose)
{
    heading(out, "Modules list:");
    for (size_t i = 0; i < l->nobjs; i++) {
        const LinkObject *o = &l->objs[i];
        sb_printf(out, "%s:\n", o->name);
        for (size_t j = 0; j < o->obj.nsegs; j++) {
            const ObjSegment *sg = &o->obj.segs[j];
            if (sg->size == 0 && !verbose)
                continue;
            const char *name = strpool_str(&o->obj.pool, sg->name);
            long s = config_find_segment(l->cfg, name);
            uint32_t offset = o->seg_addr[j] - l->segs[s].start;
            sb_printf(out, "    %-17s Offs=%04X  Size=%04X  Align=%05X  Fill=%04X\n", name,
                      (unsigned)offset, (unsigned)sg->size, (unsigned)sg->align,
                      (unsigned)o->seg_fill[j]);
        }
    }
    sb_append(out, "\n\n");
}

/* The alignment of segment `s`: its own, or its largest piece's. */
static uint32_t segment_align(const Linker *l, size_t s)
{
    uint32_t align = l->cfg->segs[s].align;
    const LinkSegment *ls = &l->segs[s];
    for (size_t i = 0; i < ls->npieces; i++) {
        uint32_t a = l->objs[ls->pieces[i].obj].obj.segs[ls->pieces[i].seg].align;
        if (a > align)
            align = a;
    }
    return align;
}

/* The segments, in address order. */
static void segments(StrBuf *out, const Linker *l, bool verbose)
{
    heading(out, "Segment list:");
    sb_append(out, "Name                 Start   End  Size  Align\n");
    sb_append(out, "---------------------------------------------\n");
    size_t n = l->cfg->nsegs;
    size_t *order = xcalloc(n ? n : 1, sizeof *order);
    size_t count = 0;
    for (size_t s = 0; s < n; s++) {
        if (l->segs[s].size == 0 && !verbose)
            continue;
        /* Insertion sort: stable, so segments at one address stay in the configuration's order. */
        size_t k = count++;
        while (k > 0 && l->segs[order[k - 1]].start > l->segs[s].start) {
            order[k] = order[k - 1];
            k--;
        }
        order[k] = s;
    }
    for (size_t k = 0; k < count; k++) {
        const LinkSegment *ls = &l->segs[order[k]];
        uint32_t end = ls->size ? ls->start + ls->size - 1 : ls->start;
        sb_printf(out, "%-20s  %04X  %04X  %04X  %05X\n",
                  strpool_str(&l->cfg->pool, l->cfg->segs[order[k]].name), (unsigned)ls->start,
                  (unsigned)end, (unsigned)ls->size, (unsigned)segment_align(l, order[k]));
    }
    free(order);
    sb_append(out, "\n\n");
}

/* A symbol in the lists. */
typedef struct MapSym {
    const char *name;
    uint32_t value;
    size_t sym;
} MapSym;

static int by_name(const void *a, const void *b)
{
    const MapSym *x = a, *y = b;
    return strcmp(x->name, y->name);
}

static int by_value(const void *a, const void *b)
{
    const MapSym *x = a, *y = b;
    if (x->value != y->value)
        return x->value < y->value ? -1 : 1;
    return strcmp(x->name, y->name);
}

/* The symbols listed: those an import names, or with `verbose`, all of them. */
static MapSym *listed_symbols(const Linker *l, bool verbose, size_t *count)
{
    MapSym *syms = xcalloc(l->nsyms ? l->nsyms : 1, sizeof *syms);
    size_t n = 0;
    for (size_t s = 0; s < l->nsyms; s++) {
        const LinkSymbol *sym = &l->syms[s];
        if (!sym->referenced && !verbose)
            continue;
        syms[n].name = strpool_str(&l->names, sym->name);
        syms[n].value = (uint32_t)sym->value;
        syms[n].sym = s;
        n++;
    }
    *count = n;
    return syms;
}

/*
 * Exports two to a line: name, value and flags (R if something imports it,
 * L for a label or E for a constant, A for absolute or D for direct).
 */
static void exports(StrBuf *out, const Linker *l, const char *title, const MapSym *syms,
                    size_t n)
{
    heading(out, title);
    for (size_t k = 0; k < n; k++) {
        const LinkSymbol *sym = &l->syms[syms[k].sym];
        sb_printf(out, "%-25s %04X %c%c%c", syms[k].name, (unsigned)syms[k].value,
                  sym->referenced ? 'R' : ' ', sym->label ? 'L' : 'E',
                  sym->addrsize == OBJ_ADDR_DIRECT ? 'D' : 'A');
        sb_append(out, k % 2 == 0 && k + 1 < n ? "    " : "\n");
    }
    sb_append(out, "\n\n\n");
}

/* Each listed export, with where it comes from and each import of it. */
static void imports(StrBuf *out, const Linker *l, const MapSym *syms, size_t n)
{
    heading(out, "Imports list:");
    for (size_t k = 0; k < n; k++) {
        const LinkSymbol *sym = &l->syms[syms[k].sym];
        sb_printf(out, "%s (%s):\n", syms[k].name,
                  sym->obj == LINK_CONFIG ? "[linker generated]" : l->objs[sym->obj].name);
        for (size_t i = 0; i < l->nobjs; i++) {
            const LinkObject *o = &l->objs[i];
            for (size_t j = 0; j < o->obj.nimports; j++) {
                if (o->import_sym[j] != syms[k].sym)
                    continue;
                const SrcPos *pos = &o->obj.imports[j].pos;
                const char *file = srcfile_name(pos->file);
                sb_printf(out, "    %-25s %s:%lu\n", o->name, file ? file : "?",
                          (unsigned long)pos->line);
            }
        }
    }
    sb_appendc(out, '\n');
}

bool link_write_map(const Linker *l, const char *path, bool verbose)
{
    StrBuf out = STRBUF_INIT;
    modules(&out, l, verbose);
    segments(&out, l, verbose);
    size_t n;
    MapSym *syms = listed_symbols(l, verbose, &n);
    qsort(syms, n, sizeof *syms, by_name);
    exports(&out, l, "Exports list by name:", syms, n);
    MapSym *by_val = xcalloc(n ? n : 1, sizeof *by_val);
    memcpy(by_val, syms, n * sizeof *syms);
    qsort(by_val, n, sizeof *by_val, by_value);
    exports(&out, l, "Exports list by value:", by_val, n);
    imports(&out, l, syms, n);
    free(by_val);
    free(syms);
    bool ok = write_file(path, sb_cstr(&out), out.len);
    sb_free(&out);
    return ok;
}

/*
 * A label file line: NAME=0xVALUE, the value with at least 4 hex digits;
 * or in VICE's format, al 00VALUE .NAME with at least 6, and the name
 * without its scopes.
 */
static void label_line(StrBuf *out, LabelFormat format, const char *name, int32_t value)
{
    if (format == LABELS_VICE) {
        for (const char *p; (p = strstr(name, "::"));)
            name = p + 2;
        sb_printf(out, "al %06X .%s\n", (unsigned)(uint32_t)value, name);
    } else {
        sb_printf(out, "%s=0x%04X\n", name, (unsigned)(uint32_t)value);
    }
}

/* Append the names of scope `scope` and those it is in, each with "::" (anonymous ones left out). */
static void append_scopes(StrBuf *sb, const ObjFile *obj, uint32_t scope)
{
    if (scope == 0 || scope >= obj->nscopes)
        return;
    const ObjScope *sc = &obj->scopes[scope];
    append_scopes(sb, obj, sc->parent - 1); /* a scope is in one before it */
    if (strpool_len(&obj->pool, sc->name))
        sb_printf(sb, "%s::", strpool_str(&obj->pool, sc->name));
}

bool link_write_labels(Linker *l, const char *path, LabelFormat format)
{
    StrBuf out = STRBUF_INIT, name = STRBUF_INIT;
    bool ok = true;
    for (size_t s = 0; s < l->nsyms; s++)
        label_line(&out, format, strpool_str(&l->names, l->syms[s].name), l->syms[s].value);
    for (size_t i = 0; i < l->nobjs; i++) {
        const ObjFile *obj = &l->objs[i].obj;
        for (size_t j = 0; j < obj->nsyms; j++) {
            const ObjSymbol *sym = &obj->syms[j];
            if (sym->kind != OBJ_SYM_LABEL || sym->exported || !sym->expr)
                continue; /* the exports are listed already */
            int32_t v;
            if (link_eval(l, i, sym->expr, &v) != EVAL_OK) {
                ok = false;
                continue;
            }
            sb_clear(&name);
            append_scopes(&name, obj, sym->scope);
            sb_append(&name, strpool_str(&obj->pool, sym->name));
            label_line(&out, format, sb_cstr(&name), v);
        }
    }
    ok = ok && write_file(path, sb_cstr(&out), out.len);
    sb_free(&out);
    sb_free(&name);
    return ok;
}
