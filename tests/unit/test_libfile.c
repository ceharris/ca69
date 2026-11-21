/* Tests for libraries (libfile): the model, encoding and decoding. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/libfile.h"
#include "common/mem.h"
#include "common/objfile.h"
#include "test.h"

static unsigned errors;
static char *last_error;

static void capture_sink(const Diag *d, void *ctx)
{
    (void)ctx;
    if (d->severity < DIAG_ERROR)
        return;
    errors++;
    free(last_error);
    last_error = xstrdup(d->message);
}

static void capture(void)
{
    errors = 0;
    free(last_error);
    last_error = NULL;
    diag_set_sink(capture_sink, NULL);
}

static void release(void)
{
    diag_set_sink(NULL, NULL);
}

/* An object file exporting the names given (NULL-terminated), encoded. */
static void make_object(StrBuf *out, const char *const *exports)
{
    ObjFile obj;
    obj_init(&obj);
    uint8_t code[2] = { 0x12, 0x39 };
    obj_add_segment(&obj, "CODE", OBJ_ADDR_ABSOLUTE, 1, code, 2);
    for (uint32_t i = 0; exports[i]; i++)
        obj_add_export(&obj, exports[i], OBJ_ADDR_ABSOLUTE, OBJ_EXPORT_LABEL,
                       expr_binary(SRCPOS_NONE, OP_ADD, expr_segment(SRCPOS_NONE, 0),
                                   expr_const(SRCPOS_NONE, (int32_t)i)),
                       &SRCPOS_NONE);
    sb_clear(out);
    CHECK(obj_encode(&obj, out));
    obj_free(&obj);
}

static bool add(LibFile *lib, const char *name, const char *const *exports)
{
    StrBuf obj = STRBUF_INIT;
    make_object(&obj, exports);
    bool ok = lib_add(lib, name, (const uint8_t *)sb_cstr(&obj), obj.len, name);
    sb_free(&obj);
    return ok;
}

static bool decode(LibFile *lib, const StrBuf *data)
{
    lib_init(lib);
    return lib_decode(lib, "test.lib", (const uint8_t *)sb_cstr(data), data->len);
}

static void test_member_name(void)
{
    CHECK_STR_EQ(lib_member_name("puts.o"), "puts.o");
    CHECK_STR_EQ(lib_member_name("lib/puts.o"), "puts.o");
    CHECK_STR_EQ(lib_member_name("a/b\\puts.o"), "puts.o");
    CHECK_STR_EQ(lib_member_name("c:\\obj\\puts.o"), "puts.o");
    CHECK_STR_EQ(lib_member_name("obj/"), "");
}

/* Members are added at the end, replaced in their places, and removed. */
static void test_members(void)
{
    static const char *const one[] = { "putc", NULL };
    static const char *const two[] = { "puts", "newline", NULL };
    static const char *const none[] = { NULL };
    LibFile lib;
    lib_init(&lib);
    CHECK(add(&lib, "putc.o", one));
    CHECK(add(&lib, "puts.o", one));
    CHECK(add(&lib, "none.o", none));
    CHECK(add(&lib, "puts.o", two));
    CHECK_INT_EQ(lib.nmembers, 3);
    CHECK_STR_EQ(lib.members[0].name, "putc.o");
    CHECK_STR_EQ(lib.members[1].name, "puts.o");
    CHECK_INT_EQ(lib.members[1].nexports, 2);
    CHECK_STR_EQ(lib.members[1].exports[0], "puts");
    CHECK_STR_EQ(lib.members[1].exports[1], "newline");
    CHECK_INT_EQ(lib.members[2].nexports, 0);
    CHECK_INT_EQ(lib_find(&lib, "none.o"), 2);
    CHECK_INT_EQ(lib_find(&lib, "getc.o"), 3);

    CHECK(lib_remove(&lib, "puts.o"));
    CHECK(!lib_remove(&lib, "puts.o"));
    CHECK_INT_EQ(lib.nmembers, 2);
    CHECK_STR_EQ(lib.members[1].name, "none.o");

    /* What isn't an object is refused, and the library is unchanged. */
    capture();
    CHECK(!lib_add(&lib, "putc.o", (const uint8_t *)"CL69\1\0\0\0\0\0\0\0", 12, "x.lib"));
    release();
    CHECK_INT_EQ(errors, 1);
    CHECK(last_error && strstr(last_error, "x.lib: not a valid object file"));
    CHECK_INT_EQ(lib.nmembers, 2);
    CHECK_INT_EQ(lib.members[0].nexports, 1);
    lib_free(&lib);
}

static void test_round_trip(void)
{
    static const char *const one[] = { "putc", NULL };
    static const char *const two[] = { "puts", "newline", NULL };
    static const char *const none[] = { NULL };
    LibFile lib;
    lib_init(&lib);
    CHECK(add(&lib, "putc.o", one));
    CHECK(add(&lib, "puts.o", two));
    CHECK(add(&lib, "none.o", none));
    StrBuf enc = STRBUF_INIT;
    lib_encode(&lib, &enc);
    CHECK(lib_is_library((const uint8_t *)sb_cstr(&enc), enc.len));

    LibFile back;
    CHECK(decode(&back, &enc));
    CHECK_INT_EQ(back.nmembers, 3);
    for (size_t i = 0; i < lib.nmembers && i < back.nmembers; i++) {
        const LibMember *a = &lib.members[i], *b = &back.members[i];
        CHECK_STR_EQ(b->name, a->name);
        CHECK_INT_EQ(b->size, a->size);
        CHECK(memcmp(a->data, b->data, a->size) == 0);
        CHECK_INT_EQ(b->nexports, a->nexports);
        for (size_t j = 0; j < a->nexports && j < b->nexports; j++)
            CHECK_STR_EQ(b->exports[j], a->exports[j]);
    }
    StrBuf again = STRBUF_INIT;
    lib_encode(&back, &again);
    CHECK_INT_EQ(again.len, enc.len);
    CHECK(memcmp(sb_cstr(&again), sb_cstr(&enc), enc.len) == 0);

    /* An empty library. */
    LibFile empty;
    lib_init(&empty);
    sb_clear(&enc);
    lib_encode(&empty, &enc);
    lib_free(&back);
    CHECK(decode(&back, &enc));
    CHECK_INT_EQ(back.nmembers, 0);

    lib_free(&back);
    lib_free(&lib);
    sb_free(&enc);
    sb_free(&again);
}

static uint32_t u32_at(const StrBuf *sb, size_t offset)
{
    const uint8_t *p = (const uint8_t *)sb_cstr(sb) + offset;
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

/* The example in docs/LIBRARY.md: one member of 300 bytes, exporting used. */
static void test_layout(void)
{
    LibFile lib;
    lib_init(&lib);
    lib.members = xmalloc(sizeof *lib.members);
    lib.nmembers = lib.members_cap = 1;
    LibMember *m = &lib.members[0];
    m->name = xstrdup("l1.o");
    m->size = 300;
    m->data = xcalloc(300, 1);
    m->exports = xmalloc(sizeof *m->exports);
    m->exports[0] = xstrdup("used");
    m->nexports = 1;

    StrBuf enc = STRBUF_INIT;
    lib_encode(&lib, &enc);
    CHECK_INT_EQ(enc.len, 396);
    CHECK(memcmp(sb_cstr(&enc), "CL69\1\0\0\0\3\0\0\0", 12) == 0);
    /* The directory: strings at 48 (24 bytes), members at 72 (24), contents at 96. */
    CHECK_INT_EQ(u32_at(&enc, 12), 1);
    CHECK_INT_EQ(u32_at(&enc, 16), 48);
    CHECK_INT_EQ(u32_at(&enc, 20), 24);
    CHECK_INT_EQ(u32_at(&enc, 24), 2);
    CHECK_INT_EQ(u32_at(&enc, 28), 72);
    CHECK_INT_EQ(u32_at(&enc, 32), 24);
    CHECK_INT_EQ(u32_at(&enc, 36), 3);
    CHECK_INT_EQ(u32_at(&enc, 40), 96);
    CHECK_INT_EQ(u32_at(&enc, 44), 300);
    CHECK(memcmp(sb_cstr(&enc) + 48, "\3\0\0\0\0\0\0\0\4\0\0\0l1.o\4\0\0\0used", 24) == 0);
    CHECK_INT_EQ(u32_at(&enc, 72), 1);   /* one member */
    CHECK_INT_EQ(u32_at(&enc, 76), 1);   /* l1.o */
    CHECK_INT_EQ(u32_at(&enc, 80), 0);   /* at offset 0 */
    CHECK_INT_EQ(u32_at(&enc, 84), 300); /* 300 bytes */
    CHECK_INT_EQ(u32_at(&enc, 88), 1);   /* one export */
    CHECK_INT_EQ(u32_at(&enc, 92), 2);   /* used */
    sb_free(&enc);
    lib_free(&lib);
}

static void check_rejected_(const StrBuf *data, const char *fragment, int line)
{
    LibFile lib;
    capture();
    bool ok = decode(&lib, data);
    release();
    if (ok)
        test_fail_(__FILE__, line, "decoded, expected \"%s\"", fragment);
    else if (errors != 1 || !last_error || !strstr(last_error, fragment))
        test_fail_(__FILE__, line, "%u errors, last \"%s\", expected \"%s\"", errors,
                   last_error ? last_error : "", fragment);
    lib_free(&lib);
}

#define CHECK_REJECTED(data, fragment) check_rejected_((data), (fragment), __LINE__)

static void append32(StrBuf *sb, uint32_t v)
{
    for (int i = 0; i < 4; i++)
        sb_appendc(sb, (char)((v >> (8 * i)) & 0xFF));
}

static void test_versions(void)
{
    LibFile lib;
    lib_init(&lib);
    StrBuf enc = STRBUF_INIT;
    lib_encode(&lib, &enc);

    enc.data[6] = 7; /* a later minor version is fine */
    CHECK(decode(&lib, &enc));
    lib_free(&lib);
    enc.data[4] = 2;
    CHECK_REJECTED(&enc, "test.lib: not a valid library: it is version 2.7, and only version "
                         "1.x is supported");
    enc.data[4] = 1;
    enc.data[1] = 'A';
    CHECK_REJECTED(&enc, "it doesn't start with the ca69 library header");
    sb_free(&enc);
}

/* A library made of the given sections (id, then contents), in order. */
typedef struct Section {
    uint32_t id;
    StrBuf data;
} Section;

static void make_file(StrBuf *out, Section *secs, int n)
{
    sb_clear(out);
    sb_appendn(out, "CL69\1\0\0\0", 8);
    append32(out, (uint32_t)n);
    uint32_t offset = 12 + 12 * (uint32_t)n;
    for (int i = 0; i < n; i++) {
        append32(out, secs[i].id);
        append32(out, offset);
        append32(out, (uint32_t)secs[i].data.len);
        offset += (uint32_t)secs[i].data.len;
    }
    for (int i = 0; i < n; i++)
        sb_appendn(out, sb_cstr(&secs[i].data), secs[i].data.len);
}

/* Strings "a.o", "b.o", "x", "", "d/a.o". */
static void strings(StrBuf *s)
{
    static const char *const names[] = { "a.o", "b.o", "x", "", "d/a.o" };
    sb_clear(s);
    append32(s, 5);
    for (int i = 0; i < 5; i++) {
        append32(s, (uint32_t)strlen(names[i]));
        sb_append(s, names[i]);
    }
}

/* A member entry: name string, offset, size, then the export strings. */
static void member(StrBuf *s, uint32_t name, uint32_t offset, uint32_t size, int nexports,
                   uint32_t e1, uint32_t e2)
{
    append32(s, name);
    append32(s, offset);
    append32(s, size);
    append32(s, (uint32_t)nexports);
    if (nexports > 0)
        append32(s, e1);
    if (nexports > 1)
        append32(s, e2);
}

static void test_bad_files(void)
{
    Section secs[4];
    for (int i = 0; i < 4; i++)
        sb_init(&secs[i].data);
    secs[0].id = 1;
    secs[1].id = 2;
    secs[2].id = 3;
    secs[3].id = 9; /* unknown: skipped */
    StrBuf file = STRBUF_INIT;
    StrBuf *str = &secs[0].data, *mem = &secs[1].data, *con = &secs[2].data;
    strings(str);
    for (int i = 0; i < 40; i++)
        sb_appendc(con, (char)i);
    sb_append(&secs[3].data, "later");

    /* Well formed: a.o at 0 (12 bytes, exports x), b.o at 12 (20 bytes). */
    append32(mem, 2);
    member(mem, 0, 0, 12, 1, 2, 0);
    member(mem, 1, 12, 20, 0, 0, 0);
    make_file(&file, secs, 4);
    LibFile lib;
    CHECK(decode(&lib, &file));
    CHECK_INT_EQ(lib.nmembers, 2);
    CHECK_INT_EQ(lib.members[1].size, 20);
    CHECK_INT_EQ(lib.members[1].data[0], 12);
    CHECK_STR_EQ(lib.members[0].exports[0], "x");
    lib_free(&lib);

    /* The members' problems. */
    struct {
        uint32_t name, offset, size;
        int nexports;
        uint32_t e1, e2;
        const char *error;
    } cases[] = {
        { 3, 0, 12, 0, 0, 0, "a member with an empty name" },
        { 4, 0, 12, 0, 0, 0, "member name 'd/a.o' has a '/' or '\\'" },
        { 0, 0, 12, 0, 0, 0, "there are two members named 'a.o'" },
        { 1, 12, 12, 1, 3, 0, "an export with an empty name" },
        { 1, 12, 12, 2, 2, 2, "member 'b.o' exports 'x' twice" },
        { 1, 12, 11, 0, 0, 0, "member 'b.o' is too small to be an object file" },
        { 1, 30, 12, 0, 0, 0, "member 'b.o' is outside the contents section" },
        { 1, 6, 12, 0, 0, 0, "members 'a.o' and 'b.o' overlap" },
        { 7, 12, 12, 0, 0, 0, "string 7 doesn't exist" },
    };
    for (size_t i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        sb_clear(mem);
        append32(mem, 2);
        member(mem, 0, 0, 12, 0, 0, 0);
        member(mem, cases[i].name, cases[i].offset, cases[i].size, cases[i].nexports,
               cases[i].e1, cases[i].e2);
        make_file(&file, secs, 3);
        CHECK_REJECTED(&file, cases[i].error);
    }

    /* The sections' problems. */
    sb_clear(mem);
    append32(mem, 1);
    member(mem, 0, 0, 12, 0, 0, 0);
    sb_appendc(mem, 0);
    make_file(&file, secs, 3);
    CHECK_REJECTED(&file, "the members section has bytes left over");
    sb_clear(mem);
    append32(mem, 1000);
    make_file(&file, secs, 3);
    CHECK_REJECTED(&file, "the members section ends too soon");
    sb_clear(mem);
    append32(mem, 1);
    member(mem, 0, 0, 12, 0, 0, 0);
    secs[2].id = 1;
    make_file(&file, secs, 3);
    CHECK_REJECTED(&file, "the strings section appears twice");
    secs[2].id = 3;
    make_file(&file, secs, 2); /* no contents */
    CHECK_REJECTED(&file, "member 'a.o' is outside the contents section");
    make_file(&file, secs, 3);
    file.len -= 1;
    CHECK_REJECTED(&file, "section 3 is outside the file");
    sb_clear(str);
    append32(str, 1);
    append32(str, 3);
    sb_appendn(str, "a\0b", 3);
    make_file(&file, secs, 3);
    CHECK_REJECTED(&file, "string 0 contains a NUL byte");

    for (int i = 0; i < 4; i++)
        sb_free(&secs[i].data);
    sb_free(&file);
}

int main(void)
{
    diag_set_program("test_libfile");
    RUN_TEST(test_member_name);
    RUN_TEST(test_members);
    RUN_TEST(test_round_trip);
    RUN_TEST(test_layout);
    RUN_TEST(test_versions);
    RUN_TEST(test_bad_files);
    free(last_error);
    return test_finish();
}
