#include "ca69/cond.h"

#include <string.h>

#include "common/diag.h"
#include "common/mem.h"

typedef enum CondKind {
    COND_IF,       /* .if expr */
    COND_IFDEF,    /* .ifdef name */
    COND_IFNDEF,   /* .ifndef name */
    COND_IFCONST,  /* .ifconst expr */
    COND_IFNCONST, /* .ifnconst expr */
    COND_IFBLANK,  /* .ifblank tokens */
    COND_IFNBLANK, /* .ifnblank tokens */
    COND_IFREF,    /* .ifref name */
    COND_IFNREF,   /* .ifnref name */
    COND_ELSEIF,
    COND_ELSE,
    COND_ENDIF
} CondKind;

static const struct {
    const char *name; /* lower case */
    CondKind kind;
} conds[] = {
    { ".if", COND_IF },           { ".ifdef", COND_IFDEF },   { ".ifndef", COND_IFNDEF },
    { ".ifconst", COND_IFCONST }, { ".ifnconst", COND_IFNCONST },
    { ".ifblank", COND_IFBLANK }, { ".ifnblank", COND_IFNBLANK },
    { ".ifref", COND_IFREF },     { ".ifnref", COND_IFNREF },
    { ".elseif", COND_ELSEIF },   { ".else", COND_ELSE },     { ".endif", COND_ENDIF },
};

/* Compare a name, ignoring case, with a lower-case one. */
static bool same_name(const char *text, const char *lower)
{
    for (; *text && *lower; text++, lower++) {
        char c = *text >= 'A' && *text <= 'Z' ? (char)(*text - 'A' + 'a') : *text;
        if (c != *lower)
            return false;
    }
    return *text == *lower;
}

/* The kind of conditional directive `t` names; false if it names none. */
static bool find(Asm *a, const Token *t, CondKind *kind)
{
    if (t->kind != TOK_DOT_IDENT)
        return false;
    const char *name = strpool_str(&a->pool, t->str);
    for (size_t i = 0; i < sizeof conds / sizeof conds[0]; i++) {
        if (same_name(name, conds[i].name)) {
            *kind = conds[i].kind;
            return true;
        }
    }
    return false;
}

bool cond_active(const Asm *a)
{
    return a->nconds == 0 || a->conds[a->nconds - 1].active;
}

bool cond_is_directive(Asm *a, const Token *t)
{
    CondKind k;
    return find(a, t, &k);
}

/* Report anything left on the line; false if there is. */
static bool end_of_line(Asm *a)
{
    TokenKind k = asm_cur(a)->kind;
    if (k == TOK_EOL || k == TOK_EOF)
        return true;
    asm_expected(a, "end of line");
    return false;
}

/* Read and decide the condition of `kind` (not ELSE or ENDIF); false after an error. */
static bool condition(Asm *a, CondKind kind, bool *result)
{
    switch (kind) {
    case COND_IFBLANK:
    case COND_IFNBLANK: {
        /* Blank if the rest of the line is empty, or only "{}". */
        const Token *t = asm_cur(a);
        bool blank = t->kind == TOK_EOL || t->kind == TOK_EOF ||
                     (t->kind == TOK_LBRACE && asm_peek(a)->kind == TOK_RBRACE);
        while (asm_cur(a)->kind != TOK_EOL && asm_cur(a)->kind != TOK_EOF)
            asm_advance(a);
        *result = kind == COND_IFBLANK ? blank : !blank;
        return true;
    }
    case COND_IFDEF:
    case COND_IFNDEF: {
        SrcPos pos = asm_cur(a)->pos;
        SymRefSyntax ref;
        if (!expr_parse_name(&a->ep, &ref))
            return false;
        bool def = asm_defined(a, &ref, &pos);
        *result = kind == COND_IFDEF ? def : !def;
        break;
    }
    case COND_IFREF:
    case COND_IFNREF: {
        SrcPos pos = asm_cur(a)->pos;
        SymRefSyntax ref;
        if (!expr_parse_name(&a->ep, &ref))
            return false;
        bool r = asm_referenced(a, &ref, &pos);
        *result = kind == COND_IFREF ? r : !r;
        break;
    }
    case COND_IFCONST:
    case COND_IFNCONST: {
        Expr *e = asm_parse_expr(a);
        if (!e)
            return false;
        bool c = asm_is_const(a, e);
        expr_free(e);
        *result = kind == COND_IFCONST ? c : !c;
        break;
    }
    default: {
        int32_t v;
        if (!asm_constant(a, "the condition", &v))
            return false;
        *result = v != 0;
        break;
    }
    }
    return end_of_line(a);
}

/* What the innermost source is called in messages. */
static const char *source_name(Asm *a)
{
    switch (input_top(&a->input)->kind) {
    case INPUT_FILE:
        return "file";
    case INPUT_REPEAT:
        return "'.repeat'";
    default:
        return "macro";
    }
}

/*
 * The innermost conditional, if it is in the current file; otherwise
 * reports that `name` has no `.if` and returns NULL.
 */
static AsmCond *current(Asm *a, const Token *name)
{
    AsmCond *c = a->nconds ? &a->conds[a->nconds - 1] : NULL;
    if (c && c->depth == input_level(&a->input))
        return c;
    if (c)
        diag_error(&name->pos, "'%s' without '.if' in this %s", strpool_str(&a->pool, name->str),
                   source_name(a));
    else
        diag_error(&name->pos, "'%s' without '.if'", strpool_str(&a->pool, name->str));
    return NULL;
}

bool cond_directive(Asm *a)
{
    Token name = *asm_cur(a);
    CondKind kind;
    if (!find(a, &name, &kind))
        return false;
    if (kind == COND_ELSEIF && a->nconds) {
        /*
         * If its condition is to be read, it is read as part of an active
         * branch, so that token functions run in it (tokfunc.h), as in ca65.
         */
        AsmCond *c = &a->conds[a->nconds - 1];
        if (c->depth == input_level(&a->input) && !c->seen_else)
            c->active = !c->taken;
    }
    asm_advance(a);

    if (kind < COND_ELSEIF) {
        bool outer = cond_active(a);
        a->conds = xgrow(a->conds, &a->conds_cap, a->nconds + 1, sizeof *a->conds);
        AsmCond *c = &a->conds[a->nconds++];
        memset(c, 0, sizeof *c);
        c->pos = name.pos;
        c->name = name.str;
        c->depth = input_level(&a->input);
        c->parent_active = outer;
        c->taken = !outer; /* nothing in it is assembled */
        if (!outer)
            return true;
        bool result = false;
        bool ok = condition(a, kind, &result);
        c = &a->conds[a->nconds - 1];
        c->active = result;
        c->taken = result;
        return ok;
    }

    AsmCond *c = current(a, &name);
    if (!c)
        return false;
    if (kind == COND_ENDIF) {
        a->nconds--;
        return end_of_line(a);
    }
    if (c->seen_else) {
        diag_error(&name.pos, "'%s' after '.else'", strpool_str(&a->pool, name.str));
        return false;
    }
    if (kind == COND_ELSE) {
        c->seen_else = true;
        c->active = c->parent_active && !c->taken;
        c->taken = true;
        return end_of_line(a);
    }
    /* .elseif: decided only if no branch has been taken; otherwise not read. */
    if (c->taken) {
        c->active = false;
        while (asm_cur(a)->kind != TOK_EOL && asm_cur(a)->kind != TOK_EOF)
            asm_advance(a);
        return true;
    }
    bool result = false;
    bool ok = condition(a, COND_IF, &result);
    c = &a->conds[a->nconds - 1];
    c->active = result;
    c->taken = result;
    return ok;
}

void cond_end_file(Asm *a)
{
    while (a->nconds && a->conds[a->nconds - 1].depth == input_level(&a->input)) {
        const AsmCond *c = &a->conds[--a->nconds];
        diag_error(&c->pos, "'%s' has no '.endif' in this %s", strpool_str(&a->pool, c->name),
                   source_name(a));
    }
}
