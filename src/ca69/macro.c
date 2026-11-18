#include "ca69/macro.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/mem.h"
#include "common/opcodes.h"
#include "common/strbuf.h"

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

/* Whether `t` is the directive `lower` or `alias`. */
static bool is_directive(Asm *a, const Token *t, const char *lower, const char *alias)
{
    if (t->kind != TOK_DOT_IDENT)
        return false;
    const char *name = strpool_str(&a->pool, t->str);
    return same_name(name, lower) || (alias && same_name(name, alias));
}

static bool at_end_of_line(Asm *a)
{
    TokenKind k = asm_cur(a)->kind;
    return k == TOK_EOL || k == TOK_EOF;
}

static void skip_to_end_of_line(Asm *a)
{
    while (!at_end_of_line(a))
        asm_advance(a);
}

AsmMacro *macro_find(Asm *a, StrId name)
{
    for (size_t i = 0; i < a->nmacros; i++) {
        if (a->macros[i].name == name)
            return &a->macros[i];
    }
    return NULL;
}

void macro_free_all(Asm *a)
{
    for (size_t i = 0; i < a->nmacros; i++) {
        free(a->macros[i].params);
        free(a->macros[i].locals);
        free(a->macros[i].body);
    }
    free(a->macros);
    a->macros = NULL;
    a->nmacros = a->macros_cap = 0;
}

/* name, ... to the end of the line, added to `*names` (no duplicates). */
static bool name_list(Asm *a, const char *what, StrId **names, size_t *n, size_t *cap)
{
    for (;;) {
        const Token *t = asm_cur(a);
        if (t->kind != TOK_IDENT) {
            asm_expected(a, what);
            return false;
        }
        for (size_t i = 0; i < *n; i++) {
            if ((*names)[i] == t->str) {
                diag_error(&t->pos, "'%s' is given twice", strpool_str(&a->pool, t->str));
                return false;
            }
        }
        *names = xgrow(*names, cap, *n + 1, sizeof **names);
        (*names)[(*n)++] = t->str;
        asm_advance(a);
        if (at_end_of_line(a))
            return true;
        if (asm_cur(a)->kind != TOK_COMMA) {
            asm_expected(a, "',' or end of line");
            return false;
        }
        asm_advance(a);
    }
}

bool macro_define(Asm *a, const SrcPos *pos)
{
    bool ok = true;
    AsmMacro m;
    memset(&m, 0, sizeof m);
    m.pos = *pos;

    /* The header: name [param, ...] */
    const Token *t = asm_cur(a);
    if (t->kind != TOK_IDENT) {
        asm_expected(a, "macro name");
        ok = false;
    } else {
        const char *name = strpool_str(&a->pool, t->str);
        const Opcode *op = opcode_find(name);
        if (op && op->cpu <= a->opt.cpu) {
            diag_error(&t->pos, "'%s' is an instruction, so it can't be a macro name", name);
            ok = false;
        } else if (macro_find(a, t->str)) {
            diag_error(&t->pos, "macro '%s' is already defined", name);
            diag_note(&macro_find(a, t->str)->pos, "'%s' was defined here", name);
            ok = false;
        }
        m.name = t->str;
        asm_advance(a);
        size_t cap = 0;
        if (ok && !at_end_of_line(a))
            ok = name_list(a, "parameter name", &m.params, &m.nparams, &cap);
    }
    skip_to_end_of_line(a);

    /*
     * The body, line by line, through `.endmacro`, which is left as the
     * current token's line. `.local` lines are taken out; their names
     * apply to the whole body, as in ca65. Token functions in it run when
     * it is expanded.
     */
    a->funcs_off++;
    for (;;) {
        if (asm_cur(a)->kind == TOK_EOF) {
            diag_error(pos, "'.macro' has no '.endmacro'");
            ok = false;
            break;
        }
        asm_advance(a); /* past the end of the line before */
        t = asm_cur(a);
        if (t->kind == TOK_EOF)
            continue;
        if (is_directive(a, t, ".endmacro", ".endmac")) {
            asm_advance(a);
            break;
        }
        if (is_directive(a, t, ".local", NULL)) {
            asm_advance(a);
            if (!name_list(a, "local name", &m.locals, &m.nlocals, &m.locals_cap))
                ok = false;
            skip_to_end_of_line(a);
            continue;
        }
        if (is_directive(a, t, ".macro", ".mac")) {
            diag_error(&t->pos, "a macro can't be defined inside another");
            ok = false;
        }
        for (;;) {
            m.body = xgrow(m.body, &m.body_cap, m.nbody + 1, sizeof *m.body);
            m.body[m.nbody++] = *asm_cur(a);
            if (asm_cur(a)->kind == TOK_EOL)
                break;
            if (asm_cur(a)->kind == TOK_EOF) {
                /* The last line has no end: give it one. */
                m.body[m.nbody - 1].kind = TOK_EOL;
                break;
            }
            asm_advance(a);
        }
    }
    a->funcs_off--;

    if (!ok || m.name == 0) {
        free(m.params);
        free(m.locals);
        free(m.body);
        return false;
    }
    a->macros = xgrow(a->macros, &a->macros_cap, a->nmacros + 1, sizeof *a->macros);
    a->macros[a->nmacros++] = m;
    return true;
}

/* A growable list of tokens. */
typedef struct TokenList {
    Token *toks;
    size_t n;
    size_t cap;
} TokenList;

static void add_token(TokenList *l, const Token *t)
{
    l->toks = xgrow(l->toks, &l->cap, l->n + 1, sizeof *l->toks);
    l->toks[l->n++] = *t;
}

/* An argument: tokens [start, end) of the call's line. */
typedef struct Arg {
    size_t start;
    size_t end;
} Arg;

/*
 * Split the call's tokens into arguments at commas outside braces, and
 * take the braces off an argument that is wholly in braces. False after
 * reporting unbalanced braces.
 */
static bool split_args(const TokenList *line, Arg **args, size_t *nargs)
{
    size_t cap = 0;
    *nargs = 0;
    *args = NULL;
    if (line->n == 0)
        return true;
    size_t start = 0;
    int depth = 0;
    for (size_t i = 0; i <= line->n; i++) {
        if (i < line->n) {
            TokenKind k = line->toks[i].kind;
            if (k == TOK_LBRACE) {
                depth++;
            } else if (k == TOK_RBRACE) {
                if (--depth < 0) {
                    diag_error(&line->toks[i].pos, "'}' without '{'");
                    free(*args);
                    *args = NULL;
                    return false;
                }
            }
            if (k != TOK_COMMA || depth > 0)
                continue;
        } else if (depth > 0) {
            diag_error(&line->toks[line->n - 1].pos, "missing '}'");
            free(*args);
            *args = NULL;
            return false;
        }
        Arg arg = { start, i };
        /* { ... } around the whole argument: take the braces off. */
        if (arg.end - arg.start >= 2 && line->toks[arg.start].kind == TOK_LBRACE &&
            line->toks[arg.end - 1].kind == TOK_RBRACE) {
            int d = 0;
            size_t j = arg.start;
            for (; j < arg.end; j++) {
                if (line->toks[j].kind == TOK_LBRACE)
                    d++;
                else if (line->toks[j].kind == TOK_RBRACE && --d == 0)
                    break;
            }
            if (j == arg.end - 1) {
                arg.start++;
                arg.end--;
            }
        }
        *args = xgrow(*args, &cap, *nargs + 1, sizeof **args);
        (*args)[(*nargs)++] = arg;
        start = i + 1;
    }
    return true;
}

/* The name a `.local` name `name` has in expansion `n`, which no source can write. */
static StrId local_name(Asm *a, StrId name, uint32_t n)
{
    StrBuf sb = STRBUF_INIT;
    sb_printf(&sb, "%s#%lu", strpool_str(&a->pool, name), (unsigned long)n);
    StrId id = strpool_intern(&a->pool, sb_cstr(&sb));
    sb_free(&sb);
    return id;
}

bool macro_call(Asm *a, AsmMacro *m, const SrcPos *call)
{
    const char *name = strpool_str(&a->pool, m->name);
    TokenList line = { NULL, 0, 0 };
    while (!at_end_of_line(a)) {
        add_token(&line, asm_cur(a));
        asm_advance(a);
    }
    if (a->input.nexpansions >= INPUT_MAX_EXPANSIONS) {
        diag_error(call, "macro calls are nested more than %d deep", INPUT_MAX_EXPANSIONS);
        free(line.toks);
        return false;
    }
    Arg *args;
    size_t nargs;
    if (!split_args(&line, &args, &nargs)) {
        free(line.toks);
        return false;
    }
    if (nargs > m->nparams) {
        /* At the comma before the first extra argument (or that argument, if it is first). */
        size_t at = args[m->nparams].start;
        diag_error(&line.toks[at > 0 ? at - 1 : 0].pos,
                   "too many arguments for macro '%s' (it takes %lu)", name,
                   (unsigned long)m->nparams);
        diag_note(&m->pos, "'%s' was defined here", name);
        free(args);
        free(line.toks);
        return false;
    }

    uint32_t n = ++a->nexpanded;
    StrId *locals = xcalloc(m->nlocals ? m->nlocals : 1, sizeof *locals);
    for (size_t i = 0; i < m->nlocals; i++)
        locals[i] = local_name(a, m->locals[i], n);

    TokenList out = { NULL, 0, 0 };
    InputLineStart *starts = NULL;
    size_t nstarts = 0, starts_cap = 0;
    for (size_t i = 0; i < m->nbody; i++) {
        const Token *t = &m->body[i];
        if (i == 0 || m->body[i - 1].kind == TOK_EOL) {
            /* A line starts: with this token, or what replaces it. */
            starts = xgrow(starts, &starts_cap, nstarts + 1, sizeof *starts);
            starts[nstarts].tok = out.n;
            starts[nstarts].pos = t->pos;
            starts[nstarts++].pos.col = 0;
        }
        if (t->kind == TOK_IDENT) {
            size_t p = 0;
            while (p < m->nparams && m->params[p] != t->str)
                p++;
            if (p < m->nparams) {
                if (p < nargs) {
                    for (size_t j = args[p].start; j < args[p].end; j++)
                        add_token(&out, &line.toks[j]);
                }
                continue;
            }
            size_t l = 0;
            while (l < m->nlocals && m->locals[l] != t->str)
                l++;
            if (l < m->nlocals) {
                Token u = *t;
                u.str = locals[l];
                add_token(&out, &u);
                continue;
            }
        } else if (t->kind == TOK_DOT_IDENT &&
                   same_name(strpool_str(&a->pool, t->str), ".paramcount")) {
            Token c = *t;
            c.kind = TOK_INT;
            c.value = (uint32_t)nargs;
            add_token(&out, &c);
            continue;
        }
        add_token(&out, t);
    }
    free(locals);
    free(args);
    free(line.toks);
    input_push_tokens(&a->input, m->name, call, out.toks, out.n, starts, nstarts);
    return true;
}

bool macro_exit(Asm *a, const SrcPos *pos)
{
    /* The innermost macro expansion, inside which only repeats may be. */
    InputStack *in = &a->input;
    size_t i = in->depth;
    while (i > 0 &&
           (in->srcs[i - 1].kind == INPUT_REPEAT || input_kind_inline(in->srcs[i - 1].kind)))
        i--;
    if (i == 0 || in->srcs[i - 1].kind != INPUT_MACRO) {
        diag_error(pos, "'.exitmacro' outside of a macro");
        return false;
    }
    /* Conditionals opened in it end with it. */
    size_t level = 0;
    for (size_t j = 0; j < i; j++)
        level += !input_kind_inline(in->srcs[j].kind);
    while (a->nconds && a->conds[a->nconds - 1].depth >= level)
        a->nconds--;
    /* It and the repeats inside it end at once (decided: ca65 finishes the repeats). */
    for (size_t j = i - 1; j < in->depth; j++) {
        InputSource *s = &in->srcs[j];
        s->next = s->ntoks;
        s->pass = s->passes;
    }
    return true;
}

bool macro_delete(Asm *a)
{
    const Token *t = asm_cur(a);
    if (t->kind != TOK_IDENT) {
        asm_expected(a, "the name of a macro");
        return false;
    }
    const char *name = strpool_str(&a->pool, t->str);
    AsmMacro *m = macro_find(a, t->str);
    if (!m) {
        diag_error(&t->pos, "there is no macro '%s'", name);
        return false;
    }
    for (size_t i = 0; i < a->input.depth; i++) {
        const InputSource *s = &a->input.srcs[i];
        if (s->kind == INPUT_MACRO && s->macro == m->name) {
            diag_error(&t->pos, "'%s' can't be deleted while it is being expanded", name);
            return false;
        }
    }
    free(m->params);
    free(m->locals);
    free(m->body);
    size_t index = (size_t)(m - a->macros);
    memmove(m, m + 1, (a->nmacros - index - 1) * sizeof *m);
    a->nmacros--;
    asm_advance(a);
    return true;
}

bool macro_repeat(Asm *a, const SrcPos *pos)
{
    size_t list_line = a->list.target; /* the `.repeat` line, before the body is read */
    int32_t count = 0;
    StrId counter = 0;
    SrcPos at = asm_cur(a)->pos;
    bool ok = asm_constant(a, "the count", &count);
    if (ok && count < 0) {
        diag_error(&at, "the count must be at least 0, not %ld", (long)count);
        ok = false;
    }
    if (ok && asm_cur(a)->kind == TOK_COMMA) {
        asm_advance(a);
        if (asm_cur(a)->kind != TOK_IDENT) {
            asm_expected(a, "the name of the counter");
            ok = false;
        } else {
            counter = asm_cur(a)->str;
            asm_advance(a);
        }
    }
    if (ok && !at_end_of_line(a)) {
        asm_expected(a, "',' or end of line");
        ok = false;
    }
    skip_to_end_of_line(a);

    /*
     * The body, through the `.endrepeat` that matches (counting the
     * `.repeat`s and `.endrepeat`s in it, wherever they are, as ca65
     * does). It is read even after an error, so that it isn't assembled.
     */
    TokenList body = { NULL, 0, 0 };
    InputLineStart *starts = NULL;
    size_t nstarts = 0, starts_cap = 0;
    int depth = 0;
    a->funcs_off++; /* they run in each pass */
    if (asm_cur(a)->kind == TOK_EOL)
        asm_advance(a);
    for (;;) {
        const Token *t = asm_cur(a);
        if (t->kind == TOK_EOF) {
            a->funcs_off--;
            diag_error(pos, "'.repeat' has no '.endrepeat'");
            free(body.toks);
            free(starts);
            return false;
        }
        if (is_directive(a, t, ".repeat", NULL)) {
            depth++;
        } else if (is_directive(a, t, ".endrepeat", ".endrep")) {
            if (depth == 0)
                break;
            depth--;
        }
        if (body.n == 0 || body.toks[body.n - 1].kind == TOK_EOL) {
            starts = xgrow(starts, &starts_cap, nstarts + 1, sizeof *starts);
            starts[nstarts].tok = body.n;
            starts[nstarts].pos = t->pos;
            starts[nstarts++].pos.col = 0;
        }
        add_token(&body, t);
        asm_advance(a);
    }
    a->funcs_off--;
    asm_advance(a); /* the `.endrepeat` */
    if (!at_end_of_line(a)) {
        asm_expected(a, "end of line");
        skip_to_end_of_line(a);
    }
    if (body.n > 0 && body.toks[body.n - 1].kind != TOK_EOL) {
        /* `.endrepeat` after something on its line: end that line. */
        Token eol = body.toks[body.n - 1];
        eol.kind = TOK_EOL;
        add_token(&body, &eol);
    }
    if (!ok || count == 0 || body.n == 0) {
        free(body.toks);
        free(starts);
        return ok;
    }
    if (a->input.nexpansions >= INPUT_MAX_EXPANSIONS) {
        diag_error(pos, "macro calls are nested more than %d deep", INPUT_MAX_EXPANSIONS);
        free(body.toks);
        free(starts);
        return false;
    }
    /* As a macro call's, the passes' bytes are listed with the `.repeat`. */
    a->list.target = list_line;
    input_push_repeat(&a->input, pos, body.toks, body.n, starts, nstarts, counter,
                      (uint32_t)count);
    return true;
}
