#ifndef CA69_STRBUF_H
#define CA69_STRBUF_H

#include <stdarg.h>
#include <stddef.h>

#include "common/compiler.h"

/* A growable, always NUL-terminated string buffer. */
typedef struct StrBuf {
    char *data;
    size_t len;
    size_t cap;
} StrBuf;

#define STRBUF_INIT { NULL, 0, 0 }

void sb_init(StrBuf *sb);
void sb_free(StrBuf *sb);
void sb_clear(StrBuf *sb);
void sb_reserve(StrBuf *sb, size_t extra);

void sb_append(StrBuf *sb, const char *s);
void sb_appendn(StrBuf *sb, const char *s, size_t n);
void sb_appendc(StrBuf *sb, char c);
void sb_printf(StrBuf *sb, const char *fmt, ...) CA69_PRINTF(2, 3);
void sb_vprintf(StrBuf *sb, const char *fmt, va_list ap) CA69_PRINTF(2, 0);

/* The buffer contents; never NULL, even for an empty buffer. */
const char *sb_cstr(const StrBuf *sb);

/* Take ownership of the contents (caller frees); the buffer becomes empty. */
char *sb_detach(StrBuf *sb);

#endif
