#include "ca69/objout.h"

#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/mem.h"

/* A fixup, export, assertion or label waiting for the segments and imports to be numbered. */
typedef struct Pending {
    size_t seg;        /* fixups: the assembler's segment */
    uint32_t offset;
    ObjFixupKind kind;
    uint32_t sym;      /* exports and labels: the symbol */
    SrcPos pos;
    Expr *expr;        /* leaves: assembler segment indices and symbol handles */
} Pending;

typedef struct Builder {
    Asm *a;
    bool failed;
    bool *seg_used;     /* per assembler segment: an expression refers to it */
    uint32_t *seg_of;   /* assembler segment -> 1 + object segment, or 0 */
    uint32_t *import_of; /* symbol handle -> 1 + import index, or 0 */
    uint32_t *imports;  /* symbol handles, in order of first use */
    size_t nimports;
    size_t imports_cap;
    Pending *fixups;
    size_t nfixups;
    size_t fixups_cap;
    Pending *exports;
    size_t nexports;
    size_t exports_cap;
    Pending *asserts;   /* `sym` is the index into Asm.asserts */
    size_t nasserts;
    size_t asserts_cap;
    Pending *labels;    /* with -g */
    size_t nlabels;
    size_t labels_cap;
} Builder;

/* Number the imported symbol `handle`, if it isn't numbered yet. */
static void add_import(Builder *b, uint32_t handle)
{
    Asm *a = b->a;
    if (b->import_of[handle] == 0) {
        /* Imports are by name: the same name imported in two scopes is one. */
        StrId name = symtab_get(&a->syms, handle)->name;
        for (size_t i = 0; i < b->nimports && b->import_of[handle] == 0; i++) {
            if (symtab_get(&a->syms, b->imports[i])->name == name)
                b->import_of[handle] = (uint32_t)i + 1;
        }
    }
    if (b->import_of[handle] == 0) {
        b->imports = xgrow(b->imports, &b->imports_cap, b->nimports + 1, sizeof *b->imports);
        b->imports[b->nimports++] = handle;
        b->import_of[handle] = (uint32_t)b->nimports;
    }
}

/* A leaf for a link-time base: an imported symbol or a segment's start. */
static Expr *base_leaf(Builder *b, uint32_t handle, SrcPos pos)
{
    Asm *a = b->a;
    if (symtab_get(&a->syms, handle)->kind == SYM_IMPORT) {
        add_import(b, handle);
        return expr_symbol(pos, handle);
    }
    for (size_t i = 0; i < a->nsegs; i++) {
        if (a->segs[i].base == handle) {
            b->seg_used[i] = true;
            return expr_segment(pos, (uint32_t)i);
        }
    }
    diag_error(&pos, "internal error: link-time value with an unknown base");
    b->failed = true;
    return expr_const(pos, 0);
}

/* A tree for a linear form: its terms, then the constant. */
static Expr *from_linear(Builder *b, const ExprValue *v, SrcPos pos)
{
    Expr *e = NULL;
    for (int i = 0; i < v->nterms; i++) {
        Expr *t = base_leaf(b, v->terms[i].base, pos);
        int32_t c = v->terms[i].coef;
        if (e && c == -1) {
            e = expr_binary(pos, OP_SUB, e, t);
            continue;
        }
        if (c == -1)
            t = expr_unary(pos, OP_NEG, t);
        else if (c != 1)
            t = expr_binary(pos, OP_MUL, t, expr_const(pos, c));
        e = e ? expr_binary(pos, OP_ADD, e, t) : t;
    }
    if (!e)
        return expr_const(pos, v->value);
    if (v->value < 0 && v->value != INT32_MIN)
        return expr_binary(pos, OP_SUB, e, expr_const(pos, -v->value));
    if (v->value != 0)
        return expr_binary(pos, OP_ADD, e, expr_const(pos, v->value));
    return e;
}

/*
 * The tree to write for an assembler expression: its linear form if it
 * has one, and otherwise the same operators with converted operands (an
 * `=` constant's expression in its place).
 */
static Expr *convert(Builder *b, const Expr *e)
{
    ExprEnv env = symtab_env(&b->a->syms);
    ExprValue v;
    if (expr_eval_value(e, &env, false, &v) == EVAL_OK)
        return from_linear(b, &v, e->pos);
    switch (e->kind) {
    case EXPR_SYMBOL: {
        const Symbol *s = symtab_get(&b->a->syms, e->sym);
        if (s->kind == SYM_ALIAS)
            s = symtab_get(&b->a->syms, s->alias);
        if (s->kind == SYM_EQUATE && s->expr)
            return convert(b, s->expr);
        break;
    }
    case EXPR_UNARY:
        return expr_unary(e->pos, e->op, convert(b, e->left));
    case EXPR_BINARY: {
        Expr *left = convert(b, e->left);
        return expr_binary(e->pos, e->op, left, convert(b, e->right));
    }
    default:
        break;
    }
    diag_error(&e->pos, "internal error: expression can't be written to the object file");
    b->failed = true;
    return expr_const(e->pos, 0);
}

/* The object fixup kind for an operand size; *relative for REL8/REL16. */
static bool fixup_kind(OperandSize size, ObjFixupKind *kind, bool *relative)
{
    *relative = false;
    switch (size) {
    case OSIZE_BYTE: *kind = OBJ_FIX_BYTE; return true;
    case OSIZE_SBYTE: *kind = OBJ_FIX_SBYTE; return true;
    case OSIZE_WORD: *kind = OBJ_FIX_WORD; return true;
    case OSIZE_LONG: *kind = OBJ_FIX_LONG; return true;
    case OSIZE_OFFSET5: *kind = OBJ_FIX_OFFSET5; return true;
    case OSIZE_DIRECT:
    case OSIZE_DIRECT_PAGE: *kind = OBJ_FIX_DIRECT; return true;
    case OSIZE_REL8: *kind = OBJ_FIX_SBYTE; *relative = true; return true;
    case OSIZE_REL16: *kind = OBJ_FIX_WRAP16; *relative = true; return true;
    case OSIZE_NONE: break;
    }
    return false;
}

static void add_fixup(Builder *b, size_t seg, const Fixup *f)
{
    const AsmSegment *sg = &b->a->segs[seg];
    ObjFixupKind kind;
    bool relative;
    if (!fixup_kind(f->size, &kind, &relative)) {
        diag_error(&f->pos, "internal error: operand can't be written to the object file");
        b->failed = true;
        return;
    }
    Expr *x;
    if (relative) {
        /* target - (segment + offset of the next byte), or in an .org region, its address */
        SrcPos pos = f->pos;
        uint32_t width = obj_fixup_width(kind);
        Expr *here = f->absolute ? expr_const(pos, (int32_t)(f->addr + width))
                                 : expr_binary(pos, OP_ADD, expr_symbol(pos, sg->base),
                                               expr_const(pos, (int32_t)(f->offset + width)));
        Expr *d = expr_binary(pos, OP_SUB, expr_copy(f->expr), here);
        x = convert(b, d);
        expr_free(d);
        if (kind == OBJ_FIX_SBYTE) {
            /* The offset wraps around 64K, as in the assembler: ((d + $8000) & $FFFF) - $8000. */
            x = expr_binary(pos, OP_ADD, x, expr_const(pos, 0x8000));
            x = expr_binary(pos, OP_BITAND, x, expr_const(pos, 0xFFFF));
            x = expr_binary(pos, OP_SUB, x, expr_const(pos, 0x8000));
        }
    } else {
        x = convert(b, f->expr);
    }
    b->fixups = xgrow(b->fixups, &b->fixups_cap, b->nfixups + 1, sizeof *b->fixups);
    Pending *p = &b->fixups[b->nfixups++];
    memset(p, 0, sizeof *p);
    p->seg = seg;
    p->offset = (uint32_t)f->offset;
    p->kind = kind;
    p->pos = f->pos;
    p->expr = x;
}

/* Add the symbol `handle` to `*list`, with its value. */
static void add_symbol(Builder *b, uint32_t handle, Pending **list, size_t *n, size_t *cap)
{
    const Symbol *s = symtab_get(&b->a->syms, handle);
    Expr *leaf = expr_symbol(s->def_pos, handle);
    *list = xgrow(*list, cap, *n + 1, sizeof **list);
    Pending *p = &(*list)[(*n)++];
    memset(p, 0, sizeof *p);
    p->sym = handle;
    p->pos = s->def_pos;
    p->expr = convert(b, leaf);
    expr_free(leaf);
}

static ObjAddrSize addr_size(bool direct)
{
    return direct ? OBJ_ADDR_DIRECT : OBJ_ADDR_ABSOLUTE;
}

/* Number the leaves as the object does. */
static void renumber(const Builder *b, Expr *e)
{
    if (!e)
        return;
    if (e->kind == EXPR_SYMBOL)
        e->sym = b->import_of[e->sym] - 1;
    else if (e->kind == EXPR_SEGMENT)
        e->sym = b->seg_of[e->sym] - 1;
    renumber(b, e->left);
    renumber(b, e->right);
}

bool objout_build(Asm *a, ObjFile *obj)
{
    Builder b;
    memset(&b, 0, sizeof b);
    b.a = a;
    b.seg_used = xcalloc(a->nsegs, sizeof *b.seg_used);
    b.seg_of = xcalloc(a->nsegs, sizeof *b.seg_of);
    b.import_of = xcalloc(a->syms.count + 1, sizeof *b.import_of);

    for (size_t i = 0; i < a->nsegs; i++) {
        const AsmSegment *sg = &a->segs[i];
        for (size_t j = 0; j < sg->nfixups; j++) {
            if (sg->fixups[j].link)
                add_fixup(&b, i, &sg->fixups[j]);
        }
    }
    for (uint32_t h = 1; h <= a->syms.count; h++) {
        const Symbol *s = symtab_get(&a->syms, h);
        if (s->exported)
            add_symbol(&b, h, &b.exports, &b.nexports, &b.exports_cap);
        else if (a->opt.debug_info && s->kind == SYM_LABEL && !s->unnamed &&
                 !s->hidden)
            add_symbol(&b, h, &b.labels, &b.nlabels, &b.labels_cap);
    }
    for (size_t i = 0; i < a->nasserts; i++) {
        const AsmAssert *as = &a->asserts[i];
        if (!as->link)
            continue;
        b.asserts = xgrow(b.asserts, &b.asserts_cap, b.nasserts + 1, sizeof *b.asserts);
        Pending *p = &b.asserts[b.nasserts++];
        memset(p, 0, sizeof *p);
        p->sym = (uint32_t)i;
        p->pos = as->pos;
        p->expr = convert(&b, as->expr);
    }

    /* Imports by .forceimport, whether used or not, after those used. */
    for (uint32_t h = 1; h <= a->syms.count; h++) {
        const Symbol *s = symtab_get(&a->syms, h);
        if (s->kind == SYM_IMPORT && s->forced)
            add_import(&b, h);
    }

    /* Segments with bytes or references, then imports, then the rest. */
    for (size_t i = 0; i < a->nsegs && !b.failed; i++) {
        const AsmSegment *sg = &a->segs[i];
        if (sg->ncode == 0 && !b.seg_used[i])
            continue;
        size_t seg = obj_add_segment(obj, strpool_str(&a->pool, sg->name), addr_size(sg->direct),
                                     sg->align, NULL, (uint32_t)sg->ncode);
        for (size_t j = 0; j < sg->nruns; j++)
            obj_add_run(obj, seg, (uint32_t)sg->runs[j].offset, sg->code + sg->runs[j].offset,
                        (uint32_t)sg->runs[j].len);
        b.seg_of[i] = 1 + (uint32_t)seg;
    }
    for (size_t i = 0; i < b.nimports && !b.failed; i++) {
        const Symbol *s = symtab_get(&a->syms, b.imports[i]);
        obj_add_import(obj, strpool_str(&a->pool, s->name), addr_size(s->size == SYM_SIZE_DIRECT),
                       &s->def_pos);
    }
    for (size_t i = 0; i < b.nfixups; i++) {
        Pending *p = &b.fixups[i];
        if (b.failed) {
            expr_free(p->expr);
            continue;
        }
        renumber(&b, p->expr);
        obj_add_fixup(obj, b.seg_of[p->seg] - 1, p->offset, p->kind, p->expr, &p->pos);
    }
    for (size_t i = 0; i < b.nexports; i++) {
        Pending *p = &b.exports[i];
        if (b.failed) {
            expr_free(p->expr);
            continue;
        }
        renumber(&b, p->expr);
        bool direct = symtab_export_size(&a->syms, p->sym) == SYM_SIZE_DIRECT;
        ObjExportKind kind = symtab_get(&a->syms, p->sym)->kind == SYM_LABEL
                                 ? OBJ_EXPORT_LABEL : OBJ_EXPORT_CONSTANT;
        obj_add_export(obj, symtab_name(&a->syms, p->sym), addr_size(direct), kind, p->expr,
                       &p->pos);
    }

    for (size_t i = 0; i < b.nasserts; i++) {
        Pending *p = &b.asserts[i];
        if (b.failed) {
            expr_free(p->expr);
            continue;
        }
        renumber(&b, p->expr);
        const AsmAssert *as = &a->asserts[p->sym];
        if (as->page_check)
            obj_add_page_assert(obj, p->expr, as->has_seg ? strpool_str(&a->pool, as->seg) : "",
                                as->page, &p->pos);
        else
            obj_add_assert(obj, as->warning ? OBJ_ASSERT_WARNING : OBJ_ASSERT_ERROR, p->expr,
                           as->has_message ? strpool_str(&a->pool, as->message) : "", &p->pos);
    }

    for (size_t i = 0; i < b.nlabels; i++) {
        Pending *p = &b.labels[i];
        if (b.failed) {
            expr_free(p->expr);
            continue;
        }
        renumber(&b, p->expr);
        obj_add_label(obj, symtab_qualified_name(&a->syms, p->sym), p->expr, &p->pos);
    }

    free(b.seg_used);
    free(b.seg_of);
    free(b.import_of);
    free(b.imports);
    free(b.fixups);
    free(b.exports);
    free(b.asserts);
    free(b.labels);
    return !b.failed;
}
