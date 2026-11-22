#include "common/objfile.h"

/* Names for expression leaves: imports by name, segments as [NAME]. */
typedef struct Namer {
    const ObjFile *obj;
    StrBuf buf;
} Namer;

static const char *leaf_name(void *ctx, const Expr *leaf)
{
    Namer *n = ctx;
    const ObjFile *obj = n->obj;
    sb_clear(&n->buf);
    if (leaf->kind == EXPR_SYMBOL && leaf->sym < obj->nimports)
        sb_append(&n->buf, strpool_str(&obj->pool, obj->imports[leaf->sym].name));
    else if (leaf->kind == EXPR_SEGMENT && leaf->sym < obj->nsegs)
        sb_printf(&n->buf, "[%s]", strpool_str(&obj->pool, obj->segs[leaf->sym].name));
    else
        return NULL;
    return sb_cstr(&n->buf);
}

static const char *addrsize_name(ObjAddrSize size)
{
    return size == OBJ_ADDR_DIRECT ? "direct" : "absolute";
}

/* "  at file:line:col", or nothing for no position. */
static void print_pos(StrBuf *out, const SrcPos *pos)
{
    const char *file = srcfile_name(pos->file);
    if (file)
        sb_printf(out, "  at %s:%lu:%lu", file, (unsigned long)pos->line,
                  (unsigned long)pos->col);
}

/* ", spans [SEG] 0000-0003, ..." (inclusive ranges), or nothing for none. */
static void print_spans(StrBuf *out, const ObjFile *obj, const ObjSpan *spans, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        const ObjSpan *sp = &spans[i];
        const char *seg = sp->seg < obj->nsegs ? strpool_str(&obj->pool, obj->segs[sp->seg].name)
                                               : "?";
        sb_printf(out, "%s[%s] %04lX-%04lX", i == 0 ? ", spans " : ", ", seg,
                  (unsigned long)sp->offset, (unsigned long)(sp->offset + sp->size - 1));
    }
}

/* " LABEL a b c" for a list of line indices, or nothing for none. */
static void print_lines(StrBuf *out, const char *label, const uint32_t *v, size_t n)
{
    if (n == 0)
        return;
    sb_printf(out, " %s", label);
    for (size_t i = 0; i < n; i++)
        sb_printf(out, " %lu", (unsigned long)v[i]);
}

static const char *const scope_kinds[] = { "file", "scope", "proc", "struct", "enum" };
static const char *const sym_kinds[] = { "?", "label", "constant", "import" };

/* The debug information (ca69 -g), each entry by its index. */
static void print_debug_info(StrBuf *out, const ObjFile *obj, Namer *n)
{
    for (size_t i = 0; i < obj->nfile_sizes; i++) {
        const char *file = srcfile_name(obj->file_sizes[i].file);
        sb_printf(out, "file %s: %lu bytes\n", file ? file : "?",
                  (unsigned long)obj->file_sizes[i].size);
    }
    for (size_t i = 0; i < obj->nscopes; i++) {
        const ObjScope *sc = &obj->scopes[i];
        sb_printf(out, "scope %lu", (unsigned long)i);
        if (strpool_len(&obj->pool, sc->name))
            sb_printf(out, " %s", strpool_str(&obj->pool, sc->name));
        sb_printf(out, ": %s", sc->kind <= OBJ_SCOPE_ENUM ? scope_kinds[sc->kind] : "?");
        if (sc->parent)
            sb_printf(out, " in %lu", (unsigned long)(sc->parent - 1));
        sb_printf(out, ", %lu bytes", (unsigned long)sc->size);
        if (sc->sym)
            sb_printf(out, ", symbol %lu", (unsigned long)(sc->sym - 1));
        print_spans(out, obj, sc->spans, sc->nspans);
        sb_appendc(out, '\n');
    }
    for (size_t i = 0; i < obj->nlines; i++) {
        const ObjLine *ln = &obj->lines[i];
        const char *file = srcfile_name(ln->pos.file);
        sb_printf(out, "line %lu: %s:%lu", (unsigned long)i, file ? file : "?",
                  (unsigned long)ln->pos.line);
        if (ln->type == OBJ_LINE_MACRO)
            sb_printf(out, " macro %lu", (unsigned long)ln->count);
        else if (ln->count)
            sb_printf(out, " repeat %lu", (unsigned long)ln->count);
        print_spans(out, obj, ln->spans, ln->nspans);
        sb_appendc(out, '\n');
    }
    for (size_t i = 0; i < obj->nsyms; i++) {
        const ObjSymbol *sym = &obj->syms[i];
        sb_printf(out, "symbol %lu %s: %s %s%s, scope %lu", (unsigned long)i,
                  strpool_str(&obj->pool, sym->name),
                  addrsize_name(sym->addrsize), sym->kind <= OBJ_SYM_IMPORT ? sym_kinds[sym->kind] : "?",
                  sym->exported ? " exported" : "", (unsigned long)sym->scope);
        if (sym->parent)
            sb_printf(out, ", of %lu", (unsigned long)(sym->parent - 1));
        if (sym->size)
            sb_printf(out, ", %lu bytes", (unsigned long)sym->size);
        if (sym->kind == OBJ_SYM_IMPORT) {
            if (sym->import < obj->nimports)
                sb_printf(out, " = %s",
                          strpool_str(&obj->pool, obj->imports[sym->import].name));
        } else if (sym->expr) {
            sb_append(out, " = ");
            expr_print(out, sym->expr, leaf_name, n);
        }
        print_lines(out, "def", sym->lines, sym->ndefs);
        print_lines(out, "ref", sym->lines ? sym->lines + sym->ndefs : NULL, sym->nrefs);
        print_pos(out, &sym->pos);
        sb_appendc(out, '\n');
    }
}

void obj_print(StrBuf *out, const ObjFile *obj)
{
    Namer n = { obj, STRBUF_INIT };
    for (size_t i = 0; i < obj->nsegs; i++) {
        const ObjSegment *s = &obj->segs[i];
        sb_printf(out, "segment %s: %s, align %lu, %lu bytes\n", strpool_str(&obj->pool, s->name),
                  addrsize_name(s->addrsize), (unsigned long)s->align, (unsigned long)s->size);
        uint32_t pos = 0; /* the end of the bytes printed so far */
        for (size_t r = 0; r <= s->nruns; r++) {
            uint32_t start = r < s->nruns ? s->runs[r].offset : s->size;
            if (start > pos)
                sb_printf(out, "  %04lX-%04lX: uninitialized\n", (unsigned long)pos,
                          (unsigned long)(start - 1));
            if (r == s->nruns)
                break;
            uint32_t end = start + s->runs[r].len;
            for (uint32_t off = start; off < end; off += 16) {
                sb_printf(out, "  %04lX:", (unsigned long)off);
                for (uint32_t j = off; j < end && j < off + 16; j++)
                    sb_printf(out, " %02x", s->data[j]);
                sb_appendc(out, '\n');
            }
            pos = end;
        }
        for (size_t j = 0; j < s->nfixups; j++) {
            const ObjFixup *f = &s->fixups[j];
            sb_printf(out, "  fixup %04lX %s = ", (unsigned long)f->offset,
                      obj_fixup_kind_name(f->kind));
            expr_print(out, f->expr, leaf_name, &n);
            print_pos(out, &f->pos);
            sb_appendc(out, '\n');
        }
    }
    for (size_t i = 0; i < obj->nimports; i++) {
        const ObjImport *im = &obj->imports[i];
        sb_printf(out, "import %s: %s", strpool_str(&obj->pool, im->name),
                  addrsize_name(im->addrsize));
        print_pos(out, &im->pos);
        sb_appendc(out, '\n');
    }
    for (size_t i = 0; i < obj->nexports; i++) {
        const ObjExport *ex = &obj->exports[i];
        sb_printf(out, "export %s: %s %s = ", strpool_str(&obj->pool, ex->name),
                  addrsize_name(ex->addrsize),
                  ex->kind == OBJ_EXPORT_LABEL ? "label" : "constant");
        expr_print(out, ex->expr, leaf_name, &n);
        print_pos(out, &ex->pos);
        sb_appendc(out, '\n');
    }
    for (size_t i = 0; i < obj->nasserts; i++) {
        const ObjAssert *as = &obj->asserts[i];
        sb_printf(out, "assert %s: ", as->action == OBJ_ASSERT_WARNING ? "warning" : "error");
        expr_print(out, as->expr, leaf_name, &n);
        if (as->kind == OBJ_ASSERT_PAGE && strpool_len(&obj->pool, as->segment) > 0)
            sb_printf(out, " in the page of %s", strpool_str(&obj->pool, as->segment));
        else if (as->kind == OBJ_ASSERT_PAGE)
            sb_printf(out, " in page $%02X", as->page);
        else if (strpool_len(&obj->pool, as->message) > 0)
            sb_printf(out, " \"%s\"", strpool_str(&obj->pool, as->message));
        print_pos(out, &as->pos);
        sb_appendc(out, '\n');
    }
    print_debug_info(out, obj, &n);
    sb_free(&n.buf);
}
