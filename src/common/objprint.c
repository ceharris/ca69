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
    for (size_t i = 0; i < obj->nlabels; i++) {
        const ObjLabel *lb = &obj->labels[i];
        sb_printf(out, "label %s = ", strpool_str(&obj->pool, lb->name));
        expr_print(out, lb->expr, leaf_name, &n);
        print_pos(out, &lb->pos);
        sb_appendc(out, '\n');
    }
    sb_free(&n.buf);
}
