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

static uint32_t add_symbol(SymTab *t, StrId name)
{
    if (name >= t->nby_name) {
        size_t n = t->nby_name ? t->nby_name : 64;
        while (n <= name)
            n *= 2;
        t->by_name = xrealloc(t->by_name, n * sizeof *t->by_name);
        memset(t->by_name + t->nby_name, 0, (n - t->nby_name) * sizeof *t->by_name);
        t->nby_name = n;
    }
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

Symbol *symtab_define(SymTab *t, StrId name, SymKind kind, const SrcPos *pos)
{
    uint32_t h = symtab_find(t, name);
    if (h == 0)
        h = add_symbol(t, name);
    Symbol *s = symtab_get(t, h);
    const char *n = strpool_str(t->pool, name);
    if (s->kind == SYM_IMPORT) {
        diag_error(pos, "'%s' is imported, so it can't be defined here", n);
        diag_note(&s->def_pos, "'%s' was imported here", n);
        return NULL;
    }
    if (s->kind != SYM_UNDEFINED) {
        diag_error(pos, "'%s' is already defined", n);
        diag_note(&s->def_pos, "'%s' was defined here", n);
        return NULL;
    }
    s->kind = kind;
    s->def_pos = *pos;
    return s;
}

void symtab_import(SymTab *t, StrId name, const SrcPos *pos)
{
    uint32_t h = symtab_find(t, name);
    if (h == 0)
        h = add_symbol(t, name);
    Symbol *s = symtab_get(t, h);
    const char *n = strpool_str(t->pool, name);
    if (s->kind == SYM_IMPORT)
        return;
    if (s->kind != SYM_UNDEFINED) {
        diag_error(pos, "'%s' is defined in this file, so it can't be imported", n);
        diag_note(&s->def_pos, "'%s' was defined here", n);
    } else if (s->exported) {
        diag_error(pos, "'%s' is exported, so it can't be imported", n);
        diag_note(&s->export_pos, "'%s' was exported here", n);
    } else {
        s->kind = SYM_IMPORT;
        s->def_pos = *pos;
    }
}

void symtab_export(SymTab *t, StrId name, const SrcPos *pos)
{
    uint32_t h = symtab_find(t, name);
    if (h == 0)
        h = add_symbol(t, name);
    Symbol *s = symtab_get(t, h);
    const char *n = strpool_str(t->pool, name);
    if (s->kind == SYM_IMPORT) {
        diag_error(pos, "'%s' is imported, so it can't be exported", n);
        diag_note(&s->def_pos, "'%s' was imported here", n);
    } else if (!s->exported) {
        s->exported = true;
        s->export_pos = *pos;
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

uint32_t symtab_add_segment(SymTab *t, StrId name)
{
    uint32_t h = new_symbol(t, name);
    symtab_get(t, h)->kind = SYM_SEGMENT;
    return h;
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
        if (s->exported)
            diag_error(&s->export_pos, "exported symbol '%s' is never defined",
                       strpool_str(t->pool, s->name));
        else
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
}
