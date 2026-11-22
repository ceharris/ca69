#include "ca69/symtab.h"

#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/mem.h"
#include "common/strbuf.h"

void symtab_init(SymTab *t, StrPool *pool)
{
    memset(t, 0, sizeof *t);
    t->pool = pool;
    t->scopes = xgrow(t->scopes, &t->scopes_cap, 1, sizeof *t->scopes);
    memset(&t->scopes[0], 0, sizeof t->scopes[0]);
    t->nscopes = 1;
}

void symtab_free(SymTab *t)
{
    for (size_t i = 0; i < t->count; i++)
        expr_free(t->syms[i].expr);
    free(t->syms);
    free(t->by_name);
    free(t->local_by_name);
    free(t->unnamed);
    free(t->scopes);
    free(t->scope_by_name);
    memset(t, 0, sizeof *t);
}

/* The symbol `name` in the scope `scope` (not looking further out), or 0. */
static uint32_t find_in(const SymTab *t, uint32_t scope, StrId name)
{
    uint32_t h = name < t->nby_name ? t->by_name[name] : 0;
    while (h && t->syms[h - 1].owner != scope)
        h = t->syms[h - 1].name_next;
    return h;
}

uint32_t symtab_find(const SymTab *t, StrId name)
{
    return find_in(t, 0, name);
}

/*
 * The symbol an alias stands for (if that is a variable, the one of its
 * name that .set made last); any other symbol itself.
 */
static uint32_t resolve(const SymTab *t, uint32_t h)
{
    if (!h || t->syms[h - 1].kind != SYM_ALIAS)
        return h;
    const Symbol *to = &t->syms[t->syms[h - 1].alias - 1];
    return to->variable ? find_in(t, to->owner, to->name) : t->syms[h - 1].alias;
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

/* A new undefined symbol `name` in the scope `scope`, found by name. */
static uint32_t add_symbol(SymTab *t, uint32_t scope, StrId name)
{
    grow_map(&t->by_name, &t->nby_name, name);
    uint32_t handle = new_symbol(t, name);
    Symbol *s = symtab_get(t, handle);
    s->owner = scope;
    s->name_next = t->by_name[name];
    t->by_name[name] = handle;
    return handle;
}

/* The symbol `name` in the scope `scope`, created if need be. */
static uint32_t symbol_in(SymTab *t, uint32_t scope, StrId name)
{
    uint32_t h = find_in(t, scope, name);
    return h ? h : add_symbol(t, scope, name);
}

/* Tell the debug information that `h` is defined or used. */
static void note_use(SymTab *t, uint32_t h, bool def)
{
    if (t->on_use)
        t->on_use(t->use_ctx, h, def);
}

static void note_ref(SymTab *t, uint32_t h, const SrcPos *pos)
{
    Symbol *s = symtab_get(t, h);
    s->referenced = true;
    if (s->ref_pos.line == 0)
        s->ref_pos = *pos;
    note_use(t, h, false);
}

uint32_t symtab_ref(SymTab *t, StrId name, const SrcPos *pos)
{
    uint32_t c = t->cur_scope;
    uint32_t h = find_in(t, c, name);
    if (h == 0 && c != 0) {
        /* The nearest scope around this one that has the name. */
        uint32_t p = c, g = 0;
        do {
            p = t->scopes[p].parent;
            g = find_in(t, p, name);
        } while (g == 0 && p != 0);
        if (g && t->syms[g - 1].kind != SYM_UNDEFINED) {
            /* Defined there: refer to it now, and keep the name for it in
               each scope from this one out to that one. */
            uint32_t target = resolve(t, g);
            for (uint32_t d = c; d != p; d = t->scopes[d].parent) {
                uint32_t al = add_symbol(t, d, name);
                Symbol *s = symtab_get(t, al);
                s->kind = SYM_ALIAS;
                s->alias = target;
                s->ref_pos = *pos;
            }
            note_ref(t, target, pos);
            return target;
        }
    }
    if (h == 0)
        h = add_symbol(t, c, name);
    h = resolve(t, h);
    note_ref(t, h, pos);
    return h;
}

/* The scope `name` inside `parent`, or 0 (the file's is never inside one). */
static uint32_t child_scope(const SymTab *t, uint32_t parent, StrId name)
{
    uint32_t i = name < t->nscope_by_name ? t->scope_by_name[name] : 0;
    while (i && t->scopes[i - 1].parent != parent)
        i = t->scopes[i - 1].name_next;
    return i ? i - 1 : 0;
}

/* Append the first `n` parts of `path` to `sb`, as written (`a::b`). */
static void append_path(const SymTab *t, const SymPath *path, size_t n, StrBuf *sb)
{
    for (size_t j = 0; j < n; j++)
        sb_printf(sb, "%s%s", j || path->rooted ? "::" : "",
                  strpool_str(t->pool, path->parts[j]));
}

/*
 * The scope named by the first `nscopes` parts of `path`, the first looked
 * for from the current scope outwards unless the path is rooted. False if
 * there is no such scope, after reporting an error if `pos` isn't NULL.
 */
static bool path_scope(SymTab *t, const SymPath *path, size_t nscopes, const SrcPos *pos,
                       uint32_t *scope)
{
    uint32_t s = path->rooted ? 0 : t->cur_scope;
    for (size_t i = 0; i < nscopes; i++) {
        uint32_t found = child_scope(t, s, path->parts[i]);
        if (i == 0 && !path->rooted) {
            /* The first scope name: here, or in a scope around this one. */
            while (found == 0 && s != 0) {
                s = t->scopes[s].parent;
                found = child_scope(t, s, path->parts[i]);
            }
        }
        if (found == 0) {
            if (pos) {
                StrBuf sb;
                sb_init(&sb);
                append_path(t, path, i + 1, &sb);
                diag_error(pos, "there is no scope '%s'", sb_cstr(&sb));
                sb_free(&sb);
            }
            return false;
        }
        s = found;
    }
    *scope = s;
    return true;
}

static bool is_plain(const SymPath *path)
{
    return path->nparts == 1 && !path->rooted;
}

uint32_t symtab_ref_path(SymTab *t, const SymPath *path, const SrcPos *pos)
{
    StrId name = path->parts[path->nparts - 1];
    if (is_plain(path))
        return symtab_ref(t, name, pos);
    uint32_t scope;
    if (!path_scope(t, path, path->nparts - 1, pos, &scope))
        return 0;
    uint32_t h = find_in(t, scope, name);
    if (h == 0) {
        h = add_symbol(t, scope, name);
        symtab_get(t, h)->fixed = true;
    }
    h = resolve(t, h);
    note_ref(t, h, pos);
    return h;
}

uint32_t symtab_find_path(SymTab *t, const SymPath *path, const SrcPos *pos)
{
    StrId name = path->parts[path->nparts - 1];
    if (is_plain(path)) {
        for (uint32_t s = t->cur_scope;; s = t->scopes[s].parent) {
            uint32_t h = find_in(t, s, name);
            if (h || s == 0)
                return resolve(t, h);
        }
    }
    uint32_t scope;
    if (!path_scope(t, path, path->nparts - 1, pos, &scope))
        return 0;
    return resolve(t, find_in(t, scope, name));
}

Symbol *symtab_get(SymTab *t, uint32_t handle)
{
    return &t->syms[handle - 1];
}

uint32_t symtab_handle(const SymTab *t, const Symbol *s)
{
    return (uint32_t)(s - t->syms) + 1;
}

const char *symtab_name(const SymTab *t, uint32_t handle)
{
    if (handle == 0 || handle > t->count)
        return NULL;
    return strpool_str(t->pool, t->syms[handle - 1].name);
}

/* Append the names of scope `scope` and those around it, each with "::". */
static void append_scope_names(const SymTab *t, uint32_t scope, StrBuf *sb)
{
    if (scope == 0)
        return;
    const SymScope *sc = &t->scopes[scope];
    append_scope_names(t, sc->parent, sb);
    if (sc->name != 0)
        sb_printf(sb, "%s::", strpool_str(t->pool, sc->name));
}

const char *symtab_qualified_name(SymTab *t, uint32_t handle)
{
    const Symbol *s = symtab_get(t, handle);
    if (s->owner == 0)
        return strpool_str(t->pool, s->name);
    StrBuf sb;
    sb_init(&sb);
    append_scope_names(t, s->owner, &sb);
    sb_append(&sb, strpool_str(t->pool, s->name));
    const char *q = strpool_str(t->pool, strpool_intern(t->pool, sb_cstr(&sb)));
    sb_free(&sb);
    return q;
}

/*
 * Report that the alias `h` can't become a symbol of its own: it was used
 * as the enclosing scope's symbol. `what` says what was to be done.
 */
static void alias_error(SymTab *t, uint32_t h, const char *what, const SrcPos *pos)
{
    Symbol *s = symtab_get(t, h);
    const char *n = strpool_str(t->pool, s->name);
    uint32_t target = s->alias;
    const char *q = symtab_qualified_name(t, target);
    diag_error(pos, "'%s' can't be %s in this scope after a use of '%s%s' from a scope around "
               "it", n, what, symtab_get(t, target)->owner == 0 ? "::" : "", q);
    diag_note(&s->ref_pos, "'%s' was used here", n);
}

/* Define the symbol `h` as a label or constant, unless it is already defined. */
static Symbol *define(SymTab *t, uint32_t h, SymKind kind, const SrcPos *pos)
{
    Symbol *s = symtab_get(t, h);
    const char *n = symtab_qualified_name(t, h);
    if (s->kind == SYM_ALIAS) {
        alias_error(t, h, "defined", pos);
        return NULL;
    }
    if (s->kind == SYM_IMPORT) {
        diag_error(pos, "'%s' is imported, so it can't be defined here", n);
        diag_note(&s->def_pos, "'%s' was imported here", n);
        return NULL;
    }
    if (s->variable) {
        diag_error(pos, "'%s' was defined with .set, so only .set can change it", n);
        diag_note(&s->def_pos, "'%s' was defined here", n);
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
    note_use(t, h, true);
    return s;
}

/* An ordinary symbol's definition, `s` (NULL if it failed), has started a scope for cheap locals. */
static Symbol *cheap_parent(SymTab *t, Symbol *s)
{
    t->cheap_parent = s ? symtab_handle(t, s) : 0;
    return s;
}

Symbol *symtab_define(SymTab *t, StrId name, SymKind kind, const SrcPos *pos)
{
    t->cheap++; /* a new scope for cheap locals, even if this fails */
    return cheap_parent(t, define(t, symbol_in(t, t->cur_scope, name), kind, pos));
}

Symbol *symtab_define_path(SymTab *t, const SymPath *path, SymKind kind, const SrcPos *pos)
{
    t->cheap++;
    t->cheap_parent = 0;
    uint32_t scope;
    if (!path_scope(t, path, path->nparts - 1, pos, &scope))
        return NULL;
    return cheap_parent(t, define(t, symbol_in(t, scope, path->parts[path->nparts - 1]), kind, pos));
}

/*
 * Define the symbol `h` as a variable, or if it is one, make a new symbol
 * for its new value: in its scope, or a cheap local's scope.
 */
static Symbol *define_var(SymTab *t, uint32_t h, const SrcPos *pos)
{
    Symbol *s = symtab_get(t, h);
    const char *n = symtab_qualified_name(t, h);
    if (s->variable) {
        uint32_t nh;
        if (s->cheap) {
            nh = new_symbol(t, s->name);
            symtab_get(t, nh)->cheap = t->syms[h - 1].cheap;
            symtab_get(t, nh)->owner = t->syms[h - 1].owner;
            t->local_by_name[t->syms[h - 1].name] = nh;
        } else {
            nh = add_symbol(t, t->syms[h - 1].owner, t->syms[h - 1].name);
        }
        Symbol *old = symtab_get(t, h);
        Symbol *ns = symtab_get(t, nh);
        ns->kind = SYM_EQUATE;
        ns->variable = true;
        ns->def_pos = *pos;
        ns->referenced = old->referenced;
        ns->ref_pos = old->ref_pos;
        ns->parent = old->parent;
        note_use(t, nh, true);
        return ns;
    }
    if (s->kind == SYM_LABEL || s->kind == SYM_EQUATE) {
        diag_error(pos, "'%s' is defined, and not with .set, so .set can't change it", n);
        if (s->def_pos.line)
            diag_note(&s->def_pos, "'%s' was defined here", n);
        else
            diag_note(NULL, "'%s' was defined on the command line", n);
        return NULL;
    }
    if (s->kind == SYM_UNDEFINED && (s->exported || s->global)) {
        diag_error(pos, "'%s' is exported, so it can't be defined with .set", n);
        diag_note(s->exported ? &s->export_pos : &s->global_pos, "'%s' was exported here", n);
        return NULL;
    }
    s = define(t, h, SYM_EQUATE, pos);
    if (s)
        s->variable = true;
    return s;
}

Symbol *symtab_define_var(SymTab *t, StrId name, const SrcPos *pos)
{
    t->cheap++;
    return cheap_parent(t, define_var(t, symbol_in(t, t->cur_scope, name), pos));
}

Symbol *symtab_define_var_path(SymTab *t, const SymPath *path, const SrcPos *pos)
{
    t->cheap++;
    t->cheap_parent = 0;
    uint32_t scope;
    if (!path_scope(t, path, path->nparts - 1, pos, &scope))
        return NULL;
    return cheap_parent(t, define_var(t, symbol_in(t, scope, path->parts[path->nparts - 1]), pos));
}

uint32_t symtab_open_scope(SymTab *t, StrId name, SymScopeKind kind, const SrcPos *pos)
{
    uint32_t parent = t->cur_scope;
    if (name != 0) {
        uint32_t old = child_scope(t, parent, name);
        if (old != 0) {
            const char *n = strpool_str(t->pool, name);
            diag_error(pos, "there is already a scope '%s' here", n);
            diag_note(&t->scopes[old].pos, "'%s' was opened here", n);
            name = 0;
        }
    }
    t->scopes = xgrow(t->scopes, &t->scopes_cap, t->nscopes + 1, sizeof *t->scopes);
    uint32_t i = (uint32_t)t->nscopes++;
    SymScope *sc = &t->scopes[i];
    memset(sc, 0, sizeof *sc);
    sc->name = name;
    sc->parent = parent;
    sc->kind = kind;
    sc->pos = *pos;
    if (name != 0) {
        grow_map(&t->scope_by_name, &t->nscope_by_name, name);
        sc->name_next = t->scope_by_name[name];
        t->scope_by_name[name] = i + 1;
    }
    uint32_t size = new_symbol(t, name != 0 ? name : strpool_intern(t->pool, ".scope"));
    Symbol *s = symtab_get(t, size);
    s->kind = SYM_EQUATE;
    s->def_pos = *pos;
    s->owner = i;
    s->hidden = true;
    t->scopes[i].size = size;
    t->cur_scope = i;
    return i;
}

void symtab_close_scope(SymTab *t, Expr *size)
{
    SymScope *sc = &t->scopes[t->cur_scope];
    Symbol *s = symtab_get(t, sc->size);
    s->expr = size;
    sc->closed = true;
    t->cur_scope = sc->parent;
    /*
     * A new scope for cheap locals, as in ca65, where closing a scope
     * defines a symbol for its size; an enum has none.
     */
    if (sc->kind != SCOPE_ENUM) {
        t->cheap++;
        t->cheap_parent = 0;
    }
}

bool symtab_find_scope(SymTab *t, const SymPath *path, const SrcPos *pos, uint32_t *scope)
{
    return path_scope(t, path, path->nparts, pos, scope);
}

uint32_t symtab_add_size(SymTab *t, uint32_t handle)
{
    StrId name = symtab_get(t, handle)->name;
    SrcPos pos = symtab_get(t, handle)->def_pos;
    uint32_t size = new_symbol(t, name);
    Symbol *s = symtab_get(t, size);
    s->kind = SYM_EQUATE;
    s->def_pos = pos;
    s->hidden = true;
    symtab_get(t, handle)->size_sym = size;
    return size;
}

/*
 * The size of the symbol `h` (0 for none), written `written` at `pos`;
 * 0 after reporting an error if it has none.
 */
static uint32_t symbol_size(SymTab *t, uint32_t h, const char *written, const SrcPos *pos)
{
    const Symbol *s = h ? symtab_get(t, resolve(t, h)) : NULL;
    if (!s) {
        diag_error(pos, "there is no symbol or scope '%s' to take the size of", written);
        return 0;
    }
    if (s->kind == SYM_UNDEFINED) {
        diag_error(pos, "'%s' isn't defined at this point, so its size isn't known", written);
        return 0;
    }
    if (s->size_sym)
        return s->size_sym;
    if (s->kind == SYM_LABEL)
        diag_error(pos, "the size of '%s' isn't known until the end of its line", written);
    else
        diag_error(pos, "'%s' has no size: only labels, structure members and scopes have one",
                   written);
    return 0;
}

uint32_t symtab_size_of(SymTab *t, const SymPath *path, const SrcPos *pos)
{
    StrBuf sb;
    sb_init(&sb);
    append_path(t, path, path->nparts, &sb);
    const char *written = strpool_str(t->pool, strpool_intern(t->pool, sb_cstr(&sb)));
    sb_free(&sb);

    uint32_t scope;
    if (path_scope(t, path, path->nparts, NULL, &scope)) {
        if (t->scopes[scope].kind == SCOPE_ENUM) {
            diag_error(pos, "'%s' is an enum, which has no size", written);
            return 0;
        }
        return t->scopes[scope].size;
    }
    if (path->nparts > 1 && !path_scope(t, path, path->nparts - 1, pos, &scope))
        return 0;
    return symbol_size(t, symtab_find_path(t, path, pos), written, pos);
}

uint32_t symtab_local_size_of(SymTab *t, StrId name, const SrcPos *pos)
{
    return symbol_size(t, symtab_find_local(t, name), strpool_str(t->pool, name), pos);
}

/* The cheap local `name` in the current scope, created if need be; 0 if no scope. */
static uint32_t local_symbol(SymTab *t, StrId name, const SrcPos *pos)
{
    if (t->cheap == 0) {
        diag_error(pos, "cheap local '%s' must come after a label or constant, which it "
                   "belongs to", strpool_str(t->pool, name));
        return 0;
    }
    grow_map(&t->local_by_name, &t->nlocal_by_name, name);
    uint32_t h = t->local_by_name[name];
    if (h == 0 || symtab_get(t, h)->cheap != t->cheap) {
        h = new_symbol(t, name);
        symtab_get(t, h)->cheap = t->cheap;
        symtab_get(t, h)->parent = t->cheap_parent;
        symtab_get(t, h)->owner = t->cur_scope;
        t->local_by_name[name] = h;
    }
    return h;
}

uint32_t symtab_find_local(const SymTab *t, StrId name)
{
    uint32_t h = name < t->nlocal_by_name ? t->local_by_name[name] : 0;
    return h && t->syms[h - 1].cheap == t->cheap && t->cheap != 0 ? h : 0;
}

uint32_t symtab_ref_local(SymTab *t, StrId name, const SrcPos *pos)
{
    uint32_t h = local_symbol(t, name, pos);
    if (h)
        note_ref(t, h, pos);
    return h;
}

Symbol *symtab_define_local(SymTab *t, StrId name, SymKind kind, const SrcPos *pos)
{
    uint32_t h = local_symbol(t, name, pos);
    return h ? define(t, h, kind, pos) : NULL;
}

Symbol *symtab_define_var_local(SymTab *t, StrId name, const SrcPos *pos)
{
    uint32_t h = local_symbol(t, name, pos);
    return h ? define_var(t, h, pos) : NULL;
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

void symtab_import(SymTab *t, StrId name, SymAddrSize size, bool forced, const SrcPos *pos)
{
    uint32_t h = symbol_in(t, t->cur_scope, name);
    Symbol *s = symtab_get(t, h);
    if (s->kind == SYM_ALIAS) {
        alias_error(t, h, "imported", pos);
        return;
    }
    const char *n = strpool_str(t->pool, name);
    if (s->kind == SYM_IMPORT && s->forced != forced) {
        static const char *const how[] = { ".import", ".forceimport" };
        diag_error(pos, "'%s' was imported with %s, so it can't be imported with %s", n,
                   how[s->forced], how[forced]);
        diag_note(&s->def_pos, "'%s' was imported here", n);
        return;
    }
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
        s->forced = forced;
        s->def_pos = *pos;
        note_use(t, h, true);
    }
}

void symtab_export(SymTab *t, StrId name, SymAddrSize size, const SrcPos *pos)
{
    /* In the current scope, as in ca65 (symtab_end_input looks further). */
    uint32_t h = resolve(t, symbol_in(t, t->cur_scope, name));
    Symbol *s = symtab_get(t, h);
    const char *n = strpool_str(t->pool, name);
    s->referenced = true; /* as in ca65 */
    note_use(t, h, false);
    if (s->kind == SYM_IMPORT) {
        diag_error(pos, "'%s' is imported, so it can't be exported", n);
        diag_note(&s->def_pos, "'%s' was imported here", n);
    } else if (s->variable) {
        diag_error(pos, "'%s' was defined with .set, so it can't be exported", n);
        diag_note(&s->def_pos, "'%s' was defined here", n);
    } else if (declare_size(t, s, size, pos) && !s->exported) {
        s->exported = true;
        s->export_pos = *pos;
    }
}

void symtab_global(SymTab *t, StrId name, SymAddrSize size, const SrcPos *pos)
{
    uint32_t h = resolve(t, symbol_in(t, t->cur_scope, name));
    Symbol *s = symtab_get(t, h);
    note_use(t, h, false);
    if (s->variable) {
        const char *n = strpool_str(t->pool, name);
        diag_error(pos, "'%s' was defined with .set, so it can't be declared global", n);
        diag_note(&s->def_pos, "'%s' was defined here", n);
        return;
    }
    if (declare_size(t, s, size, pos) && !s->global) {
        s->global = true;
        s->global_pos = *pos;
    }
}

/*
 * Make the undefined symbol `h`, in a scope other than the file's, an
 * alias for the symbol of its name in the nearest scope around it that
 * defines or imports one, if any; an export of it exports that one.
 */
static void resolve_outwards(SymTab *t, uint32_t h)
{
    Symbol *s = symtab_get(t, h);
    uint32_t target = 0;
    for (uint32_t p = t->scopes[s->owner].parent; target == 0; p = t->scopes[p].parent) {
        uint32_t g = resolve(t, find_in(t, p, s->name));
        if (g && t->syms[g - 1].kind != SYM_UNDEFINED)
            target = g;
        if (p == 0)
            break;
    }
    if (target == 0)
        return;
    Symbol *to = symtab_get(t, target);
    if (s->exported) {
        const char *n = symtab_qualified_name(t, target);
        if (to->kind == SYM_IMPORT) {
            diag_error(&s->export_pos, "'%s' is imported, so it can't be exported", n);
            diag_note(&to->def_pos, "'%s' was imported here", n);
        } else if (declare_size(t, to, s->size, &s->size_pos) && !to->exported) {
            to->exported = true;
            to->export_pos = s->export_pos;
        }
    }
    if (to->ref_pos.line == 0)
        to->ref_pos = s->ref_pos;
    s->kind = SYM_ALIAS;
    s->alias = target;
    s->exported = false;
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
    for (size_t i = 0; i < t->count; i++) {
        Symbol *s = &t->syms[i];
        if (s->kind == SYM_UNDEFINED && s->owner != 0 && !s->fixed && s->cheap == 0 &&
            !s->unnamed)
            resolve_outwards(t, (uint32_t)i + 1);
    }
}

uint32_t symtab_add_hidden(SymTab *t, StrId name, const SrcPos *pos)
{
    uint32_t h = new_symbol(t, name);
    Symbol *s = symtab_get(t, h);
    s->kind = SYM_LABEL;
    s->def_pos = *pos;
    s->hidden = true;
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
    if (s->kind == SYM_ALIAS)
        s = symtab_get(t, s->alias);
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
        uint32_t h = resolve(t, e->sym);
        if (h == target)
            return true;
        Symbol *s = symtab_get(t, h);
        if (!s->expr || s->mark == t->epoch)
            return false;
        s->mark = t->epoch;
        return depends_on(t, s->expr, target);
    }
    return depends_on(t, e->left, target) || depends_on(t, e->right, target);
}

/*
 * Exports and imports are by name alone, so symbols of different scopes
 * can't share one if any of them is exported.
 */
static void check_export_names(SymTab *t)
{
    uint32_t *first = xcalloc(t->nby_name + 1, sizeof *first); /* name -> export or import */
    for (int pass = 0; pass < 2; pass++) {
        for (size_t i = 0; i < t->count; i++) {
            Symbol *s = &t->syms[i];
            bool imported = s->kind == SYM_IMPORT;
            /* Exports first, so that an import is reported against one. */
            if (pass == 0 ? !s->exported : !imported)
                continue;
            uint32_t prev = first[s->name];
            if (prev == 0) {
                first[s->name] = (uint32_t)i + 1;
                continue;
            }
            if (imported && symtab_get(t, prev)->kind == SYM_IMPORT)
                continue; /* imported in two scopes: one import */
            const char *n = strpool_str(t->pool, s->name);
            const Symbol *p = symtab_get(t, prev);
            diag_error(imported ? &s->def_pos : &s->export_pos,
                       "'%s' can't be %s: '%s' is exported under the same name, '%s'",
                       symtab_qualified_name(t, (uint32_t)i + 1),
                       imported ? "imported" : "exported", symtab_qualified_name(t, prev), n);
            diag_note(&p->export_pos, "'%s' was exported here", symtab_qualified_name(t, prev));
        }
    }
    free(first);
}

void symtab_check(SymTab *t)
{
    for (size_t i = 0; i < t->count; i++) {
        Symbol *s = &t->syms[i];
        if (s->kind != SYM_UNDEFINED)
            continue;
        if (s->exported) {
            diag_error(&s->export_pos, "exported symbol '%s' is never defined",
                       symtab_qualified_name(t, (uint32_t)i + 1));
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
            diag_error(&s->ref_pos, "undefined symbol '%s'",
                       symtab_qualified_name(t, (uint32_t)i + 1));
    }
    for (size_t i = 0; i < t->count; i++) {
        Symbol *s = &t->syms[i];
        ExprValue v;
        if (!s->expr || evaluate(t, s, true, &v) != EVAL_UNKNOWN || s->failed)
            continue;
        t->epoch++;
        if (depends_on(t, s->expr, (uint32_t)(i + 1)))
            diag_error(&s->def_pos, "circular definition of '%s'",
                       symtab_qualified_name(t, (uint32_t)i + 1));
        /* Otherwise it depends on an undefined symbol, reported above. */
    }
    for (size_t i = 0; i < t->count; i++) {
        Symbol *s = &t->syms[i];
        if (s->exported && s->size == SYM_SIZE_DIRECT && s->kind != SYM_UNDEFINED &&
            value_size_of(t, (uint32_t)(i + 1)) == SYM_SIZE_ABSOLUTE)
            diag_error(&s->size_pos, "'%s' is exported as direct, but its address is absolute",
                       symtab_qualified_name(t, (uint32_t)i + 1));
    }
    check_export_names(t);
}
