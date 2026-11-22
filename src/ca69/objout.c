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
    Pending *dsyms;     /* with -g: the debug information's symbols */
    size_t ndsyms;
    size_t dsyms_cap;
    bool no_new_imports; /* converting a debug symbol's value: an import the
                            object hasn't got sets `dropped` instead */
    bool dropped;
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
    if (b->import_of[handle] == 0 && b->no_new_imports) {
        b->dropped = true;
        return;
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
        return b->dropped ? expr_const(pos, 0) : expr_symbol(pos, handle);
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

/* ---- Debug information (-g) ---- */

/* The import that `handle` is written as, by name (1 + its index), or 0 if the object hasn't got it. */
static uint32_t import_index(const Builder *b, uint32_t handle)
{
    const SymTab *t = &b->a->syms;
    if (b->import_of[handle])
        return b->import_of[handle];
    for (size_t i = 0; i < b->nimports; i++) {
        if (t->syms[b->imports[i] - 1].name == t->syms[handle - 1].name)
            return (uint32_t)i + 1;
    }
    return 0;
}

/* Whether symbol `h` is one of the debug information's (a variable's earlier values aside). */
static bool debug_symbol(const Builder *b, uint32_t h)
{
    const Symbol *s = &b->a->syms.syms[h - 1];
    if (s->hidden || s->unnamed)
        return false;
    return s->kind == SYM_LABEL || s->kind == SYM_EQUATE ||
           (s->kind == SYM_IMPORT && import_index(b, h) != 0);
}

/*
 * For each symbol, the one it is written as (its handle), or 0: a
 * variable's earlier values are written as its last one.
 */
static uint32_t *debug_reps(const Builder *b)
{
    const SymTab *t = &b->a->syms;
    uint32_t *rep = xcalloc(t->count + 1, sizeof *rep);
    uint32_t *vars = NULL; /* the variables' last values found so far */
    size_t nvars = 0, vars_cap = 0;
    for (uint32_t h = (uint32_t)t->count; h >= 1; h--) {
        const Symbol *s = &t->syms[h - 1];
        if (!debug_symbol(b, h))
            continue;
        rep[h] = h;
        if (!s->variable)
            continue;
        for (size_t i = 0; i < nvars; i++) {
            const Symbol *v = &t->syms[vars[i] - 1];
            if (v->name == s->name && v->owner == s->owner && v->cheap == s->cheap)
                rep[h] = vars[i];
        }
        if (rep[h] == h) {
            vars = xgrow(vars, &vars_cap, nvars + 1, sizeof *vars);
            vars[nvars++] = h;
        }
    }
    free(vars);
    return rep;
}

/* The values of the debug information's symbols, before the segments are numbered. */
static void convert_debug_symbols(Builder *b)
{
    Asm *a = b->a;
    uint32_t *rep = debug_reps(b);
    for (uint32_t h = 1; h <= a->syms.count; h++) {
        if (rep[h] != h)
            continue;
        const Symbol *s = symtab_get(&a->syms, h);
        b->dsyms = xgrow(b->dsyms, &b->dsyms_cap, b->ndsyms + 1, sizeof *b->dsyms);
        Pending *p = &b->dsyms[b->ndsyms++];
        memset(p, 0, sizeof *p);
        p->sym = h;
        p->pos = s->def_pos;
        if (s->kind == SYM_IMPORT)
            continue;
        Expr *leaf = expr_symbol(s->def_pos, h);
        b->no_new_imports = true;
        b->dropped = false;
        p->expr = convert(b, leaf);
        b->no_new_imports = false;
        if (b->dropped) {
            expr_free(p->expr);
            p->expr = NULL;
        }
        expr_free(leaf);
    }
    free(rep);
}

/* A segment's part of a span: from `start` to `end` (not included) in an assembler segment. */
typedef struct SegRange {
    size_t seg;
    size_t start;
    size_t end;
} SegRange;

typedef struct Ranges {
    SegRange *v;
    size_t n;
    size_t cap;
} Ranges;

/* Make `r` cover the `len` bytes of segment `seg` from `offset`. */
static void cover(Ranges *r, size_t seg, size_t offset, size_t len)
{
    for (size_t i = 0; i < r->n; i++) {
        SegRange *x = &r->v[i];
        if (x->seg == seg) {
            if (offset < x->start)
                x->start = offset;
            if (offset + len > x->end)
                x->end = offset + len;
            return;
        }
    }
    r->v = xgrow(r->v, &r->cap, r->n + 1, sizeof *r->v);
    r->v[r->n++] = (SegRange){ seg, offset, offset + len };
}

/* Add the spans of `r` in the object's segments. */
static void add_spans(const Builder *b, const Ranges *r, ObjSpan **spans, size_t *n, size_t *cap)
{
    for (size_t i = 0; i < r->n; i++) {
        const SegRange *x = &r->v[i];
        if (b->seg_of[x->seg])
            obj_add_span(spans, n, cap, b->seg_of[x->seg] - 1, (uint32_t)x->start,
                         (uint32_t)(x->end - x->start));
    }
}

/* The statements from `first` to `end` (not included), in `r`. */
static void cover_stmts(const Asm *a, size_t first, size_t end, Ranges *r)
{
    for (size_t i = first; i < end && i < a->nstmts; i++) {
        if (a->stmts[i].len)
            cover(r, a->stmts[i].seg, a->stmts[i].offset, a->stmts[i].len);
    }
}

static const ObjScopeKind scope_kinds[] = {
    [SCOPE_FILE] = OBJ_SCOPE_FILE,     [SCOPE_PLAIN] = OBJ_SCOPE_PLAIN,
    [SCOPE_PROC] = OBJ_SCOPE_PROC,     [SCOPE_STRUCT] = OBJ_SCOPE_STRUCT,
    [SCOPE_ENUM] = OBJ_SCOPE_ENUM,
};

/* A size symbol's value, 0 if it has none. */
static uint32_t size_value(Asm *a, uint32_t handle)
{
    int32_t v;
    return handle && symtab_value(&a->syms, handle, &v) && v > 0 ? (uint32_t)v : 0;
}

/* A list of the object's lines. */
typedef struct LineList {
    uint32_t *v;
    size_t n;
    size_t cap;
} LineList;

/* Add the lines of activation set `set` to `list`, without repeating any. */
static void add_set_lines(const DbgInfo *d, uint32_t set, const uint32_t *line_of, LineList *list)
{
    for (uint32_t k = 0; k < d->sets[set]; k++) {
        uint32_t line = line_of[d->acts[d->sets[set + 1 + k]]] - 1;
        bool seen = false;
        for (size_t j = 0; j < list->n && !seen; j++)
            seen = list->v[j] == line;
        if (!seen) {
            list->v = xgrow(list->v, &list->cap, list->n + 1, sizeof *list->v);
            list->v[list->n++] = line;
        }
    }
}

/* The debug information, once the segments and imports are numbered. */
static void write_debug_info(Builder *b, ObjFile *obj)
{
    Asm *a = b->a;
    const DbgInfo *d = &a->dbg;
    SymTab *t = &a->syms;

    /* Each activation's bytes, then the lines that have some or that symbols use. */
    Ranges *act = xcalloc(d->nacts ? d->nacts : 1, sizeof *act);
    for (size_t i = 0; i < a->nstmts; i++) {
        const AsmStmt *st = &a->stmts[i];
        if (st->dbg_set == DBG_NONE || st->len == 0)
            continue;
        for (uint32_t k = 0; k < d->sets[st->dbg_set]; k++)
            cover(&act[d->sets[st->dbg_set + 1 + k]], st->seg, st->offset, st->len);
    }
    bool *used = xcalloc(d->nlines ? d->nlines : 1, sizeof *used);
    for (size_t i = 0; i < d->nacts; i++) {
        for (size_t k = 0; k < act[i].n; k++)
            used[d->acts[i]] |= b->seg_of[act[i].v[k].seg] != 0;
    }
    uint32_t *rep = debug_reps(b);
    for (size_t i = 0; i < d->nuses; i++) {
        const Symbol *s = symtab_get(t, d->uses[i].sym);
        uint32_t h = s->kind == SYM_ALIAS ? s->alias : d->uses[i].sym;
        if (!rep[h])
            continue;
        uint32_t set = d->uses[i].set;
        for (uint32_t k = 0; k < d->sets[set]; k++)
            used[d->acts[d->sets[set + 1 + k]]] = true;
    }
    uint32_t *line_of = xcalloc(d->nlines ? d->nlines : 1, sizeof *line_of);
    for (size_t i = 0; i < d->nlines; i++) {
        if (used[i])
            line_of[i] = 1 + (uint32_t)obj_add_line(obj, &d->lines[i].pos,
                                                    d->lines[i].macro ? OBJ_LINE_MACRO
                                                                      : OBJ_LINE_SOURCE,
                                                    d->lines[i].count);
    }
    for (size_t i = 0; i < d->nacts; i++) {
        if (line_of[d->acts[i]]) {
            ObjLine *ln = &obj->lines[line_of[d->acts[i]] - 1];
            add_spans(b, &act[i], &ln->spans, &ln->nspans, &ln->spans_cap);
        }
        free(act[i].v);
    }
    free(act);
    free(used);

    /* The symbols: numbered first, since scopes and cheap locals refer to them. */
    uint32_t *sym_of = xcalloc(t->count + 1, sizeof *sym_of);
    for (size_t i = 0; i < b->ndsyms; i++)
        sym_of[b->dsyms[i].sym] = (uint32_t)i + 1;

    /* The scopes, as the symbol table numbers them. */
    for (uint32_t i = 0; i < t->nscopes; i++) {
        const SymScope *sc = &t->scopes[i];
        const DbgScope *ds = i < d->nscopes ? &d->scopes[i] : NULL;
        uint32_t size = i == 0 ? (uint32_t)a->segs[0].ncode : size_value(a, sc->size);
        uint32_t label = ds && ds->recorded && ds->label ? sym_of[rep[ds->label]] : 0;
        size_t k = obj_add_scope(obj, strpool_str(&a->pool, sc->name), scope_kinds[sc->kind],
                                 i == 0 ? 0 : sc->parent + 1, size, label);
        Ranges r = { NULL, 0, 0 };
        if (i == 0)
            cover_stmts(a, 0, a->nstmts, &r);
        else if (ds && ds->recorded)
            cover_stmts(a, ds->first, ds->end, &r);
        ObjScope *os = &obj->scopes[k];
        add_spans(b, &r, &os->spans, &os->nspans, &os->spans_cap);
        free(r.v);
    }

    /* Each symbol's lines: those defining it, then those referring to it. */
    LineList *lines = xcalloc(2 * (b->ndsyms ? b->ndsyms : 1), sizeof *lines);
    for (size_t i = 0; i < d->nuses; i++) {
        const DbgUse *u = &d->uses[i];
        const Symbol *s = symtab_get(t, u->sym);
        uint32_t h = s->kind == SYM_ALIAS ? s->alias : u->sym;
        if (!rep[h])
            continue;
        size_t k = sym_of[rep[h]] - 1;
        add_set_lines(d, u->set, line_of, &lines[2 * k + !u->def]);
    }

    for (size_t i = 0; i < b->ndsyms; i++) {
        Pending *p = &b->dsyms[i];
        const Symbol *s = symtab_get(t, p->sym);
        ObjSymKind kind = s->kind == SYM_LABEL    ? OBJ_SYM_LABEL
                          : s->kind == SYM_EQUATE ? OBJ_SYM_CONSTANT
                                                  : OBJ_SYM_IMPORT;
        renumber(b, p->expr);
        bool direct = symtab_export_size(t, p->sym) == SYM_SIZE_DIRECT;
        ObjSymbol *os = obj_add_symbol(obj, symtab_name(t, p->sym), kind, addr_size(direct),
                                       p->expr, &p->pos);
        p->expr = NULL;
        os->exported = s->exported;
        os->scope = s->owner;
        os->parent = s->parent && rep[s->parent] ? sym_of[rep[s->parent]] : 0;
        os->size = size_value(a, s->size_sym);
        if (kind == OBJ_SYM_IMPORT)
            os->import = import_index(b, p->sym) - 1;
        const LineList *defs = &lines[2 * i], *refs = &lines[2 * i + 1];
        obj_symbol_lines(os, defs->v, defs->n, refs->v, refs->n);
        free(defs->v);
        free(refs->v);
    }
    free(lines);
    free(sym_of);
    free(rep);
    free(line_of);

    for (size_t i = 0; i < d->nfiles; i++)
        obj_add_file_size(obj, d->files[i].file, d->files[i].size);
}

bool objout_build(Asm *a, ObjFile *obj)
{
    Builder b;
    memset(&b, 0, sizeof b);
    b.a = a;
    b.seg_used = xcalloc(a->nsegs, sizeof *b.seg_used);
    b.seg_of = xcalloc(a->nsegs, sizeof *b.seg_of);
    b.import_of = xcalloc(a->syms.count + 1, sizeof *b.import_of);
    if (a->main_file) /* the file table starts with it */
        obj_add_file(obj, a->main_file);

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

    if (a->opt.debug_info)
        convert_debug_symbols(&b);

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

    if (a->opt.debug_info && !b.failed)
        write_debug_info(&b, obj);
    for (size_t i = 0; i < b.ndsyms; i++)
        expr_free(b.dsyms[i].expr);

    free(b.seg_used);
    free(b.seg_of);
    free(b.import_of);
    free(b.imports);
    free(b.fixups);
    free(b.exports);
    free(b.asserts);
    free(b.dsyms);
    return !b.failed;
}
