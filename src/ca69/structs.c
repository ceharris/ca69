#include "ca69/structs.h"

#include <stdlib.h>

#include "ca69/cond.h"
#include "ca69/macro.h"
#include "common/diag.h"
#include "common/mem.h"

/* The largest member ca65 allows, in bytes. */
#define MAX_MEMBER 0xFFFFFF

static const char *const open_names[] = { ".struct", ".union", ".enum" };
static const char *const end_names[] = { ".endstruct", ".endunion", ".endenum" };

/* The storage directives of a fixed size. */
static const struct {
    const char *name; /* lower case */
    int size;
} storage[] = {
    { ".byte", 1 }, { ".byt", 1 }, { ".dbyt", 2 }, { ".word", 2 }, { ".addr", 2 },
    { ".dword", 4 },
};

/* Whether `t` is the directive `lower`, ignoring case. */
static bool is_directive(Asm *a, const Token *t, const char *lower)
{
    if (t->kind != TOK_DOT_IDENT)
        return false;
    const char *text = strpool_str(&a->pool, t->str);
    for (; *text && *lower; text++, lower++) {
        char c = *text >= 'A' && *text <= 'Z' ? (char)(*text - 'A' + 'a') : *text;
        if (c != *lower)
            return false;
    }
    return *text == *lower;
}

/* The end directive `t` is, or -1 if none. */
static int end_kind(Asm *a, const Token *t)
{
    for (int k = FRAME_STRUCT; k <= FRAME_ENUM; k++) {
        if (is_directive(a, t, end_names[k]))
            return k;
    }
    return -1;
}

static AsmFrame *top(Asm *a)
{
    return &a->frames[a->nframes - 1];
}

/*
 * Start a structure, union or enum, whose directive has been read (at
 * `dir_pos`); its name, if any, is the current token. `member` is the
 * member of the structure around it that it is, or 0.
 */
static void push_frame(Asm *a, AsmFrameKind kind, uint32_t member, const SrcPos *dir_pos)
{
    StrId name = 0;
    SrcPos pos = *dir_pos;
    const Token *t = asm_cur(a);
    if (t->kind == TOK_IDENT) {
        name = t->str;
        pos = t->pos;
        asm_advance(a);
        symtab_open_scope(&a->syms, name, kind == FRAME_ENUM ? SCOPE_ENUM : SCOPE_STRUCT, &pos);
    }
    /* An anonymous one's members continue the offsets of the one around it. */
    int64_t offset = name == 0 && a->nframes > 0 ? top(a)->offset : 0;
    a->frames = xgrow(a->frames, &a->frames_cap, a->nframes + 1, sizeof *a->frames);
    AsmFrame *f = &a->frames[a->nframes++];
    f->kind = kind;
    f->name = name;
    f->pos = pos;
    f->offset = offset;
    f->size = 0;
    f->member = member;
    f->base = NULL;
    f->count = 0;
}

/* Add a member of `size` bytes, `member` if not 0, to the current structure. */
static void add_member(Asm *a, uint32_t member, int64_t size)
{
    if (member) {
        Symbol *s = symtab_get(&a->syms, symtab_add_size(&a->syms, member));
        s->known = true;
        s->value = (int32_t)size;
    }
    AsmFrame *f = top(a);
    if (f->kind == FRAME_STRUCT) {
        f->offset += size;
        f->size += size;
    } else if (size > f->size) {
        f->size = size;
    }
}

/* End the innermost structure, union or enum. */
static void close_frame(Asm *a)
{
    AsmFrame f = a->frames[--a->nframes];
    if (f.name) {
        Expr *size = f.kind == FRAME_ENUM ? NULL : expr_const(f.pos, (int32_t)f.size);
        symtab_close_scope(&a->syms, size);
    }
    expr_free(f.base);
    if (f.kind != FRAME_ENUM && a->nframes > 0)
        add_member(a, f.member, f.size);
}

/* An end directive `kind`, the current token, inside a frame. */
static bool end_frame(Asm *a, int kind)
{
    const Token *t = asm_cur(a);
    AsmFrame *f = top(a);
    bool ok = (int)f->kind == kind;
    if (!ok) {
        diag_error(&t->pos, "'%s' can't end a '%s'", end_names[kind], open_names[f->kind]);
        diag_note(&f->pos, "the '%s' was opened here", open_names[f->kind]);
    }
    asm_advance(a);
    close_frame(a); /* even so, rather than read what follows as members */
    return ok;
}

/*
 * The optional count after a member's storage, multiplying `*size`. False
 * after reporting an error; `*size` is then something usable.
 */
static bool member_count(Asm *a, int64_t *size)
{
    SrcPos pos = asm_cur(a)->pos;
    if (!asm_at_end(a)) {
        int32_t n;
        if (!asm_constant(a, "the count", &n))
            return false;
        if (n < 1) {
            diag_error(&pos, "the count must be at least 1, not %ld", (long)n);
            return false;
        }
        *size *= n;
    }
    if (*size > MAX_MEMBER) {
        diag_error(&pos, "a member can't be larger than $%X bytes", MAX_MEMBER);
        *size = 1;
        return false;
    }
    return true;
}

/* `.tag`'s structure, the current token: its size. False after reporting an error. */
static bool tag_size(Asm *a, int64_t *size)
{
    SrcPos pos = asm_cur(a)->pos;
    SymRefSyntax ref;
    if (!expr_parse_name(&a->ep, &ref))
        return false;
    if (ref.kind != SYMREF_NAME) {
        diag_error(&pos, "expected the name of a structure or union");
        return false;
    }
    SymPath path = { ref.rooted, ref.nparts, ref.parts };
    uint32_t scope;
    if (!symtab_find_scope(&a->syms, &path, &pos, &scope))
        return false;
    const SymScope *sc = &a->syms.scopes[scope];
    const char *n = strpool_str(&a->pool, sc->name);
    if (sc->kind != SCOPE_STRUCT) {
        diag_error(&pos, "'%s' isn't a structure or union", n);
        diag_note(&sc->pos, "'%s' was opened here", n);
        return false;
    }
    int32_t v;
    if (!sc->closed || !symtab_value(&a->syms, sc->size, &v)) {
        diag_error(&pos, "the size of '%s' isn't known before its end", n);
        return false;
    }
    *size = v;
    return true;
}

bool struct_open(Asm *a, AsmFrameKind kind)
{
    push_frame(a, kind, 0, &a->dir_pos);
    return true;
}

bool struct_tag(Asm *a)
{
    SrcPos pos = asm_cur(a)->pos;
    int64_t size;
    if (!tag_size(a, &size))
        return false;
    if (asm_cur(a)->kind == TOK_COMMA) {
        asm_advance(a);
        SrcPos at = asm_cur(a)->pos;
        int32_t n;
        if (!asm_constant(a, "the count", &n))
            return false;
        if (n < 1) {
            diag_error(&at, "the count must be at least 1, not %ld", (long)n);
            return false;
        }
        size *= n;
    }
    if (size > 0x10000) {
        diag_error(&pos, "'.tag' can reserve at most 65536 bytes, not %lld", (long long)size);
        return false;
    }
    asm_reserve(a, (uint32_t)size, -1, &pos);
    return true;
}

bool struct_unexpected_end(Asm *a, AsmFrameKind kind)
{
    diag_error(&a->dir_pos, "'%s' without '%s'", end_names[kind], open_names[kind]);
    return false;
}

/* A macro call, the current token; NULL if it isn't one. */
static AsmMacro *macro_at(Asm *a)
{
    const Token *t = asm_cur(a);
    return t->kind == TOK_IDENT ? macro_find(a, t->str) : NULL;
}

static bool call(Asm *a, AsmMacro *m)
{
    SrcPos pos = asm_cur(a)->pos;
    asm_advance(a);
    return macro_call(a, m, &pos);
}

/* A line of a structure or union: `[name] storage [count]`. */
static bool struct_member(Asm *a)
{
    AsmMacro *m = macro_at(a);
    if (m)
        return call(a, m);
    const Token *t = asm_cur(a);
    uint32_t member = 0;
    int end = end_kind(a, t);
    if (end >= 0)
        return end_frame(a, end);
    if (t->kind == TOK_IDENT) {
        Symbol *s = symtab_define(&a->syms, t->str, SYM_EQUATE, &t->pos);
        if (s) {
            s->known = true;
            s->value = (int32_t)top(a)->offset;
            member = symtab_handle(&a->syms, s);
        }
        asm_advance(a);
        t = asm_cur(a);
    }
    SrcPos pos = t->pos;
    int64_t size = -1;
    for (size_t i = 0; i < sizeof storage / sizeof storage[0]; i++) {
        if (is_directive(a, t, storage[i].name))
            size = storage[i].size;
    }
    bool ok = true;
    if (size > 0) {
        asm_advance(a);
        ok = member_count(a, &size);
    } else if (is_directive(a, t, ".res")) {
        asm_advance(a);
        size = 1;
        if (asm_at_end(a)) {
            diag_error(&asm_cur(a)->pos, "'.res' in a structure needs a size");
            size = 0;
            ok = false;
        } else {
            ok = member_count(a, &size);
        }
    } else if (is_directive(a, t, ".tag")) {
        asm_advance(a);
        size = 0;
        ok = tag_size(a, &size) && member_count(a, &size);
    } else if (is_directive(a, t, ".org")) {
        asm_advance(a);
        size = 0;
        int32_t v;
        SrcPos at = asm_cur(a)->pos;
        ok = asm_constant(a, "the offset", &v);
        if (ok && (v < 0 || v > MAX_MEMBER)) {
            diag_error(&at, "the offset must be from 0 to $%X, not %ld", MAX_MEMBER, (long)v);
            ok = false;
        }
        if (ok)
            top(a)->offset = v;
    } else if (is_directive(a, t, ".struct") || is_directive(a, t, ".union")) {
        AsmFrameKind kind = is_directive(a, t, ".struct") ? FRAME_STRUCT : FRAME_UNION;
        asm_advance(a);
        push_frame(a, kind, member, &pos);
        return true;
    } else {
        if (end_kind(a, t) >= 0)
            diag_error(&pos, "'%s' must be on a line of its own", strpool_str(&a->pool, t->str));
        else
            asm_expected(a, "a storage directive (.byte, .word, .res, .tag, ...)");
        return false;
    }
    add_member(a, member, size);
    return ok;
}

/* A line of an enum: `name [= value]`. */
static bool enum_member(Asm *a)
{
    AsmMacro *m = macro_at(a);
    if (m)
        return call(a, m);
    const Token *t = asm_cur(a);
    int end = end_kind(a, t);
    if (end >= 0)
        return end_frame(a, end);
    if (t->kind != TOK_IDENT) {
        asm_expected(a, "the name of a member");
        return false;
    }
    StrId name = t->str;
    SrcPos pos = t->pos;
    asm_advance(a);
    Expr *e;
    if (asm_cur(a)->kind == TOK_EQ) {
        asm_advance(a);
        e = asm_parse_expr(a);
        if (!e)
            return false;
        AsmFrame *f = top(a);
        expr_free(f->base);
        f->base = expr_copy(e);
        f->count = 0;
    } else {
        AsmFrame *f = top(a);
        e = expr_const(pos, f->count);
        if (f->base)
            e = expr_binary(pos, OP_ADD, expr_copy(f->base), e);
    }
    top(a)->count++;
    Symbol *s = symtab_define(&a->syms, name, SYM_EQUATE, &pos);
    if (s)
        asm_set_equate(a, s, e);
    else
        expr_free(e);
    return true;
}

bool struct_line(Asm *a)
{
    asm_mark_pc(a); /* for '*' in an enum's values */
    const Token *t = asm_cur(a);
    if (asm_at_end(a))
        return true;
    if (cond_is_directive(a, t))
        return cond_directive(a);
    return top(a)->kind == FRAME_ENUM ? enum_member(a) : struct_member(a);
}

void struct_end_input(Asm *a)
{
    while (a->nframes > 0) {
        const AsmFrame *f = top(a);
        const char *open = open_names[f->kind], *end = end_names[f->kind];
        if (f->name)
            diag_error(&f->pos, "'%s %s' has no '%s'", open, strpool_str(&a->pool, f->name), end);
        else
            diag_error(&f->pos, "this '%s' has no '%s'", open, end);
        close_frame(a);
    }
}
