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
    if (s->is_file) {
        in->nfiles--;
        sb_free(&s->text);
        free(s->dir);
    } else {
        in->nexpansions--;
        free(s->toks);
        free(s->starts);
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
    f->is_file = true;
    in->nfiles++;
    sb_init(&f->text);
    sb_appendn(&f->text, text, len);
    f->dir = dir_of(name);
    scanner_init(&f->scanner, in->pool, srcfile_add(name), sb_cstr(&f->text), f->text.len);
}

void input_push_tokens(InputStack *in, StrId macro, const SrcPos *call, Token *toks,
                       size_t ntoks, InputLineStart *starts, size_t nstarts)
{
    in->srcs = xgrow(in->srcs, &in->cap, in->depth + 1, sizeof *in->srcs);
    InputSource *s = &in->srcs[in->depth++];
    memset(s, 0, sizeof *s);
    s->toks = toks;
    s->ntoks = ntoks;
    s->macro = macro;
    s->call = *call;
    s->starts = starts;
    s->nstarts = nstarts;
    in->nexpansions++;
}

/* Report the line of file `f` that starts with `tok`, and step past its text. */
static void file_line(InputStack *in, InputSource *f, const Token *tok)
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
    InputLine line = { { tok->pos.file, tok->pos.line, 0 }, text + start, end - start };
    in->on_line(in->line_ctx, &line);
}

void input_token_source(void *stack, Token *tok)
{
    InputStack *in = stack;
    InputSource *s = &in->srcs[in->depth - 1];
    if (s->is_file) {
        scanner_next(&s->scanner, tok);
        if (in->on_line && tok->kind != TOK_EOF && tok->pos.line > s->nlines)
            file_line(in, s, tok);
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
        if (!in->srcs[i].is_file)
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
