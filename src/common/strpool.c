#include "common/strpool.h"

#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "common/mem.h"

/* FNV-1a */
static uint32_t hash_bytes(const char *s, size_t len)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; i++) {
        h ^= (unsigned char)s[i];
        h *= 16777619u;
    }
    return h;
}

static void rehash(StrPool *pool, size_t nslots)
{
    free(pool->slots);
    pool->slots = xcalloc(nslots, sizeof *pool->slots);
    pool->nslots = nslots;
    for (size_t id = 0; id < pool->count; id++) {
        size_t i = pool->entries[id].hash & (nslots - 1);
        while (pool->slots[i] != 0)
            i = (i + 1) & (nslots - 1);
        pool->slots[i] = (uint32_t)(id + 1);
    }
}

void strpool_init(StrPool *pool)
{
    pool->entries = NULL;
    pool->count = 0;
    pool->cap = 0;
    pool->slots = NULL;
    pool->nslots = 0;
    rehash(pool, 64);
    StrId empty = strpool_intern_n(pool, "", 0);
    assert(empty == 0);
    (void)empty;
}

void strpool_free(StrPool *pool)
{
    for (size_t i = 0; i < pool->count; i++)
        free(pool->entries[i].str);
    free(pool->entries);
    free(pool->slots);
    pool->entries = NULL;
    pool->slots = NULL;
    pool->count = pool->cap = pool->nslots = 0;
}

StrId strpool_intern(StrPool *pool, const char *s)
{
    return strpool_intern_n(pool, s, strlen(s));
}

StrId strpool_intern_n(StrPool *pool, const char *s, size_t len)
{
    uint32_t h = hash_bytes(s, len);
    size_t mask = pool->nslots - 1;
    size_t i = h & mask;
    while (pool->slots[i] != 0) {
        const StrPoolEntry *e = &pool->entries[pool->slots[i] - 1];
        if (e->hash == h && e->len == len && memcmp(e->str, s, len) == 0)
            return pool->slots[i] - 1;
        i = (i + 1) & mask;
    }

    StrId id = (StrId)pool->count;
    pool->entries = xgrow(pool->entries, &pool->cap, pool->count + 1, sizeof *pool->entries);
    StrPoolEntry *e = &pool->entries[pool->count++];
    e->str = xmalloc(len + 1);
    memcpy(e->str, s, len);
    e->str[len] = '\0';
    e->len = len;
    e->hash = h;

    /* Keep the load factor at or below 1/2. */
    if (pool->count * 2 > pool->nslots)
        rehash(pool, pool->nslots * 2);
    else
        pool->slots[i] = id + 1;
    return id;
}

const char *strpool_str(const StrPool *pool, StrId id)
{
    assert(id < pool->count);
    return pool->entries[id].str;
}

size_t strpool_len(const StrPool *pool, StrId id)
{
    assert(id < pool->count);
    return pool->entries[id].len;
}

size_t strpool_count(const StrPool *pool)
{
    return pool->count;
}
