#include "ca69/dbginfo.h"

#include <stdlib.h>
#include <string.h>

#include "common/mem.h"

void dbg_init(DbgInfo *d)
{
    memset(d, 0, sizeof *d);
    d->last_set = DBG_NONE;
}

void dbg_free(DbgInfo *d)
{
    free(d->lines);
    free(d->hash);
    free(d->acts);
    free(d->sets);
    free(d->uses);
    free(d->scopes);
    free(d->files);
    memset(d, 0, sizeof *d);
    d->last_set = DBG_NONE;
}

void dbg_file(DbgInfo *d, uint32_t file, size_t size)
{
    for (size_t i = 0; i < d->nfiles; i++) {
        if (d->files[i].file == file)
            return;
    }
    d->files = xgrow(d->files, &d->files_cap, d->nfiles + 1, sizeof *d->files);
    d->files[d->nfiles++] = (DbgFile){ file, (uint32_t)size };
}

static size_t line_hash(const DbgLine *ln)
{
    size_t h = ln->pos.file * 2654435761u;
    h ^= ln->pos.line * 40503u + ln->count * 977u + (ln->macro ? 1u : 0u);
    return h * 2654435761u;
}

static bool same_line(const DbgLine *a, const DbgLine *b)
{
    return a->pos.file == b->pos.file && a->pos.line == b->pos.line && a->macro == b->macro &&
           a->count == b->count;
}

static void rehash(DbgInfo *d)
{
    free(d->hash);
    d->hash_cap = d->hash_cap ? d->hash_cap * 2 : 256;
    d->hash = xcalloc(d->hash_cap, sizeof *d->hash);
    for (size_t i = 0; i < d->nlines; i++) {
        size_t k = line_hash(&d->lines[i]) & (d->hash_cap - 1);
        while (d->hash[k])
            k = (k + 1) & (d->hash_cap - 1);
        d->hash[k] = (uint32_t)i + 1;
    }
}

/* The index of line `ln`, added if it is new. */
static uint32_t find_line(DbgInfo *d, const DbgLine *ln)
{
    if (2 * (d->nlines + 1) > d->hash_cap)
        rehash(d);
    size_t k = line_hash(ln) & (d->hash_cap - 1);
    for (; d->hash[k]; k = (k + 1) & (d->hash_cap - 1)) {
        if (same_line(&d->lines[d->hash[k] - 1], ln))
            return d->hash[k] - 1;
    }
    d->lines = xgrow(d->lines, &d->lines_cap, d->nlines + 1, sizeof *d->lines);
    d->lines[d->nlines] = *ln;
    d->hash[k] = (uint32_t)++d->nlines;
    return (uint32_t)(d->nlines - 1);
}

void dbg_line(DbgInfo *d, InputStack *in, const InputLine *line)
{
    InputSource *top = input_top(in);
    DbgLine ln = { line->pos, top->kind == INPUT_MACRO, 0 };
    ln.pos.col = 0;
    if (top->kind != INPUT_FILE) {
        for (size_t i = 0; i < in->depth; i++)
            ln.count += in->srcs[i].kind == top->kind;
    }
    d->acts = xgrow(d->acts, &d->acts_cap, d->nacts + 1, sizeof *d->acts);
    d->acts[d->nacts++] = find_line(d, &ln);
    top->dbg_act = (uint32_t)d->nacts;
}

uint32_t dbg_set(DbgInfo *d, const InputStack *in)
{
    /* The innermost file's activation, then each expansion's. */
    uint32_t act[INPUT_MAX_FILES + INPUT_MAX_EXPANSIONS + 1];
    size_t n = 0;
    size_t file = in->depth;
    for (size_t i = in->depth; i-- > 0 && file == in->depth;) {
        if (in->srcs[i].kind == INPUT_FILE)
            file = i;
    }
    if (file < in->depth && in->srcs[file].dbg_act)
        act[n++] = in->srcs[file].dbg_act - 1;
    for (size_t i = 0; i < in->depth; i++) {
        const InputSource *s = &in->srcs[i];
        if ((s->kind == INPUT_MACRO || s->kind == INPUT_REPEAT) && s->dbg_act &&
            n < sizeof act / sizeof *act)
            act[n++] = s->dbg_act - 1;
    }
    if (n == 0)
        return DBG_NONE;
    if (d->last_set != DBG_NONE && d->sets[d->last_set] == n &&
        memcmp(d->sets + d->last_set + 1, act, n * sizeof *act) == 0)
        return d->last_set;
    d->sets = xgrow(d->sets, &d->sets_cap, d->nsets + n + 1, sizeof *d->sets);
    d->last_set = (uint32_t)d->nsets;
    d->sets[d->nsets++] = (uint32_t)n;
    memcpy(d->sets + d->nsets, act, n * sizeof *act);
    d->nsets += n;
    return d->last_set;
}

void dbg_use(DbgInfo *d, const InputStack *in, uint32_t sym, bool def)
{
    uint32_t set = dbg_set(d, in);
    if (set == DBG_NONE)
        return;
    /* A symbol used again on the same lines adds nothing. */
    for (size_t i = d->nuses; i-- > 0 && d->uses[i].set == set;) {
        if (d->uses[i].sym == sym && d->uses[i].def == def)
            return;
    }
    d->uses = xgrow(d->uses, &d->uses_cap, d->nuses + 1, sizeof *d->uses);
    d->uses[d->nuses++] = (DbgUse){ sym, set, def };
}

static DbgScope *scope_at(DbgInfo *d, uint32_t scope)
{
    if (scope >= d->nscopes) {
        size_t cap = d->nscopes;
        d->scopes = xgrow(d->scopes, &cap, (size_t)scope + 1, sizeof *d->scopes);
        memset(d->scopes + d->nscopes, 0, (cap - d->nscopes) * sizeof *d->scopes);
        d->nscopes = cap;
    }
    return &d->scopes[scope];
}

void dbg_open_scope(DbgInfo *d, uint32_t scope, uint32_t label, size_t stmt)
{
    DbgScope *sc = scope_at(d, scope);
    sc->recorded = true;
    sc->first = sc->end = stmt;
    sc->label = label;
}

void dbg_close_scope(DbgInfo *d, uint32_t scope, size_t stmt)
{
    scope_at(d, scope)->end = stmt;
}
