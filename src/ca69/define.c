#include "ca69/define.h"

#include <stdlib.h>
#include <string.h>

#include "ca69/macro.h"
#include "common/diag.h"
#include "common/mem.h"
#include "common/opcodes.h"

AsmDefMacro *define_find(Asm *a, StrId name)
{
    for (size_t i = 0; i < a->ndefs; i++) {
        if (a->defs[i].name == name)
            return &a->defs[i];
    }
    return NULL;
}

static void free_def(AsmDefMacro *d)
{
    free(d->params);
    free(d->body);
}

/* Remove `.define` `d`. */
static void remove_def(Asm *a, AsmDefMacro *d)
{
    size_t i = (size_t)(d - a->defs);
    free_def(d);
    memmove(d, d + 1, (a->ndefs - i - 1) * sizeof *d);
    a->ndefs--;
}

void define_free_all(Asm *a)
{
    for (size_t i = 0; i < a->ndefs; i++)
        free_def(&a->defs[i]);
    free(a->defs);
    a->defs = NULL;
    a->ndefs = a->defs_cap = 0;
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

static bool ends_line(const Token *t)
{
    return t->kind == TOK_EOL || t->kind == TOK_EOF;
}

/*
 * Read the arguments of a call of `d` at `call`, the first being `*t`,
 * into `args`; leave the token after them in `*t`. False after reporting
 * an error, at the token in `*t`.
 */
static bool read_args(Asm *a, const AsmDefMacro *d, const SrcPos *call, TokenList *args,
                      Token *t)
{
    const char *name = strpool_str(&a->pool, d->name);
    for (size_t p = 0; p < d->nparams; p++) {
        TokenKind term = TOK_COMMA;
        if (t->kind == TOK_LBRACE) {
            term = TOK_RBRACE;
            define_token_source(a, t);
        }
        if (ends_line(t) || t->kind == term) {
            diag_error(ends_line(t) ? call : &t->pos, "argument %lu of '%s' is empty",
                       (unsigned long)p + 1, name);
            diag_note(&d->pos, "'%s' was defined here", name);
            return false;
        }
        do {
            add_token(&args[p], t);
            define_token_source(a, t);
        } while (t->kind != term && !ends_line(t));
        if (term == TOK_RBRACE) {
            if (ends_line(t)) {
                diag_error(&t->pos, "missing '}' in argument %lu of '%s'",
                           (unsigned long)p + 1, name);
                return false;
            }
            define_token_source(a, t);
        }
        if (p + 1 < d->nparams) {
            if (t->kind != TOK_COMMA) {
                diag_error(ends_line(t) ? call : &t->pos,
                           "'%s' takes %lu arguments, separated by commas", name,
                           (unsigned long)d->nparams);
                diag_note(&d->pos, "'%s' was defined here", name);
                return false;
            }
            define_token_source(a, t);
        }
    }
    return true;
}

/*
 * Replace `.define` `d`, used at `*tok`: start reading its replacement,
 * or after reporting an error, make `*tok` TOK_INVALID (with what was read
 * after it put back).
 */
static void replace(Asm *a, AsmDefMacro *d, Token *tok)
{
    const char *name = strpool_str(&a->pool, d->name);
    SrcPos call = tok->pos;
    Token after; /* the token after the arguments */
    memset(&after, 0, sizeof after);
    after.kind = TOK_EOF;
    TokenList *args = xcalloc(d->nparams ? d->nparams : 1, sizeof *args);
    bool ok = true;
    if (!d->complete) {
        diag_error(&call, "'%s' can't be used in its own definition", name);
        ok = false;
    } else if (a->input.nexpansions >= INPUT_MAX_EXPANSIONS) {
        diag_error(&call, "macro calls are nested more than %d deep", INPUT_MAX_EXPANSIONS);
        ok = false;
    } else if (d->nparams > 0) {
        define_token_source(a, &after);
        ok = read_args(a, d, &call, args, &after); /* adds no defines */
    }

    TokenList out = { NULL, 0, 0 };
    if (ok) {
        for (size_t i = 0; i < d->nbody; i++) {
            const Token *t = &d->body[i];
            size_t p = 0;
            while (t->kind == TOK_IDENT && p < d->nparams && d->params[p] != t->str)
                p++;
            if (t->kind == TOK_IDENT && p < d->nparams) {
                for (size_t j = 0; j < args[p].n; j++)
                    add_token(&out, &args[p].toks[j]);
            } else {
                add_token(&out, t);
            }
        }
    }
    for (size_t p = 0; p < d->nparams; p++)
        free(args[p].toks);
    free(args);

    /*
     * The token after the arguments comes after the replacement. (At the
     * end of a source, that source gives TOK_EOF again.)
     */
    if (after.kind != TOK_EOF)
        add_token(&out, &after);
    if (!ok) {
        memset(tok, 0, sizeof *tok);
        tok->kind = TOK_INVALID;
        tok->pos = call;
    }
    if (out.n > 0)
        input_push_define(&a->input, d->name, &call, out.toks, out.n);
    else
        free(out.toks);
}

void define_token_source(void *asm_, Token *tok)
{
    Asm *a = asm_;
    for (;;) {
        input_token_source(&a->input, tok);
        if (tok->kind == TOK_EOF) {
            /* A replacement (or a function's result) ends without a token of its own. */
            if (input_kind_inline(input_top(&a->input)->kind)) {
                input_pop(&a->input);
                continue;
            }
            return;
        }
        if (tok->kind != TOK_IDENT || a->defs_off || a->ndefs == 0)
            return;
        AsmDefMacro *d = define_find(a, tok->str);
        if (!d)
            return;
        replace(a, d, tok);
        if (tok->kind == TOK_INVALID)
            return;
        /* Read the replacement (which may start with another define). */
    }
}

static bool at_end_of_line(Asm *a)
{
    return ends_line(asm_cur(a));
}

static bool read_define(Asm *a);

bool define_define(Asm *a)
{
    /* Token functions in the body run where it is used, as in ca65. */
    a->funcs_off++;
    bool ok = read_define(a);
    a->funcs_off--;
    return ok;
}

/* define_define, with token functions off. */
static bool read_define(Asm *a)
{
    const Token *t = asm_cur(a);
    if (t->kind != TOK_IDENT) {
        asm_expected(a, "the name of the define");
        return false;
    }
    const char *name = strpool_str(&a->pool, t->str);
    const Opcode *op = opcode_find(name);
    if (op && op->cpu <= a->opt.cpu) {
        diag_error(&t->pos, "'%s' is an instruction, so it can't be a macro name", name);
        return false;
    }
    AsmMacro *m = macro_find(a, t->str);
    AsmDefMacro *old = define_find(a, t->str);
    if (m || old) {
        diag_error(&t->pos, "macro '%s' is already defined", name);
        diag_note(m ? &m->pos : &old->pos, "'%s' was defined here", name);
        return false;
    }

    /*
     * It is added before its body is read, so that a use of it there is
     * an error, as in ca65, rather than left to be replaced later.
     */
    a->defs = xgrow(a->defs, &a->defs_cap, a->ndefs + 1, sizeof *a->defs);
    size_t index = a->ndefs++;
    AsmDefMacro *d = &a->defs[index];
    memset(d, 0, sizeof *d);
    d->name = t->str;
    d->pos = t->pos;
    asm_advance(a);

    /* `(` straight after the name always starts the parameters, as in ca65. */
    bool ok = true;
    if (asm_cur(a)->kind == TOK_LPAREN) {
        asm_advance(a);
        size_t cap = 0;
        while (asm_cur(a)->kind == TOK_IDENT) {
            t = asm_cur(a);
            d = &a->defs[index];
            for (size_t i = 0; i < d->nparams; i++) {
                if (d->params[i] == t->str) {
                    diag_error(&t->pos, "'%s' is given twice", strpool_str(&a->pool, t->str));
                    ok = false;
                }
            }
            d->params = xgrow(d->params, &cap, d->nparams + 1, sizeof *d->params);
            d->params[d->nparams++] = t->str;
            asm_advance(a);
            if (asm_cur(a)->kind != TOK_COMMA)
                break;
            asm_advance(a);
        }
        if (ok && asm_cur(a)->kind != TOK_RPAREN) {
            asm_expected(a, "a parameter name or ')'");
            ok = false;
        }
        if (ok)
            asm_advance(a);
    }

    /* The body: the rest of the line. */
    while (ok && !at_end_of_line(a)) {
        if (asm_cur(a)->kind == TOK_INVALID) {
            ok = false; /* already reported */
            break;
        }
        d = &a->defs[index];
        d->body = xgrow(d->body, &d->body_cap, d->nbody + 1, sizeof *d->body);
        d->body[d->nbody++] = *asm_cur(a);
        asm_advance(a);
    }
    d = &a->defs[index];
    if (!ok) {
        remove_def(a, d);
        return false;
    }
    d->complete = true;
    return true;
}

bool define_undefine(Asm *a)
{
    const Token *t = asm_cur(a);
    if (t->kind != TOK_IDENT) {
        asm_expected(a, "the name of a define");
        return false;
    }
    AsmDefMacro *d = define_find(a, t->str);
    if (!d) {
        diag_error(&t->pos, "'%s' wasn't defined with '.define'", strpool_str(&a->pool, t->str));
        return false;
    }
    remove_def(a, d);
    asm_advance(a);
    return true;
}
