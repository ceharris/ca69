#include "ca69/symtab.h"

#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/mem.h"

void symtab_init(SymTab *t, StrPool *pool)
{
    memset(t, 0, sizeof *t);
    t->pool = pool;
}

void symtab_free(SymTab *t)
{
    for (size_t i = 0; i < t->count; i++)
        expr_free(t->syms[i].expr);
    free(t->syms);
    free(t->by_name);
    free(t->local_by_name);
    free(t->unnamed);
    memset(t, 0, sizeof *t);
}

uint32_t symtab_find(const SymTab *t, StrId name)
{
    return name < t->nby_name ? t->by_name[name] : 0;
}

static uint32_t new_symbol(SymTab *t, StrId name)
{
    t->syms = xgrow(t->syms, &t->cap, t->count + 1, sizeof *t->syms);
    Symbol *s = &t->syms[t->count++];
    memset(s, 0, sizeof *s);
    s->name = name;
    s->kind = SYM_UNDEFINED;
    return (uint32_t)t->count;
}

/* Make a map from StrId to handle (`*map`, `*n` entries) hold `name`. */
static void grow_map(uint32_t **map, size_t *n, StrId name)
{
    if (name < *n)
        return;
    size_t m = *n ? *n : 64;
    while (m <= name)
        m *= 2;
    *map = xrealloc(*map, m * sizeof **map);
    memset(*map + *n, 0, (m - *n) * sizeof **map);
    *n = m;
}

static uint32_t add_symbol(SymTab *t, StrId name)
{
    grow_map(&t->by_name, &t->nby_name, name);
    uint32_t handle = new_symbol(t, name);
    t->by_name[name] = handle;
    return handle;
}

uint32_t symtab_ref(SymTab *t, StrId name, const SrcPos *pos)
{
    uint32_t h = symtab_find(t, name);
    if (h == 0)
        h = add_symbol(t, name);
    Symbol *s = symtab_get(t, h);
    if (s->ref_pos.line == 0)
        s->ref_pos = *pos;
    return h;
}

Symbol *symtab_get(SymTab *t, uint32_t handle)
{
    return &t->syms[handle - 1];
}

const char *symtab_name(const SymTab *t, uint32_t handle)
{
    if (handle == 0 || handle > t->count)
        return NULL;
    return strpool_str(t->pool, t->syms[handle - 1].name);
}

/* Define the symbol `h` as a label or constant, unless it is already defined. */
static Symbol *define(SymTab *t, uint32_t h, SymKind kind, const SrcPos *pos)
{
    Symbol *s = symtab_get(t, h);
    const char *n = strpool_str(t->pool, s->name);
    if (s->kind == SYM_IMPORT) {
        diag_error(pos, "'%s' is imported, so it can't be defined here", n);
        diag_note(&s->def_pos, "'%s' was imported here", n);
        return NULL;
    }
    if (s->kind != SYM_UNDEFINED) {
        diag_error(pos, "'%s' is already defined", n);
        if (s->def_pos.line)
            diag_note(&s->def_pos, "'%s' was defined here", n);
        else
            diag_note(NULL, "'%s' was defined on the command line", n);
        return NULL;
    }
    s->kind = kind;
    s->def_pos = *pos;
    return s;
}

Symbol *symtab_define(SymTab *t, StrId name, SymKind kind, const SrcPos *pos)
{
    t->scope++; /* a new scope for cheap locals, even if this fails */
    uint32_t h = symtab_find(t, name);
    if (h == 0)
        h = add_symbol(t, name);
    return define(t, h, kind, pos);
}

/* The cheap local `name` in the current scope, created if need be; 0 if no scope. */
static uint32_t local_symbol(SymTab *t, StrId name, const SrcPos *pos)
{
    if (t->scope == 0) {
        diag_error(pos, "cheap local '%s' must come after a label or constant, which it "
                   "belongs to", strpool_str(t->pool, name));
        return 0;
    }
    grow_map(&t->local_by_name, &t->nlocal_by_name, name);
    uint32_t h = t->local_by_name[name];
    if (h == 0 || symtab_get(t, h)->scope != t->scope) {
        h = new_symbol(t, name);
        symtab_get(t, h)->scope = t->scope;
        t->local_by_name[name] = h;
    }
    return h;
}

uint32_t symtab_find_local(const SymTab *t, StrId name)
{
    uint32_t h = name < t->nlocal_by_name ? t->local_by_name[name] : 0;
    return h && t->syms[h - 1].scope == t->scope && t->scope != 0 ? h : 0;
}

uint32_t symtab_ref_local(SymTab *t, StrId name, const SrcPos *pos)
{
    uint32_t h = local_symbol(t, name, pos);
    if (h) {
        Symbol *s = symtab_get(t, h);
        if (s->ref_pos.line == 0)
            s->ref_pos = *pos;
    }
    return h;
}

Symbol *symtab_define_local(SymTab *t, StrId name, SymKind kind, const SrcPos *pos)
{
    uint32_t h = local_symbol(t, name, pos);
    return h ? define(t, h, kind, pos) : NULL;
}

/* Unnamed label `i` (0 for the first), created if need be. */
static uint32_t unnamed_symbol(SymTab *t, size_t i)
{
    while (t->nunnamed <= i) {
        uint32_t h = new_symbol(t, strpool_intern(t->pool, ":"));
        symtab_get(t, h)->unnamed = true;
        t->unnamed = xgrow(t->unnamed, &t->unnamed_cap, t->nunnamed + 1, sizeof *t->unnamed);
        t->unnamed[t->nunnamed++] = h;
    }
    return t->unnamed[i];
}

uint32_t symtab_ref_unnamed(SymTab *t, int offset, const SrcPos *pos)
{
    size_t i;
    if (offset < 0) {
        size_t back = (size_t)-offset;
        if (back > t->unnamed_defined) {
            if (back == 1)
                diag_error(pos, "there is no unnamed label before this reference");
            else
                diag_error(pos, "there aren't %lu unnamed labels before this reference",
                           (unsigned long)back);
            return 0;
        }
        i = t->unnamed_defined - back;
    } else {
        i = t->unnamed_defined + (size_t)offset - 1;
    }
    uint32_t h = unnamed_symbol(t, i);
    Symbol *s = symtab_get(t, h);
    if (s->ref_pos.line == 0) {
        s->ref_pos = *pos;
        s->unnamed_ref = offset;
    }
    return h;
}

Symbol *symtab_define_unnamed(SymTab *t, const SrcPos *pos)
{
    uint32_t h = unnamed_symbol(t, t->unnamed_defined++);
    return define(t, h, SYM_LABEL, pos);
}

static const char *size_name(SymAddrSize size)
{
    return size == SYM_SIZE_DIRECT ? "direct" : "absolute";
}

/*
 * Declare the address size of `s`, unless `size` is SYM_SIZE_NONE; false
 * after reporting an error if another was declared before.
 */
static bool declare_size(SymTab *t, Symbol *s, SymAddrSize size, const SrcPos *pos)
{
    if (size == SYM_SIZE_NONE)
        return true;
    if (s->size != SYM_SIZE_NONE && s->size != size) {
        const char *n = strpool_str(t->pool, s->name);
        diag_error(pos, "'%s' was declared %s, so it can't be declared %s", n,
                   size_name(s->size), size_name(size));
        diag_note(&s->size_pos, "'%s' was declared %s here", n, size_name(s->size));
        return false;
    }
    if (s->size == SYM_SIZE_NONE) {
        s->size = size;
        s->size_pos = *pos;
    }
    return true;
}

void symtab_import(SymTab *t, StrId name, SymAddrSize size, const SrcPos *pos)
{
    uint32_t h = symtab_find(t, name);
    if (h == 0)
        h = add_symbol(t, name);
    Symbol *s = symtab_get(t, h);
    const char *n = strpool_str(t->pool, name);
    if (s->kind == SYM_IMPORT) {
        declare_size(t, s, size, pos);
        return;
    }
    if (s->kind != SYM_UNDEFINED) {
        diag_error(pos, "'%s' is defined in this file, so it can't be imported", n);
        diag_note(&s->def_pos, "'%s' was defined here", n);
    } else if (s->exported) {
        diag_error(pos, "'%s' is exported, so it can't be imported", n);
        diag_note(&s->export_pos, "'%s' was exported here", n);
    } else if (declare_size(t, s, size, pos)) {
        s->kind = SYM_IMPORT;
        s->def_pos = *pos;
    }
}

void symtab_export(SymTab *t, StrId name, SymAddrSize size, const SrcPos *pos)
{
    uint32_t h = symtab_find(t, name);
    if (h == 0)
        h = add_symbol(t, name);
    Symbol *s = symtab_get(t, h);
    const char *n = strpool_str(t->pool, name);
    if (s->kind == SYM_IMPORT) {
        diag_error(pos, "'%s' is imported, so it can't be exported", n);
        diag_note(&s->def_pos, "'%s' was imported here", n);
    } else if (declare_size(t, s, size, pos) && !s->exported) {
        s->exported = true;
        s->export_pos = *pos;
    }
}

void symtab_global(SymTab *t, StrId name, SymAddrSize size, const SrcPos *pos)
{
    uint32_t h = symtab_find(t, name);
    if (h == 0)
        h = add_symbol(t, name);
    Symbol *s = symtab_get(t, h);
    if (declare_size(t, s, size, pos) && !s->global) {
        s->global = true;
        s->global_pos = *pos;
    }
}

void symtab_end_input(SymTab *t)
{
    for (size_t i = 0; i < t->count; i++) {
        Symbol *s = &t->syms[i];
        if (s->global && s->kind == SYM_UNDEFINED && !s->exported) {
            s->kind = SYM_IMPORT;
            s->def_pos = s->global_pos;
        } else if (s->global && (s->kind == SYM_LABEL || s->kind == SYM_EQUATE) &&
                   !s->exported) {
            s->exported = true;
            s->export_pos = s->global_pos;
        }
        s->global = false;
        if (s->kind == SYM_IMPORT && s->size == SYM_SIZE_NONE)
            s->size = SYM_SIZE_ABSOLUTE;
    }
}

uint32_t symtab_add_hidden(SymTab *t, StrId name, const SrcPos *pos)
{
    uint32_t h = new_symbol(t, name);
    Symbol *s = symtab_get(t, h);
    s->kind = SYM_LABEL;
    s->def_pos = *pos;
    return h;
}

uint32_t symtab_add_segment(SymTab *t, StrId name, SymAddrSize size)
{
    uint32_t h = new_symbol(t, name);
    symtab_get(t, h)->kind = SYM_SEGMENT;
    symtab_get(t, h)->size = size;
    return h;
}

SymAddrSize symtab_value_size(const SymTab *t, const ExprValue *v)
{
    if (v->nterms == 0)
        return v->value >= 0 && v->value <= 0xFF ? SYM_SIZE_DIRECT : SYM_SIZE_ABSOLUTE;
    if (v->nterms == 1 && v->terms[0].coef == 1)
        return t->syms[v->terms[0].base - 1].size;
    return SYM_SIZE_NONE;
}

/* The address size of a symbol's value, if it has one. */
static SymAddrSize value_size_of(SymTab *t, uint32_t handle)
{
    ExprValue v;
    if (symtab_eval(t, handle, &v) != EVAL_OK)
        return SYM_SIZE_NONE;
    return symtab_value_size(t, &v);
}

SymAddrSize symtab_export_size(SymTab *t, uint32_t handle)
{
    Symbol *s = symtab_get(t, handle);
    if (s->size != SYM_SIZE_NONE)
        return s->size;
    SymAddrSize size = value_size_of(t, handle);
    return size == SYM_SIZE_NONE ? SYM_SIZE_ABSOLUTE : size;
}

static EvalStatus env_symbol_value(void *ctx, uint32_t sym, ExprValue *value)
{
    return symtab_eval(ctx, sym, value);
}

ExprEnv symtab_env(SymTab *t)
{
    ExprEnv env = { env_symbol_value, NULL, NULL, t };
    return env;
}

/*
 * The value of a symbol, evaluating a pending constant if necessary. A
 * constant's value is kept once it is final; other values are evaluated
 * again each time.
 */
static EvalStatus evaluate(SymTab *t, Symbol *s, bool report, ExprValue *value)
{
    if (s->kind == SYM_SEGMENT || s->kind == SYM_IMPORT) {
        *value = expr_value_base((uint32_t)(s - t->syms) + 1, 0);
        return EVAL_OK;
    }
    if (s->known || s->provisional) {
        if (s->provisional)
            t->provisional_uses++;
        *value = s->base ? expr_value_base(s->base, s->value) : expr_value_const(s->value);
        return EVAL_OK;
    }
    if (!s->expr || s->failed || s->busy)
        return EVAL_UNKNOWN;
    ExprEnv env = symtab_env(t);
    ExprValue v;
    uint32_t uses = t->provisional_uses;
    s->busy = true;
    EvalStatus st = expr_eval_value(s->expr, &env, report, &v);
    s->busy = false;
    if (st == EVAL_OK)
        *value = v;
    if (t->provisional_uses != uses) {
        /* Depends on layout in progress: evaluate again next time. */
        return st == EVAL_ERROR ? EVAL_UNKNOWN : st;
    }
    if (st == EVAL_ERROR) {
        s->failed = true;
        return EVAL_UNKNOWN;
    }
    if (st == EVAL_OK && v.nterms == 0) {
        s->known = true;
        s->value = v.value;
        expr_free(s->expr);
        s->expr = NULL;
    }
    return st;
}

EvalStatus symtab_eval(SymTab *t, uint32_t handle, ExprValue *value)
{
    return evaluate(t, symtab_get(t, handle), false, value);
}

bool symtab_value(SymTab *t, uint32_t handle, int32_t *value)
{
    ExprValue v;
    if (symtab_eval(t, handle, &v) != EVAL_OK || v.nterms != 0)
        return false;
    *value = v.value;
    return true;
}

/* Whether `e` refers to `target`, directly or through pending constants. */
static bool depends_on(SymTab *t, const Expr *e, uint32_t target)
{
    if (!e)
        return false;
    if (e->kind == EXPR_SYMBOL) {
        if (e->sym == target)
            return true;
        Symbol *s = symtab_get(t, e->sym);
        if (!s->expr || s->mark == t->epoch)
            return false;
        s->mark = t->epoch;
        return depends_on(t, s->expr, target);
    }
    return depends_on(t, e->left, target) || depends_on(t, e->right, target);
}

void symtab_check(SymTab *t)
{
    for (size_t i = 0; i < t->count; i++) {
        Symbol *s = &t->syms[i];
        if (s->kind != SYM_UNDEFINED)
            continue;
        if (s->exported) {
            diag_error(&s->export_pos, "exported symbol '%s' is never defined",
                       strpool_str(t->pool, s->name));
        } else if (s->unnamed) {
            /* Labels that only fill the gap before one referred to have no reference. */
            if (s->ref_pos.line == 0)
                continue;
            if (s->unnamed_ref == 1)
                diag_error(&s->ref_pos, "there is no unnamed label after this reference");
            else
                diag_error(&s->ref_pos, "there aren't %d unnamed labels after this reference",
                           s->unnamed_ref);
        } else
            diag_error(&s->ref_pos, "undefined symbol '%s'", strpool_str(t->pool, s->name));
    }
    for (size_t i = 0; i < t->count; i++) {
        Symbol *s = &t->syms[i];
        ExprValue v;
        if (!s->expr || evaluate(t, s, true, &v) != EVAL_UNKNOWN || s->failed)
            continue;
        t->epoch++;
        if (depends_on(t, s->expr, (uint32_t)(i + 1)))
            diag_error(&s->def_pos, "circular definition of '%s'",
                       strpool_str(t->pool, s->name));
        /* Otherwise it depends on an undefined symbol, reported above. */
    }
    for (size_t i = 0; i < t->count; i++) {
        Symbol *s = &t->syms[i];
        if (s->exported && s->size == SYM_SIZE_DIRECT && s->kind != SYM_UNDEFINED &&
            value_size_of(t, (uint32_t)(i + 1)) == SYM_SIZE_ABSOLUTE)
            diag_error(&s->size_pos, "'%s' is exported as direct, but its address is absolute",
                       strpool_str(t->pool, s->name));
    }
}
