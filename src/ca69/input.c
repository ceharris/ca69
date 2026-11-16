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

static void pop(InputStack *in)
{
    InputFile *f = &in->files[--in->depth];
    sb_free(&f->text);
    free(f->dir);
}

void input_free(InputStack *in)
{
    while (in->depth)
        pop(in);
    free(in->files);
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
    in->files = xgrow(in->files, &in->cap, in->depth + 1, sizeof *in->files);
    InputFile *f = &in->files[in->depth++];
    memset(f, 0, sizeof *f);
    sb_init(&f->text);
    sb_appendn(&f->text, text, len);
    f->dir = dir_of(name);
    scanner_init(&f->scanner, in->pool, srcfile_add(name), sb_cstr(&f->text), f->text.len);
}

void input_token_source(void *stack, Token *tok)
{
    InputStack *in = stack;
    for (;;) {
        scanner_next(&in->files[in->depth - 1].scanner, tok);
        if (tok->kind != TOK_EOF || in->depth == 1)
            return;
        pop(in);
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
        char *path = try_path(in->files[i].dir, name);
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
