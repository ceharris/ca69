#include "common/libfile.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/fileio.h"
#include "common/mem.h"
#include "common/objfile.h"
#include "common/strpool.h"

/* Section ids (docs/LIBRARY.md). */
enum {
    SEC_STRINGS = 1,
    SEC_MEMBERS = 2,
    SEC_CONTENTS = 3,
    SEC_COUNT = 3
};

static const char *const section_names[SEC_COUNT + 1] = {
    NULL, "strings", "members", "contents",
};

/* The smallest object file: its header. */
#define MIN_OBJECT_SIZE 12

void lib_init(LibFile *lib)
{
    memset(lib, 0, sizeof *lib);
}

static void free_member(LibMember *m)
{
    free(m->name);
    free(m->data);
    for (size_t i = 0; i < m->nexports; i++)
        free(m->exports[i]);
    free(m->exports);
}

void lib_free(LibFile *lib)
{
    for (size_t i = 0; i < lib->nmembers; i++)
        free_member(&lib->members[i]);
    free(lib->members);
    lib_init(lib);
}

bool lib_is_library(const uint8_t *data, size_t len)
{
    return len >= 4 && memcmp(data, "CL69", 4) == 0;
}

const char *lib_member_name(const char *path)
{
    const char *name = path;
    for (const char *p = path; *p; p++) {
        if (*p == '/' || *p == '\\')
            name = p + 1;
    }
    return name;
}

size_t lib_find(const LibFile *lib, const char *name)
{
    size_t i = 0;
    while (i < lib->nmembers && strcmp(lib->members[i].name, name) != 0)
        i++;
    return i;
}

bool lib_add(LibFile *lib, const char *name, const uint8_t *data, size_t size,
             const char *what)
{
    ObjFile obj;
    obj_init(&obj);
    if (!obj_decode(&obj, what, data, size)) {
        obj_free(&obj);
        return false;
    }
    LibMember m;
    m.name = xstrdup(name);
    m.data = xmalloc(size ? size : 1);
    memcpy(m.data, data, size);
    m.size = size;
    m.nexports = obj.nexports;
    m.exports = xmalloc((obj.nexports ? obj.nexports : 1) * sizeof *m.exports);
    for (size_t i = 0; i < obj.nexports; i++)
        m.exports[i] = xstrdup(strpool_str(&obj.pool, obj.exports[i].name));
    obj_free(&obj);

    size_t i = lib_find(lib, name);
    if (i < lib->nmembers) {
        free_member(&lib->members[i]);
    } else {
        lib->members = xgrow(lib->members, &lib->members_cap, lib->nmembers + 1,
                             sizeof *lib->members);
        lib->nmembers++;
    }
    lib->members[i] = m;
    return true;
}

bool lib_remove(LibFile *lib, const char *name)
{
    size_t i = lib_find(lib, name);
    if (i == lib->nmembers)
        return false;
    free_member(&lib->members[i]);
    memmove(&lib->members[i], &lib->members[i + 1],
            (lib->nmembers - i - 1) * sizeof *lib->members);
    lib->nmembers--;
    return true;
}

/* ---- Encoding ---- */

static void put_u16(StrBuf *out, uint16_t v)
{
    sb_appendc(out, (char)(v & 0xFF));
    sb_appendc(out, (char)(v >> 8));
}

static void put_u32(StrBuf *out, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        sb_appendc(out, (char)((v >> (8 * i)) & 0xFF));
}

static void put_string(StrPool *strings, StrBuf *out, const char *s)
{
    put_u32(out, strpool_intern(strings, s));
}

void lib_encode(const LibFile *lib, StrBuf *out)
{
    StrPool strings;
    strpool_init(&strings);
    StrBuf sec[SEC_COUNT + 1];
    for (int i = 0; i <= SEC_COUNT; i++)
        sb_init(&sec[i]);

    /* The members, with their objects end to end in the contents. */
    put_u32(&sec[SEC_MEMBERS], (uint32_t)lib->nmembers);
    for (size_t i = 0; i < lib->nmembers; i++) {
        const LibMember *m = &lib->members[i];
        StrBuf *s = &sec[SEC_MEMBERS];
        put_string(&strings, s, m->name);
        put_u32(s, (uint32_t)sec[SEC_CONTENTS].len);
        put_u32(s, (uint32_t)m->size);
        put_u32(s, (uint32_t)m->nexports);
        for (size_t j = 0; j < m->nexports; j++)
            put_string(&strings, s, m->exports[j]);
        sb_appendn(&sec[SEC_CONTENTS], (const char *)m->data, m->size);
    }

    size_t n = strpool_count(&strings);
    put_u32(&sec[SEC_STRINGS], (uint32_t)n);
    for (size_t i = 0; i < n; i++) {
        size_t len = strpool_len(&strings, (StrId)i);
        put_u32(&sec[SEC_STRINGS], (uint32_t)len);
        sb_appendn(&sec[SEC_STRINGS], strpool_str(&strings, (StrId)i), len);
    }

    sb_appendn(out, "CL69", 4);
    put_u16(out, LIB_MAJOR);
    put_u16(out, LIB_MINOR);
    put_u32(out, SEC_COUNT);
    uint32_t offset = 12 + 12 * SEC_COUNT;
    for (int i = 1; i <= SEC_COUNT; i++) {
        put_u32(out, (uint32_t)i);
        put_u32(out, offset);
        put_u32(out, (uint32_t)sec[i].len);
        offset += (uint32_t)sec[i].len;
    }
    for (int i = 1; i <= SEC_COUNT; i++)
        sb_appendn(out, sb_cstr(&sec[i]), sec[i].len);

    for (int i = 0; i <= SEC_COUNT; i++)
        sb_free(&sec[i]);
    strpool_free(&strings);
}

bool lib_write(const LibFile *lib, const char *path)
{
    StrBuf data = STRBUF_INIT;
    lib_encode(lib, &data);
    bool ok = write_file(path, sb_cstr(&data), data.len);
    sb_free(&data);
    return ok;
}

/* ---- Decoding ---- */

typedef struct LibString {
    const char *p;     /* in the file's data; not terminated */
    uint32_t len;
} LibString;

typedef struct Decoder {
    const char *name;
    LibFile *lib;
    const uint8_t *p;  /* the section being read */
    const uint8_t *end;
    const char *section;
    bool failed;
    LibString *strings;
    size_t nstrings;
    const uint8_t *contents;
    size_t contents_size;
} Decoder;

/* Report the first problem found. */
CA69_PRINTF(2, 3) static void bad(Decoder *d, const char *fmt, ...)
{
    if (d->failed)
        return;
    d->failed = true;
    StrBuf sb = STRBUF_INIT;
    va_list ap;
    va_start(ap, fmt);
    sb_vprintf(&sb, fmt, ap);
    va_end(ap);
    diag_error(NULL, "%s: not a valid library: %s", d->name, sb_cstr(&sb));
    sb_free(&sb);
}

static size_t remaining(const Decoder *d)
{
    return (size_t)(d->end - d->p);
}

/* Whether `n` more bytes are there; reports it if not. */
static bool have(Decoder *d, size_t n)
{
    if (d->failed)
        return false;
    if (remaining(d) < n) {
        bad(d, "the %s section ends too soon", d->section);
        return false;
    }
    return true;
}

static uint32_t get_bytes(Decoder *d, int n)
{
    if (!have(d, (size_t)n))
        return 0;
    uint32_t v = 0;
    for (int i = 0; i < n; i++)
        v |= (uint32_t)d->p[i] << (8 * i);
    d->p += n;
    return v;
}

static uint16_t get_u16(Decoder *d)
{
    return (uint16_t)get_bytes(d, 2);
}

static uint32_t get_u32(Decoder *d)
{
    return get_bytes(d, 4);
}

/*
 * A count of entries, each at least `min_size` bytes: a count the section
 * can't hold is reported before anything is allocated for it.
 */
static uint32_t get_count(Decoder *d, size_t min_size)
{
    uint32_t n = get_u32(d);
    if (!d->failed && n > remaining(d) / min_size) {
        bad(d, "the %s section ends too soon", d->section);
        return 0;
    }
    return n;
}

/* A name: a string that isn't empty, as a new C string; NULL after a problem. */
static char *get_name(Decoder *d, const char *what)
{
    uint32_t i = get_u32(d);
    if (d->failed)
        return NULL;
    if (i >= d->nstrings) {
        bad(d, "string %lu doesn't exist", (unsigned long)i);
        return NULL;
    }
    if (d->strings[i].len == 0) {
        bad(d, "%s with an empty name", what);
        return NULL;
    }
    return xstrndup(d->strings[i].p, d->strings[i].len);
}

static void decode_strings(Decoder *d)
{
    uint32_t n = get_count(d, 4);
    d->strings = xmalloc((n ? n : 1) * sizeof *d->strings);
    for (uint32_t i = 0; i < n && !d->failed; i++) {
        uint32_t len = get_u32(d);
        if (!have(d, len))
            return;
        if (memchr(d->p, 0, len)) {
            bad(d, "string %lu contains a NUL byte", (unsigned long)i);
            return;
        }
        d->strings[d->nstrings].p = (const char *)d->p;
        d->strings[d->nstrings].len = len;
        d->nstrings++;
        d->p += len;
    }
}

/* Whether member `m`'s bytes overlap another's before it. */
static const LibMember *overlapping(const Decoder *d, size_t m, const uint32_t *offsets)
{
    const LibFile *lib = d->lib;
    uint64_t start = offsets[m], end = start + lib->members[m].size;
    for (size_t i = 0; i < m; i++) {
        uint64_t s = offsets[i], e = s + lib->members[i].size;
        if (start < e && s < end)
            return &lib->members[i];
    }
    return NULL;
}

static void decode_members(Decoder *d)
{
    LibFile *lib = d->lib;
    uint32_t n = get_count(d, 16);
    uint32_t *offsets = xmalloc((n ? n : 1) * sizeof *offsets);
    for (uint32_t i = 0; i < n && !d->failed; i++) {
        char *name = get_name(d, "a member");
        uint32_t offset = get_u32(d);
        uint32_t size = get_u32(d);
        uint32_t nexports = get_count(d, 4);
        if (d->failed) {
            free(name);
            break;
        }
        if (strchr(name, '/') || strchr(name, '\\')) {
            bad(d, "member name '%s' has a '/' or '\\'", name);
            free(name);
            break;
        }
        if (lib_find(lib, name) < lib->nmembers) {
            bad(d, "there are two members named '%s'", name);
            free(name);
            break;
        }
        LibMember *m = xgrow(lib->members, &lib->members_cap, lib->nmembers + 1,
                             sizeof *lib->members);
        lib->members = m;
        m = &lib->members[lib->nmembers++];
        memset(m, 0, sizeof *m);
        m->name = name;
        m->size = size;
        m->exports = xmalloc((nexports ? nexports : 1) * sizeof *m->exports);
        for (uint32_t j = 0; j < nexports && !d->failed; j++) {
            char *e = get_name(d, "an export");
            if (!e)
                break;
            for (size_t k = 0; k < m->nexports && !d->failed; k++) {
                if (strcmp(m->exports[k], e) == 0)
                    bad(d, "member '%s' exports '%s' twice", name, e);
            }
            m->exports[m->nexports++] = e;
        }
        if (d->failed)
            break;
        if (size < MIN_OBJECT_SIZE) {
            bad(d, "member '%s' is too small to be an object file", name);
            break;
        }
        if ((uint64_t)offset + size > d->contents_size) {
            bad(d, "member '%s' is outside the contents section", name);
            break;
        }
        offsets[i] = offset;
        const LibMember *other = overlapping(d, i, offsets);
        if (other) {
            bad(d, "members '%s' and '%s' overlap", other->name, name);
            break;
        }
        m->data = xmalloc(size);
        memcpy(m->data, d->contents + offset, size);
    }
    free(offsets);
}

bool lib_decode(LibFile *lib, const char *name, const uint8_t *data, size_t len)
{
    Decoder d;
    memset(&d, 0, sizeof d);
    d.name = name;
    d.lib = lib;
    d.p = data;
    d.end = data + len;
    d.section = "header";

    if (len < 12 || !lib_is_library(data, len)) {
        bad(&d, "it doesn't start with the ca69 library header");
        return false;
    }
    d.p += 4;
    uint16_t major = get_u16(&d);
    uint16_t minor = get_u16(&d);
    if (major != LIB_MAJOR) {
        bad(&d, "it is version %u.%u, and only version %d.x is supported", major, minor,
            LIB_MAJOR);
        return false;
    }

    /* The directory. */
    d.section = "directory";
    uint32_t nsections = get_count(&d, 12);
    const uint8_t *start[SEC_COUNT + 1] = { NULL };
    size_t size[SEC_COUNT + 1] = { 0 };
    for (uint32_t i = 0; i < nsections && !d.failed; i++) {
        uint32_t id = get_u32(&d);
        uint32_t offset = get_u32(&d);
        uint32_t n = get_u32(&d);
        if (d.failed)
            break;
        if ((uint64_t)offset + n > len) {
            bad(&d, "section %lu is outside the file", (unsigned long)id);
            break;
        }
        if (id < 1 || id > SEC_COUNT)
            continue; /* from a later minor version */
        if (start[id]) {
            bad(&d, "the %s section appears twice", section_names[id]);
            break;
        }
        start[id] = data + offset;
        size[id] = n;
    }
    d.contents = start[SEC_CONTENTS];
    d.contents_size = size[SEC_CONTENTS];

    /* The strings, then the members (the contents are read through them). */
    static const int order[2] = { SEC_STRINGS, SEC_MEMBERS };
    static void (*const decoders[2])(Decoder *) = { decode_strings, decode_members };
    for (int i = 0; i < 2 && !d.failed; i++) {
        int id = order[i];
        static const uint8_t empty[4] = { 0, 0, 0, 0 }; /* an absent section: no entries */
        d.p = start[id] ? start[id] : empty;
        d.end = start[id] ? start[id] + size[id] : empty + sizeof empty;
        d.section = section_names[id];
        decoders[i](&d);
        if (!d.failed && d.p != d.end)
            bad(&d, "the %s section has bytes left over", d.section);
    }

    free(d.strings);
    return !d.failed;
}

bool lib_read(LibFile *lib, const char *path)
{
    StrBuf data = STRBUF_INIT;
    bool ok = read_file(path, &data) &&
              lib_decode(lib, path, (const uint8_t *)sb_cstr(&data), data.len);
    sb_free(&data);
    return ok;
}
