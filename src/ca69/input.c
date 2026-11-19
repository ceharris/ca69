#include "ca69/input.h"

#include <stdlib.h>
#include <string.h>

#include "common/fileio.h"
#include "common/mem.h"
#include "common/srcpos.h"

void input_init(InputStack *in, StrPool *pool)
{
    memset(in, 0, sizeof *in);
    in->pool = pool;
}

void input_pop(InputStack *in)
{
    InputSource *s = &in->srcs[--in->depth];
    if (s->kind == INPUT_FILE) {
        in->nfiles--;
        sb_free(&s->text);
        free(s->dir);
        free(s->map);
    } else {
        in->nexpansions--;
        if (input_kind_inline(s->kind))
            in->ninline--;
        free(s->toks);
        free(s->starts);
        free(s->body);
    }
}

InputSource *input_top(InputStack *in)
{
    return in->depth ? &in->srcs[in->depth - 1] : NULL;
}

void input_free(InputStack *in)
{
    while (in->depth)
        input_pop(in);
    free(in->srcs);
    memset(in, 0, sizeof *in);
}

static bool is_separator(char c)
{
    return c == '/' || c == '\\';
}

/* The directory part of a path, with its trailing separator; "" if none. */
static char *dir_of(const char *path)
{
    size_t len = 0;
    for (size_t i = 0; path[i]; i++) {
        if (is_separator(path[i]) || (i == 1 && path[i] == ':'))
            len = i + 1;
    }
    StrBuf sb = STRBUF_INIT;
    sb_appendn(&sb, path, len);
    return sb_detach(&sb);
}

/* Whether a path names a file without reference to a directory. */
static bool is_absolute(const char *path)
{
    if (is_separator(path[0]))
        return true;
    /* A Windows drive letter. */
    return ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) &&
           path[1] == ':';
}

void input_push(InputStack *in, const char *name, const char *text, size_t len)
{
    in->srcs = xgrow(in->srcs, &in->cap, in->depth + 1, sizeof *in->srcs);
    InputSource *f = &in->srcs[in->depth++];
    memset(f, 0, sizeof *f);
    f->kind = INPUT_FILE;
    in->nfiles++;
    sb_init(&f->text);
    sb_appendn(&f->text, text, len);
    f->dir = dir_of(name);
    scanner_init(&f->scanner, in->pool, srcfile_add(name), sb_cstr(&f->text), f->text.len);
    scanner_set_options(&f->scanner, in->scan);
}

void input_set_line_map(InputStack *in, const SrcPos *map, size_t nmap)
{
    InputSource *f = input_top(in);
    f->map = xcalloc(nmap ? nmap : 1, sizeof *f->map);
    memcpy(f->map, map, nmap * sizeof *map);
    scanner_set_line_map(&f->scanner, f->map, nmap);
}

/* A new expansion of `kind`, innermost. */
static InputSource *push_expansion(InputStack *in, InputKind kind, const SrcPos *call)
{
    in->srcs = xgrow(in->srcs, &in->cap, in->depth + 1, sizeof *in->srcs);
    InputSource *s = &in->srcs[in->depth++];
    memset(s, 0, sizeof *s);
    s->kind = kind;
    s->call = *call;
    in->nexpansions++;
    return s;
}

void input_push_tokens(InputStack *in, StrId macro, const SrcPos *call, Token *toks,
                       size_t ntoks, InputLineStart *starts, size_t nstarts)
{
    InputSource *s = push_expansion(in, INPUT_MACRO, call);
    s->toks = toks;
    s->ntoks = ntoks;
    s->macro = macro;
    s->starts = starts;
    s->nstarts = nstarts;
}

/* Make the tokens of the current pass of `.repeat` `s` from its body. */
static void fill_pass(InputSource *s)
{
    for (size_t i = 0; i < s->ntoks; i++) {
        Token *t = &s->toks[i];
        *t = s->body[i];
        if (s->counter && t->kind == TOK_IDENT && t->str == s->counter) {
            t->kind = TOK_INT;
            t->str = 0;
            t->value = s->pass;
        }
    }
    s->next = 0;
    s->next_start = 0;
}

void input_push_repeat(InputStack *in, const SrcPos *pos, Token *body, size_t ntoks,
                       InputLineStart *starts, size_t nstarts, StrId counter,
                       uint32_t passes)
{
    InputSource *s = push_expansion(in, INPUT_REPEAT, pos);
    s->body = body;
    s->toks = xcalloc(ntoks ? ntoks : 1, sizeof *s->toks);
    s->ntoks = ntoks;
    s->starts = starts;
    s->nstarts = nstarts;
    s->counter = counter;
    s->passes = passes;
    fill_pass(s);
}

bool input_next_pass(InputStack *in)
{
    InputSource *s = input_top(in);
    if (!s || s->kind != INPUT_REPEAT || s->pass + 1 >= s->passes)
        return false;
    s->pass++;
    fill_pass(s);
    return true;
}

bool input_kind_inline(InputKind kind)
{
    return kind == INPUT_DEFINE || kind == INPUT_RESULT;
}

static void push_inline(InputStack *in, InputKind kind, StrId name, const SrcPos *call,
                        Token *toks, size_t ntoks)
{
    InputSource *s = push_expansion(in, kind, call);
    s->toks = toks;
    s->ntoks = ntoks;
    s->macro = name;
    in->ninline++;
}

void input_push_define(InputStack *in, StrId name, const SrcPos *call, Token *toks,
                       size_t ntoks)
{
    push_inline(in, INPUT_DEFINE, name, call, toks, ntoks);
}

void input_push_result(InputStack *in, StrId name, const SrcPos *call, Token *toks,
                       size_t ntoks)
{
    push_inline(in, INPUT_RESULT, name, call, toks, ntoks);
}

size_t input_level(const InputStack *in)
{
    return in->depth - in->ninline;
}

/* Report the next line of file `f`, and step past its text. */
static void file_line(InputStack *in, InputSource *f)
{
    const char *text = sb_cstr(&f->text);
    size_t start = f->line_off, end = start;
    while (end < f->text.len && text[end] != '\n' && text[end] != '\r')
        end++;
    f->line_off = end;
    if (end < f->text.len && text[end] == '\r')
        f->line_off++;
    if (f->line_off < f->text.len && text[f->line_off] == '\n')
        f->line_off++;
    f->nlines++;
    InputLine line = { scanner_line_pos(&f->scanner, f->nlines), text + start, end - start };
    in->on_line(in->line_ctx, &line);
}

void input_token_source(void *stack, Token *tok)
{
    InputStack *in = stack;
    InputSource *s = &in->srcs[in->depth - 1];
    if (s->kind == INPUT_FILE) {
        scanner_next(&s->scanner, tok);
        /* A comment or a continuation may have taken lines with no token. */
        while (in->on_line && tok->kind != TOK_EOF && s->scanner.tok_line > s->nlines)
            file_line(in, s);
    } else if (s->next < s->ntoks) {
        if (in->on_line && s->next_start < s->nstarts &&
            s->starts[s->next_start].tok == s->next) {
            InputLine line = { s->starts[s->next_start++].pos, NULL, 0 };
            in->on_line(in->line_ctx, &line);
        }
        *tok = s->toks[s->next++];
    } else {
        memset(tok, 0, sizeof *tok);
        tok->kind = TOK_EOF;
        tok->pos = s->ntoks ? s->toks[s->ntoks - 1].pos : s->call;
    }
}

/* `dir` + `name` if that file exists (caller frees), otherwise NULL. */
static char *try_path(const char *dir, const char *name)
{
    StrBuf sb = STRBUF_INIT;
    sb_append(&sb, dir);
    if (sb.len && !is_separator(sb_cstr(&sb)[sb.len - 1]) && sb_cstr(&sb)[sb.len - 1] != ':')
        sb_appendc(&sb, '/');
    sb_append(&sb, name);
    if (file_exists(sb_cstr(&sb)))
        return sb_detach(&sb);
    sb_free(&sb);
    return NULL;
}

char *input_find(const InputStack *in, const char *const *dirs, size_t ndirs, const char *name)
{
    if (is_absolute(name))
        return file_exists(name) ? xstrdup(name) : NULL;
    for (size_t i = in->depth; i-- > 0;) {
        if (in->srcs[i].kind != INPUT_FILE)
            continue;
        char *path = try_path(in->srcs[i].dir, name);
        if (path)
            return path;
    }
    for (size_t i = 0; i < ndirs; i++) {
        char *path = try_path(dirs[i], name);
        if (path)
            return path;
    }
    return NULL;
}
