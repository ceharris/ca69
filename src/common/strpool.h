#ifndef CA69_STRPOOL_H
#define CA69_STRPOOL_H

#include <stddef.h>
#include <stdint.h>

/*
 * String interning. Each distinct string gets a small integer id that stays
 * valid for the lifetime of the pool. Id 0 is always the empty string.
 * Strings may contain NUL bytes when interned with an explicit length; the
 * stored copy is always NUL-terminated as well.
 */

typedef uint32_t StrId;

typedef struct StrPoolEntry {
    char *str;
    size_t len;
    uint32_t hash;
} StrPoolEntry;

typedef struct StrPool {
    StrPoolEntry *entries; /* indexed by id */
    size_t count;
    size_t cap;
    uint32_t *slots; /* hash table: id + 1, or 0 for an empty slot */
    size_t nslots;   /* power of two */
} StrPool;

void strpool_init(StrPool *pool);
void strpool_free(StrPool *pool);

StrId strpool_intern(StrPool *pool, const char *s);
StrId strpool_intern_n(StrPool *pool, const char *s, size_t len);

const char *strpool_str(const StrPool *pool, StrId id);
size_t strpool_len(const StrPool *pool, StrId id);
size_t strpool_count(const StrPool *pool);

#endif
