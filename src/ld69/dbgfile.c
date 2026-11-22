/*
 * The debug file (ld69 --dbgfile): cc65's text format, version 2.0, as
 * ld65 writes it (its dbgfile.c; docs/PLAN.md, "Linker features and debug
 * information (milestone 9)"):
 *
 *     version  major=2,minor=0
 *     info     the number of records of each kind
 *     file     each source file: its name, size, modification time (0
 *              here) and the modules that read it
 *     lib      each library that members are linked from
 *     line     each line of each module: its file and line number, the
 *              spans of bytes it made; a macro's lines type=2, and
 *              count=, the nesting of expansions or `.repeat`s
 *     mod      each module (object): its name, main file and library
 *     seg      each segment: its (run) address, size, address size,
 *              type (ro or rw), and its output file and offset there
 *     span     bytes of a segment: from `start` in it, `size` of them
 *     scope    each scope of each module: its name, kind, size, parent,
 *              the symbol naming it (a .proc's label) and its spans
 *     sym      each symbol of each module: its address size, size, scope
 *              (or for a cheap local, the symbol it belongs to), the
 *              lines defining it and referring to it, and its value and
 *              segment, or for an import, the symbol it imports
 *
 * Records of a kind are numbered from 0, the modules' in the order they
 * were linked. A module's lines, spans, scopes and symbols come from its
 * debug information (ca69 -g); without it, a module has files only. Each
 * module's spans are its lines' and scopes' spans, each once (as ca65
 * merges them), in order of segment, start and size. Files are told
 * apart by name and size, as ld65 tells them apart by name, size and
 * modification time. Segments are those of the objects, in the order
 * the objects first have them (as ld65 lists them).
 *
 * Unlike ld65: no `csym` records (ca69 has no `.dbg`), no `type` records
 * (cc65's types of data spans), modification times 0, and address sizes
 * `direct` and `absolute`, as everywhere in ca69 (docs/PLAN.md has these
 * decisions). A value is written as 32 bits (`val=0xFFFFFFFE` for -2).
 */

#include <stdlib.h>
#include <string.h>

#include "common/fileio.h"
#include "common/mem.h"
#include "common/srcpos.h"
#include "common/strbuf.h"
#include "ld69/link.h"

/* A file record: a source file, by name (srcfile id) and size. */
typedef struct DFile {
    uint32_t file;
    uint32_t size;
    size_t *mods;      /* the modules that read it */
    size_t nmods;
    size_t mods_cap;
} DFile;

/* A span record, before it is numbered. */
typedef struct DSpan {
    uint32_t seg;      /* the segment's record */
    uint32_t start;    /* in the segment */
    uint32_t size;
} DSpan;

/* What is worked out for each module. */
typedef struct DMod {
    size_t *file_of;   /* per entry of obj.files: its file record */
    size_t *seg_of;    /* per object segment: the segment's record */
    DSpan *spans;      /* its spans, sorted, each once */
    size_t nspans;
    uint32_t *exp_sym; /* per export: 1 + the symbol that is it, or 0 */
    size_t span_base;  /* the ids of its first span, scope, symbol and line */
    size_t scope_base;
    size_t sym_base;
    size_t line_base;
} DMod;

typedef struct DbgFile {
    Linker *l;
    const char *output;
    DFile *files;
    size_t nfiles;
    size_t files_cap;
    size_t *segs;      /* the segments' records: indices into cfg->segs */
    size_t nsegs;
    long *seg_rec;     /* per cfg segment: its record, or -1 */
    DMod *mods;
    bool ok;
} DbgFile;

static const char *addrsize_name(ObjAddrSize size)
{
    return size == OBJ_ADDR_DIRECT ? "direct" : "absolute";
}

/* The size an object records for a file, or 0 if it doesn't (without -g). */
static uint32_t file_size(const ObjFile *obj, uint32_t file)
{
    for (size_t i = 0; i < obj->nfile_sizes; i++) {
        if (obj->file_sizes[i].file == file)
            return obj->file_sizes[i].size;
    }
    return 0;
}

/* The file record for `file` as module `mod` read it, made if new. */
static size_t add_file(DbgFile *d, size_t mod, uint32_t file)
{
    uint32_t size = file_size(&d->l->objs[mod].obj, file);
    size_t i = 0;
    while (i < d->nfiles && (d->files[i].file != file || d->files[i].size != size))
        i++;
    if (i == d->nfiles) {
        d->files = xgrow(d->files, &d->files_cap, d->nfiles + 1, sizeof *d->files);
        memset(&d->files[d->nfiles], 0, sizeof *d->files);
        d->files[d->nfiles].file = file;
        d->files[d->nfiles].size = size;
        d->nfiles++;
    }
    DFile *f = &d->files[i];
    if (f->nmods == 0 || f->mods[f->nmods - 1] != mod) {
        f->mods = xgrow(f->mods, &f->mods_cap, f->nmods + 1, sizeof *f->mods);
        f->mods[f->nmods++] = mod;
    }
    return i;
}

/* The file record of a module's file (one of obj.files). */
static size_t file_of(const DbgFile *d, size_t mod, uint32_t file)
{
    const ObjFile *obj = &d->l->objs[mod].obj;
    for (size_t i = 0; i < obj->nfiles; i++) {
        if (obj->files[i] == file)
            return d->mods[mod].file_of[i];
    }
    return 0; /* a decoded object's positions are all in its file table */
}

static int span_cmp(const void *pa, const void *pb)
{
    const DSpan *a = pa, *b = pb;
    if (a->seg != b->seg)
        return a->seg < b->seg ? -1 : 1;
    if (a->start != b->start)
        return a->start < b->start ? -1 : 1;
    if (a->size != b->size)
        return a->size < b->size ? -1 : 1;
    return 0;
}

/* A span of module `mod`'s object, as a span record (before numbering). */
static DSpan to_span(const DbgFile *d, size_t mod, const ObjSpan *sp)
{
    const LinkObject *o = &d->l->objs[mod];
    size_t rec = d->mods[mod].seg_of[sp->seg];
    const LinkSegment *ls = &d->l->segs[d->segs[rec]];
    return (DSpan){ (uint32_t)rec, o->seg_addr[sp->seg] - ls->start + sp->offset, sp->size };
}

static void collect_spans(DbgFile *d, size_t mod, const ObjSpan *spans, size_t n, DSpan **out,
                          size_t *nout, size_t *cap)
{
    for (size_t i = 0; i < n; i++) {
        *out = xgrow(*out, cap, *nout + 1, sizeof **out);
        (*out)[(*nout)++] = to_span(d, mod, &spans[i]);
    }
}

/* The modules' spans: each module's lines' and scopes', sorted, each once. */
static void number_spans(DbgFile *d, size_t mod)
{
    const ObjFile *obj = &d->l->objs[mod].obj;
    DMod *m = &d->mods[mod];
    size_t cap = 0;
    for (size_t i = 0; i < obj->nlines; i++)
        collect_spans(d, mod, obj->lines[i].spans, obj->lines[i].nspans, &m->spans, &m->nspans,
                      &cap);
    for (size_t i = 0; i < obj->nscopes; i++)
        collect_spans(d, mod, obj->scopes[i].spans, obj->scopes[i].nspans, &m->spans,
                      &m->nspans, &cap);
    if (m->nspans == 0)
        return;
    qsort(m->spans, m->nspans, sizeof *m->spans, span_cmp);
    size_t n = 1;
    for (size_t i = 1; i < m->nspans; i++) {
        if (span_cmp(&m->spans[i], &m->spans[n - 1]) != 0)
            m->spans[n++] = m->spans[i];
    }
    m->nspans = n;
}

/* Append ",span=a+b..." for a list of a module's spans (nothing for none). */
static void put_spans(StrBuf *out, const DbgFile *d, size_t mod, const ObjSpan *spans, size_t n)
{
    const DMod *m = &d->mods[mod];
    for (size_t i = 0; i < n; i++) {
        DSpan key = to_span(d, mod, &spans[i]);
        const DSpan *found = bsearch(&key, m->spans, m->nspans, sizeof *m->spans, span_cmp);
        if (found) /* always: number_spans has them all */
            sb_printf(out, i ? "+%lu" : ",span=%lu",
                      (unsigned long)(m->span_base + (size_t)(found - m->spans)));
    }
}

/* Append ",def=a+b..." (`what`) for a list of a module's lines (nothing for none). */
static void put_lines(StrBuf *out, const DMod *m, const char *what, const uint32_t *lines,
                      size_t n)
{
    for (size_t i = 0; i < n; i++) {
        if (i == 0)
            sb_printf(out, ",%s=%lu", what, (unsigned long)(m->line_base + lines[i]));
        else
            sb_printf(out, "+%lu", (unsigned long)(m->line_base + lines[i]));
    }
}

/* Work out each module's file records, segments, and the symbols that are its exports. */
static void prepare(DbgFile *d)
{
    Linker *l = d->l;
    d->seg_rec = xmalloc((l->cfg->nsegs ? l->cfg->nsegs : 1) * sizeof *d->seg_rec);
    for (size_t s = 0; s < l->cfg->nsegs; s++)
        d->seg_rec[s] = -1;
    d->segs = xcalloc(l->cfg->nsegs ? l->cfg->nsegs : 1, sizeof *d->segs);
    d->mods = xcalloc(l->nobjs ? l->nobjs : 1, sizeof *d->mods);
    size_t spans = 0, scopes = 0, syms = 0, lines = 0;
    for (size_t i = 0; i < l->nobjs; i++) {
        const ObjFile *obj = &l->objs[i].obj;
        DMod *m = &d->mods[i];
        m->file_of = xcalloc(obj->nfiles ? obj->nfiles : 1, sizeof *m->file_of);
        for (size_t f = 0; f < obj->nfiles; f++)
            m->file_of[f] = add_file(d, i, obj->files[f]);
        m->seg_of = xcalloc(obj->nsegs ? obj->nsegs : 1, sizeof *m->seg_of);
        for (size_t j = 0; j < obj->nsegs; j++) {
            /* link_run has checked that the configuration has it */
            long s = config_find_segment(l->cfg, strpool_str(&obj->pool, obj->segs[j].name));
            if (d->seg_rec[s] < 0) {
                d->seg_rec[s] = (long)d->nsegs;
                d->segs[d->nsegs++] = (size_t)s;
            }
            m->seg_of[j] = (size_t)d->seg_rec[s];
        }
        /* Exports and symbols are named in the same pool. */
        size_t nnames = strpool_count(&obj->pool);
        uint32_t *by_name = xcalloc(nnames ? nnames : 1, sizeof *by_name);
        for (size_t j = 0; j < obj->nsyms; j++) {
            const ObjSymbol *sym = &obj->syms[j];
            if (sym->exported && sym->kind != OBJ_SYM_IMPORT && sym->name < nnames)
                by_name[sym->name] = (uint32_t)j + 1;
        }
        m->exp_sym = xcalloc(obj->nexports ? obj->nexports : 1, sizeof *m->exp_sym);
        for (size_t e = 0; e < obj->nexports; e++) {
            if (obj->exports[e].name < nnames)
                m->exp_sym[e] = by_name[obj->exports[e].name];
        }
        free(by_name);
        m->scope_base = scopes;
        m->sym_base = syms;
        m->line_base = lines;
        scopes += obj->nscopes;
        syms += obj->nsyms;
        lines += obj->nlines;
    }
    /* Spans once every module's segments have records. */
    for (size_t i = 0; i < l->nobjs; i++) {
        number_spans(d, i);
        d->mods[i].span_base = spans;
        spans += d->mods[i].nspans;
    }
}

/* What ld65's GetSegExprVal finds: the one segment an expression's value is in. */
typedef struct SegFind {
    long seg;          /* its record, or -1 */
    bool complex;      /* more than one, or an operation other than + and - */
} SegFind;

static void find_segment(const DbgFile *d, size_t mod, const Expr *e, int depth, SegFind *f)
{
    const Linker *l = d->l;
    if (f->complex || depth > OBJ_MAX_EXPR_DEPTH) {
        f->complex = true;
        return;
    }
    const LinkObject *o = &l->objs[mod];
    switch (e->kind) {
    case EXPR_CONST:
        break;
    case EXPR_SEGMENT:
        if (f->seg >= 0 || e->sym >= o->obj.nsegs)
            f->complex = true;
        else
            f->seg = (long)d->mods[mod].seg_of[e->sym];
        break;
    case EXPR_SYMBOL: {
        if (e->sym >= o->obj.nimports) {
            f->complex = true;
            break;
        }
        const LinkSymbol *s = &l->syms[o->import_sym[e->sym]];
        if (s->obj != LINK_CONFIG) {
            find_segment(d, s->obj, l->objs[s->obj].obj.exports[s->exp].expr, depth + 1, f);
        } else if (s->gen == LGEN_SEG_LOAD || s->gen == LGEN_SEG_RUN ||
                   s->gen == LGEN_MEM_START || s->gen == LGEN_MEM_LAST) {
            f->complex = true; /* addresses in memory areas, as in ld65 */
        }
        break;
    }
    case EXPR_BINARY:
        if (e->op == OP_ADD || e->op == OP_SUB) {
            find_segment(d, mod, e->left, depth + 1, f);
            find_segment(d, mod, e->right, depth + 1, f);
        } else {
            f->complex = true;
        }
        break;
    default:
        f->complex = true;
        break;
    }
}

static void put_files(StrBuf *out, const DbgFile *d)
{
    for (size_t i = 0; i < d->nfiles; i++) {
        const DFile *f = &d->files[i];
        sb_printf(out, "file\tid=%lu,name=\"%s\",size=%lu,mtime=0x00000000,mod=", (unsigned long)i,
                  srcfile_name(f->file), (unsigned long)f->size);
        for (size_t j = 0; j < f->nmods; j++)
            sb_printf(out, j ? "+%lu" : "%lu", (unsigned long)f->mods[j]);
        sb_appendc(out, '\n');
    }
}

static void put_lines_of(StrBuf *out, const DbgFile *d, size_t mod)
{
    const ObjFile *obj = &d->l->objs[mod].obj;
    const DMod *m = &d->mods[mod];
    for (size_t i = 0; i < obj->nlines; i++) {
        const ObjLine *ln = &obj->lines[i];
        sb_printf(out, "line\tid=%lu,file=%lu,line=%lu", (unsigned long)(m->line_base + i),
                  (unsigned long)file_of(d, mod, ln->pos.file), (unsigned long)ln->pos.line);
        if (ln->type != OBJ_LINE_SOURCE)
            sb_printf(out, ",type=%u", (unsigned)ln->type);
        if (ln->count)
            sb_printf(out, ",count=%lu", (unsigned long)ln->count);
        put_spans(out, d, mod, ln->spans, ln->nspans);
        sb_appendc(out, '\n');
    }
}

static void put_segments(StrBuf *out, const DbgFile *d)
{
    const Linker *l = d->l;
    for (size_t i = 0; i < d->nsegs; i++) {
        size_t s = d->segs[i];
        const CfgSegment *cs = &l->cfg->segs[s];
        const LinkSegment *ls = &l->segs[s];
        sb_printf(out, "seg\tid=%lu,name=\"%s\",start=0x%06lX,size=0x%04lX,addrsize=%s,type=%s",
                  (unsigned long)i, strpool_str(&l->cfg->pool, cs->name),
                  (unsigned long)ls->start, (unsigned long)ls->size, addrsize_name(ls->addrsize),
                  cs->writable ? "rw" : "ro");
        /* Its bytes' place in the file its load area is written to (none for bss). */
        const char *file = cs->bss ? NULL : link_area_file(l, cs->load, d->output);
        if (file) {
            uint32_t offset =
                link_area_offset(l, cs->load) + ls->load - l->cfg->mems[cs->load].start;
            sb_printf(out, ",oname=\"%s\",ooffs=%lu", file, (unsigned long)offset);
        }
        sb_appendc(out, '\n');
    }
}

static void put_spans_of(StrBuf *out, const DbgFile *d, size_t mod)
{
    const DMod *m = &d->mods[mod];
    for (size_t i = 0; i < m->nspans; i++) {
        const DSpan *sp = &m->spans[i];
        sb_printf(out, "span\tid=%lu,seg=%lu,start=%lu,size=%lu", (unsigned long)(m->span_base + i),
                  (unsigned long)sp->seg, (unsigned long)sp->start, (unsigned long)sp->size);
        sb_appendc(out, '\n');
    }
}

static void put_scopes_of(StrBuf *out, const DbgFile *d, size_t mod)
{
    const ObjFile *obj = &d->l->objs[mod].obj;
    const DMod *m = &d->mods[mod];
    unsigned anon = 0;
    for (size_t i = 0; i < obj->nscopes; i++) {
        const ObjScope *sc = &obj->scopes[i];
        sb_printf(out, "scope\tid=%lu,name=\"", (unsigned long)(m->scope_base + i));
        if (strpool_len(&obj->pool, sc->name) > 0)
            sb_append(out, strpool_str(&obj->pool, sc->name));
        else if (sc->kind == OBJ_SCOPE_PLAIN || sc->kind == OBJ_SCOPE_PROC)
            /* as ca65 names an anonymous scope, counting them in each module */
            sb_printf(out, "$anon-%s-%04X", sc->kind == OBJ_SCOPE_PROC ? "PROC" : "SCOPE", ++anon);
        sb_printf(out, "\",mod=%lu", (unsigned long)mod);
        switch (sc->kind) {
        case OBJ_SCOPE_FILE: break;
        case OBJ_SCOPE_PLAIN:
        case OBJ_SCOPE_PROC: sb_append(out, ",type=scope"); break;
        case OBJ_SCOPE_STRUCT: sb_append(out, ",type=struct"); break;
        case OBJ_SCOPE_ENUM: sb_append(out, ",type=enum"); break;
        }
        if (sc->size)
            sb_printf(out, ",size=%lu", (unsigned long)sc->size);
        if (sc->parent)
            sb_printf(out, ",parent=%lu", (unsigned long)(m->scope_base + sc->parent - 1));
        if (sc->sym)
            sb_printf(out, ",sym=%lu", (unsigned long)(m->sym_base + sc->sym - 1));
        put_spans(out, d, mod, sc->spans, sc->nspans);
        sb_appendc(out, '\n');
    }
}

static void put_symbols_of(StrBuf *out, DbgFile *d, size_t mod)
{
    Linker *l = d->l;
    const ObjFile *obj = &l->objs[mod].obj;
    const DMod *m = &d->mods[mod];
    for (size_t i = 0; i < obj->nsyms; i++) {
        const ObjSymbol *sym = &obj->syms[i];
        sb_printf(out, "sym\tid=%lu,name=\"%s\",addrsize=%s", (unsigned long)(m->sym_base + i),
                  strpool_str(&obj->pool, sym->name), addrsize_name(sym->addrsize));
        if (sym->size)
            sb_printf(out, ",size=%lu", (unsigned long)sym->size);
        if (sym->parent)
            sb_printf(out, ",parent=%lu", (unsigned long)(m->sym_base + sym->parent - 1));
        else
            sb_printf(out, ",scope=%lu", (unsigned long)(m->scope_base + sym->scope));
        put_lines(out, m, "def", sym->lines, sym->ndefs);
        put_lines(out, m, "ref", sym->lines ? sym->lines + sym->ndefs : NULL, sym->nrefs);
        if (sym->kind == OBJ_SYM_IMPORT) {
            sb_append(out, ",type=imp");
            /* The symbol it imports, if a module with debug information exports it. */
            const LinkSymbol *s = &l->syms[l->objs[mod].import_sym[sym->import]];
            const DMod *em = s->obj != LINK_CONFIG ? &d->mods[s->obj] : NULL;
            if (em && em->exp_sym[s->exp])
                sb_printf(out, ",exp=%lu", (unsigned long)(em->sym_base + em->exp_sym[s->exp] - 1));
        } else {
            int32_t v;
            if (!sym->expr) {
                /* its value names an import the object hasn't got: none written */
            } else if (link_eval(l, mod, sym->expr, &v) == EVAL_OK) {
                sb_printf(out, ",val=0x%lX", (unsigned long)(uint32_t)v);
                SegFind f = { -1, false };
                find_segment(d, mod, sym->expr, 0, &f);
                if (!f.complex && f.seg >= 0)
                    sb_printf(out, ",seg=%ld", f.seg);
            } else {
                d->ok = false; /* reported */
            }
            sb_append(out, sym->kind == OBJ_SYM_LABEL ? ",type=lab" : ",type=equ");
        }
        sb_appendc(out, '\n');
    }
}

bool link_write_dbgfile(Linker *l, const char *path, const char *output)
{
    DbgFile d;
    memset(&d, 0, sizeof d);
    d.l = l;
    d.output = output;
    d.ok = true;
    prepare(&d);

    size_t nlines = 0, nscopes = 0, nsyms = 0, nspans = 0;
    for (size_t i = 0; i < l->nobjs; i++) {
        nlines += l->objs[i].obj.nlines;
        nscopes += l->objs[i].obj.nscopes;
        nsyms += l->objs[i].obj.nsyms;
        nspans += d.mods[i].nspans;
    }
    StrBuf out = STRBUF_INIT;
    sb_append(&out, "version\tmajor=2,minor=0\n");
    sb_printf(&out,
              "info\tcsym=0,file=%lu,lib=%lu,line=%lu,mod=%lu,scope=%lu,seg=%lu,span=%lu,"
              "sym=%lu,type=0\n",
              (unsigned long)d.nfiles, (unsigned long)l->nlibs, (unsigned long)nlines,
              (unsigned long)l->nobjs, (unsigned long)nscopes, (unsigned long)d.nsegs,
              (unsigned long)nspans, (unsigned long)nsyms);
    put_files(&out, &d);
    for (size_t i = 0; i < l->nlibs; i++)
        sb_printf(&out, "lib\tid=%lu,name=\"%s\"\n", (unsigned long)i, l->libs[i]);
    for (size_t i = 0; i < l->nobjs; i++)
        put_lines_of(&out, &d, i);
    for (size_t i = 0; i < l->nobjs; i++) {
        const LinkObject *o = &l->objs[i];
        sb_printf(&out, "mod\tid=%lu,name=\"%s\"", (unsigned long)i, o->module);
        if (o->obj.nfiles) /* its main file */
            sb_printf(&out, ",file=%lu", (unsigned long)d.mods[i].file_of[0]);
        if (o->lib)
            sb_printf(&out, ",lib=%lu", (unsigned long)(o->lib - 1));
        sb_appendc(&out, '\n');
    }
    put_segments(&out, &d);
    for (size_t i = 0; i < l->nobjs; i++)
        put_spans_of(&out, &d, i);
    for (size_t i = 0; i < l->nobjs; i++)
        put_scopes_of(&out, &d, i);
    for (size_t i = 0; i < l->nobjs; i++)
        put_symbols_of(&out, &d, i);

    bool ok = d.ok && write_file(path, sb_cstr(&out), out.len);
    sb_free(&out);
    for (size_t i = 0; i < d.nfiles; i++)
        free(d.files[i].mods);
    free(d.files);
    for (size_t i = 0; i < l->nobjs; i++) {
        free(d.mods[i].file_of);
        free(d.mods[i].seg_of);
        free(d.mods[i].spans);
        free(d.mods[i].exp_sym);
    }
    free(d.mods);
    free(d.segs);
    free(d.seg_rec);
    return ok;
}
