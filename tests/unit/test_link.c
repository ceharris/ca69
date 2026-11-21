/* Tests for linking objects in memory (src/ld69/link). */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/fileio.h"
#include "common/mem.h"
#include "common/strbuf.h"
#include "ld69/config.h"
#include "ld69/link.h"
#include "test.h"

/*
 * Diagnostics as "line:col: message" lines (0:0 without a position);
 * notes start with "note: " and warnings with "warning: ".
 */
static StrBuf messages;

static void capture_sink(const Diag *d, void *ctx)
{
    (void)ctx;
    if (messages.len)
        sb_appendc(&messages, '\n');
    sb_printf(&messages, "%u:%u: %s%s", (unsigned)d->pos.line, (unsigned)d->pos.col,
              d->severity == DIAG_NOTE      ? "note: "
              : d->severity == DIAG_WARNING ? "warning: "
                                            : "",
              d->message);
}

static Config cfg;
static Linker lk;
static ObjFile objs[4];
static size_t nobjs;

static void setup(const char *config)
{
    sb_clear(&messages);
    config_init(&cfg);
    CHECK(config_parse(&cfg, "link.cfg", config, strlen(config)));
    nobjs = 0;
}

static void teardown(void)
{
    link_free(&lk);
    config_free(&cfg);
    for (size_t i = 0; i < nobjs; i++)
        obj_free(&objs[i]);
}

/* A new object to fill in before do_link(). */
static ObjFile *object(void)
{
    ObjFile *o = &objs[nobjs++];
    obj_init(o);
    return o;
}

/* Add a segment with the bytes given in hex; returns its index. */
static uint32_t segment(ObjFile *o, const char *name, uint32_t align, const char *bytes)
{
    size_t n = strlen(bytes) / 2;
    uint8_t data[64];
    for (size_t i = 0; i < n; i++)
        data[i] = (uint8_t)strtoul((char[]){ bytes[2 * i], bytes[2 * i + 1], 0 }, NULL, 16);
    return (uint32_t)obj_add_segment(o, name, OBJ_ADDR_ABSOLUTE, align, data, (uint32_t)n);
}

/*
 * Add a segment of `size` uninitialized bytes, then initialize those at
 * `offset` with the bytes given in hex (none if empty).
 */
static uint32_t reserved(ObjFile *o, const char *name, uint32_t size, uint32_t offset,
                         const char *bytes)
{
    size_t n = strlen(bytes) / 2;
    uint8_t data[64];
    for (size_t i = 0; i < n; i++)
        data[i] = (uint8_t)strtoul((char[]){ bytes[2 * i], bytes[2 * i + 1], 0 }, NULL, 16);
    size_t seg = obj_add_segment(o, name, OBJ_ADDR_ABSOLUTE, 1, NULL, size);
    obj_add_run(o, seg, offset, data, (uint32_t)n);
    return (uint32_t)seg;
}

static SrcPos at(uint32_t line)
{
    SrcPos pos = { 0, line, 1 };
    return pos;
}

static uint32_t import(ObjFile *o, const char *name, uint32_t line)
{
    SrcPos pos = at(line);
    return (uint32_t)obj_add_import(o, name, OBJ_ADDR_ABSOLUTE, &pos);
}

static void export(ObjFile *o, const char *name, Expr *e, uint32_t line)
{
    SrcPos pos = at(line);
    obj_add_export(o, name, OBJ_ADDR_ABSOLUTE, OBJ_EXPORT_LABEL, e, &pos);
}

/* Make the last segment, import or export added to `o` direct. */
static void direct_segment(ObjFile *o)
{
    o->segs[o->nsegs - 1].addrsize = OBJ_ADDR_DIRECT;
}

static void direct_import(ObjFile *o)
{
    o->imports[o->nimports - 1].addrsize = OBJ_ADDR_DIRECT;
}

static void direct_export(ObjFile *o)
{
    o->exports[o->nexports - 1].addrsize = OBJ_ADDR_DIRECT;
}

/* An imported symbol (by its index) plus an offset. */
static Expr *sym_plus(uint32_t sym, int32_t offset)
{
    return expr_binary(at(0), OP_ADD, expr_symbol(at(0), sym), expr_const(at(0), offset));
}

/* seg + offset */
static Expr *seg_plus(uint32_t seg, int32_t offset)
{
    return expr_binary(at(0), OP_ADD, expr_segment(at(0), seg), expr_const(at(0), offset));
}

static void fixup(ObjFile *o, size_t seg, uint32_t offset, ObjFixupKind kind, Expr *e,
                  uint32_t line)
{
    SrcPos pos = at(line);
    obj_add_fixup(o, seg, offset, kind, e, &pos);
}

/* Link the objects made so far; the diagnostics are in `messages`. */
static bool do_link(void)
{
    link_init(&lk, &cfg);
    for (size_t i = 0; i < nobjs; i++) {
        char name[16];
        name[0] = (char)('a' + i);
        strcpy(name + 1, ".o");
        link_add_object(&lk, &objs[i], name);
    }
    diag_set_sink(capture_sink, NULL);
    bool ok = link_run(&lk);
    diag_set_sink(NULL, NULL);
    return ok;
}

/* The bytes to write for memory area `m`, in hex. */
static StrBuf image_text;

static const char *image(size_t m)
{
    sb_clear(&image_text);
    for (uint32_t i = 0; i < lk.areas[m].len; i++)
        sb_printf(&image_text, "%02x", lk.areas[m].data[i]);
    return sb_cstr(&image_text);
}

static void test_concatenate(void)
{
    setup("MEMORY { ROM: start = $8000, size = $100; }\n"
          "SEGMENTS { CODE: load = ROM; DATA: load = ROM; }");
    ObjFile *a = object();
    segment(a, "DATA", 1, "aa");
    segment(a, "CODE", 1, "010203");
    ObjFile *b = object();
    segment(b, "CODE", 1, "0405");
    CHECK(do_link());
    CHECK_STR_EQ(sb_cstr(&messages), "");
    CHECK_INT_EQ(lk.segs[0].start, 0x8000);
    CHECK_INT_EQ(lk.segs[0].size, 5);
    CHECK_INT_EQ(lk.segs[0].npieces, 2);
    CHECK_INT_EQ(lk.segs[1].start, 0x8005);
    CHECK_INT_EQ(lk.segs[1].size, 1);
    CHECK_INT_EQ(lk.objs[0].seg_addr[0], 0x8005);
    CHECK_INT_EQ(lk.objs[0].seg_addr[1], 0x8000);
    CHECK_INT_EQ(lk.objs[1].seg_addr[0], 0x8003);
    CHECK_STR_EQ(image(0), "0102030405aa");
    teardown();
}

/* Gaps for alignment and `start` get the fill value; fill pads the area. */
static void test_alignment_and_start(void)
{
    setup("MEMORY { ROM: start = $8000, size = $20, fill = yes, fillval = $FF; }\n"
          "SEGMENTS { CODE: load = ROM; DATA: load = ROM, align = 8;\n"
          "           VECS: load = ROM, start = $801C; }");
    ObjFile *a = object();
    segment(a, "CODE", 1, "01");
    segment(a, "DATA", 1, "02");
    ObjFile *b = object();
    segment(b, "DATA", 4, "03");
    segment(b, "VECS", 1, "0405");
    CHECK(do_link());
    CHECK_INT_EQ(lk.segs[1].start, 0x8008);
    CHECK_INT_EQ(lk.segs[1].size, 5);
    CHECK_INT_EQ(lk.objs[1].seg_addr[0], 0x800C);
    CHECK_INT_EQ(lk.segs[2].start, 0x801C);
    CHECK_STR_EQ(image(0), "01ffffffffffffff02ffffff03ffffffffffffffffffffffffffffff0405ffff");
    teardown();
}

/* Without fill, an area is written up to the end of its last segment. */
/*
 * Uninitialized bytes get the fill value; an image ends at its last
 * initialized byte.
 */
static void test_uninitialized(void)
{
    setup("MEMORY { ROM: start = $8000, size = $20, fillval = $FF;\n"
          "         RAM: start = 0, size = $100, file = \"\"; }\n"
          "SEGMENTS { CODE: load = ROM; RES: load = ROM; DATA: load = RAM;\n"
          "           BSS: load = RAM, type = bss; }");
    ObjFile *a = object();
    uint32_t code = reserved(a, "CODE", 6, 1, "0102");
    obj_add_run(a, code, 5, (const uint8_t *)"\xcc", 1);
    fixup(a, code, 1, OBJ_FIX_WORD, seg_plus(code, 0), 1);
    reserved(a, "RES", 8, 0, ""); /* trailing: not written */
    reserved(a, "DATA", 4, 0, "aa");
    reserved(a, "BSS", 16, 0, "");
    CHECK(do_link());
    CHECK_STR_EQ(sb_cstr(&messages), "");
    CHECK_STR_EQ(image(0), "ff8000ffffcc");
    CHECK_STR_EQ(image(1), "aa");
    CHECK_INT_EQ(lk.segs[1].start, 0x8006);
    CHECK_INT_EQ(lk.segs[3].start, 4);
    teardown();

    /* With fill = yes, the whole area. */
    setup("MEMORY { ROM: start = $8000, size = 4, fill = yes, fillval = $EE; }\n"
          "SEGMENTS { CODE: load = ROM; }");
    reserved(object(), "CODE", 3, 0, "");
    CHECK(do_link());
    CHECK_STR_EQ(image(0), "eeeeeeee");
    teardown();

    /* A bss segment can't have initialized bytes. */
    setup("MEMORY { RAM: start = 0, size = $100; }\n"
          "SEGMENTS { BSS: load = RAM, type = bss; }");
    reserved(object(), "BSS", 4, 0, "");
    reserved(object(), "BSS", 4, 2, "00");
    CHECK(!do_link());
    CHECK_STR_EQ(sb_cstr(&messages),
                 "0:0: b.o: segment 'BSS' has initialized bytes, but its type is bss");
    teardown();
}

static void test_areas(void)
{
    setup("MEMORY { LO: start = $1000, size = $10, fillval = $EE;\n"
          "         HI: start = $2000, size = $10; EMPTY: start = 0, size = 4; }\n"
          "SEGMENTS { A: load = HI; B: load = LO, start = $1002; C: load = EMPTY, optional = yes; }");
    ObjFile *a = object();
    segment(a, "A", 1, "0a");
    segment(a, "B", 1, "0b0b");
    CHECK(do_link());
    CHECK_STR_EQ(image(0), "eeee0b0b");
    CHECK_STR_EQ(image(1), "0a");
    CHECK_INT_EQ(lk.areas[2].len, 0);
    CHECK_INT_EQ(lk.segs[2].npieces, 0);
    teardown();
}

static void test_fixups(void)
{
    setup("MEMORY { ROM: start = $8000, size = $100; }\n"
          "SEGMENTS { CODE: load = ROM; DATA: load = ROM; }");
    ObjFile *a = object();
    uint32_t code = segment(a, "CODE", 1, "8e0000" "20" "00" "17" "0000" "a6" "88"); /* 10 bytes */
    uint32_t data = segment(a, "DATA", 1, "00000000" "0000" "00");
    fixup(a, code, 1, OBJ_FIX_WORD, seg_plus(data, 2), 1);       /* ldx #data+2 */
    /* bra data: data - (code + 5) */
    Expr *d = expr_binary(at(0), OP_SUB, expr_segment(at(0), data), seg_plus(code, 5));
    fixup(a, code, 4, OBJ_FIX_SBYTE, d, 2);
    /* lbsr: WRAP16 of a negative distance */
    fixup(a, code, 6, OBJ_FIX_WRAP16, expr_const(at(0), -3), 3);
    /* 5-bit offset, keeping the top bits of the postbyte */
    fixup(a, code, 9, OBJ_FIX_OFFSET5, expr_const(at(0), -1), 4);
    fixup(a, data, 0, OBJ_FIX_LONG, seg_plus(code, 0x10000), 5);
    fixup(a, data, 4, OBJ_FIX_DIRECT, seg_plus(data, 0x22), 6);
    fixup(a, data, 5, OBJ_FIX_BYTE, expr_unary(at(0), OP_HIBYTE, expr_segment(at(0), data)), 7);
    fixup(a, data, 6, OBJ_FIX_SBYTE, expr_const(at(0), -2), 8);
    ObjFile *b = object();
    uint32_t bcode = segment(b, "CODE", 1, "0000");
    /* b's own CODE piece starts after a's */
    fixup(b, bcode, 0, OBJ_FIX_WORD, expr_segment(at(0), bcode), 9);
    CHECK(do_link());
    CHECK_STR_EQ(sb_cstr(&messages), "");
    /* a's CODE $8000 (10 bytes), b's CODE $800A, DATA $800C */
    CHECK_STR_EQ(image(0), "8e800e" "20" "07" "17" "fffd" "a6" "9f"
                           "800a"
                           "00018000" "2e" "80" "fe");
    teardown();
}

static void test_fixup_errors(void)
{
    setup("MEMORY { ROM: start = $8000, size = $100; }\n"
          "SEGMENTS { CODE: load = ROM; }");
    ObjFile *a = object();
    uint32_t code = segment(a, "CODE", 1, "00000000000000000000");
    fixup(a, code, 0, OBJ_FIX_BYTE, expr_segment(at(0), code), 1);
    fixup(a, code, 1, OBJ_FIX_SBYTE, expr_const(at(0), 128), 2);
    fixup(a, code, 2, OBJ_FIX_WORD, seg_plus(code, 0x8000), 3);
    fixup(a, code, 4, OBJ_FIX_OFFSET5, expr_const(at(0), 16), 4);
    fixup(a, code, 5, OBJ_FIX_DIRECT, expr_const(at(0), -1), 5);
    Expr *div = expr_binary(at(6), OP_DIV, expr_segment(at(6), code), expr_const(at(6), 0));
    fixup(a, code, 6, OBJ_FIX_WORD, div, 6);
    fixup(a, code, 8, OBJ_FIX_BYTE, expr_const(at(0), -128), 7); /* fits */
    CHECK(!do_link());
    CHECK_STR_EQ(sb_cstr(&messages),
                 "1:1: value 32768 doesn't fit in 8 bits (-128 to 255)\n"
                 "2:1: offset 128 doesn't fit in 8 bits (-128 to 127)\n"
                 "3:1: value 65536 doesn't fit in 16 bits (-32768 to 65535)\n"
                 "4:1: offset 16 doesn't fit in 5 bits (-16 to 15)\n"
                 "5:1: address -1 doesn't fit in 16 bits (0 to 65535)\n"
                 "6:1: division by zero");
    teardown();
}

static void test_segment_errors(void)
{
    setup("MEMORY { ROM: start = $8000, size = $10; }\n"
          "SEGMENTS { CODE: load = ROM; DATA: load = ROM; BSS: load = ROM, optional = yes; }");
    ObjFile *a = object();
    segment(a, "CODE", 1, "00");
    segment(a, "ZEROPAGE", 1, "00");
    ObjFile *b = object();
    segment(b, "code", 1, "00");
    CHECK(!do_link());
    CHECK_STR_EQ(sb_cstr(&messages),
                 "0:0: a.o: segment 'ZEROPAGE' isn't in the linker configuration\n"
                 "0:0: b.o: segment 'code' isn't in the linker configuration\n"
                 "2:30: segment 'DATA' isn't in any object file (add 'optional = yes' if it "
                 "may be missing)");
    teardown();
}

static void test_placement_errors(void)
{
    setup("MEMORY { ROM: start = $8000, size = $10; RAM: start = 0, size = $10; }\n"
          "SEGMENTS { CODE: load = ROM; DATA: load = RAM; }");
    ObjFile *a = object();
    segment(a, "CODE", 1, "000000000000000000000000000000");
    segment(a, "DATA", 1, "00000000");
    ObjFile *b = object();
    segment(b, "CODE", 1, "0000");
    segment(b, "DATA", 1, "000000000000000000000000000000");
    CHECK(!do_link());
    CHECK_STR_EQ(sb_cstr(&messages),
                 "2:12: segment 'CODE' overflows memory area 'ROM' by 1 byte\n"
                 "2:30: segment 'DATA' overflows memory area 'RAM' by 3 bytes");
    teardown();

    setup("MEMORY { ROM: start = $8000, size = $10; }\n"
          "SEGMENTS { CODE: load = ROM; VECS: load = ROM, start = $8002; }");
    a = object();
    segment(a, "CODE", 1, "000000");
    segment(a, "VECS", 1, "00");
    CHECK(!do_link());
    CHECK_STR_EQ(sb_cstr(&messages),
                 "2:30: segment 'VECS' starts at $8002, but the segments before it in 'ROM' "
                 "end at $8003");
    teardown();

    setup("MEMORY { ROM: start = $8000, size = $10; RAM: start = 0, size = $10; }\n"
          "SEGMENTS { CODE: load = ROM, start = $8010; DATA: load = RAM, start = 3, align = 2; }");
    a = object();
    segment(a, "CODE", 1, "00");
    segment(a, "DATA", 1, "00");
    CHECK(!do_link());
    CHECK_STR_EQ(sb_cstr(&messages),
                 "2:12: segment 'CODE' starts at $8010, outside memory area 'ROM' ($8000-$800F)\n"
                 "2:45: segment 'DATA' starts at $0003, which isn't a multiple of its alignment "
                 "($2)");
    teardown();
}

/* An area can be exactly full, and a segment can start at its end if empty. */
static void test_full_area(void)
{
    setup("MEMORY { ROM: start = $FFFC, size = 4; }\n"
          "SEGMENTS { CODE: load = ROM; EXTRA: load = ROM, optional = yes; }");
    ObjFile *a = object();
    segment(a, "CODE", 1, "01020304");
    CHECK(do_link());
    CHECK_STR_EQ(image(0), "01020304");
    teardown();
}

/* Imports name other objects' exports and the configuration's symbols. */
static void test_symbols(void)
{
    setup("MEMORY { ROM: start = $8000, size = $100; }\n"
          "SEGMENTS { CODE: load = ROM; DATA: load = ROM, define = yes;\n"
          "           EMPTY: load = ROM, optional = yes, define = yes; }");
    ObjFile *a = object();
    uint32_t acode = segment(a, "CODE", 1, "000000000000");
    uint32_t putc = import(a, "putc", 1);
    uint32_t entry = import(a, "entry", 2);
    uint32_t size = import(a, "__DATA_SIZE__", 3);
    fixup(a, acode, 0, OBJ_FIX_WORD, expr_symbol(at(0), putc), 4);
    fixup(a, acode, 2, OBJ_FIX_WORD, sym_plus(entry, 1), 5);
    fixup(a, acode, 4, OBJ_FIX_WORD, expr_symbol(at(0), size), 6);
    ObjFile *b = object();
    uint32_t bcode = segment(b, "CODE", 1, "3939");
    segment(b, "DATA", 1, "aa");
    uint32_t empty = import(b, "__EMPTY_LOAD__", 1);
    export(b, "putc", seg_plus(bcode, 1), 2);
    /* An export may depend on an import. */
    export(b, "entry", sym_plus(empty, 2), 3);
    CHECK(do_link());
    CHECK_STR_EQ(sb_cstr(&messages), "");
    /* a's CODE $8000, b's CODE $8006, DATA $8008, EMPTY $8009 */
    CHECK_STR_EQ(image(0), "8007" "800c" "0001" "3939" "aa");
    int32_t v = 0;
    CHECK(link_symbol_value(&lk, "__DATA_LOAD__", &v));
    CHECK_INT_EQ(v, 0x8008);
    CHECK(link_symbol_value(&lk, "__DATA_RUN__", &v));
    CHECK_INT_EQ(v, 0x8008);
    CHECK(link_symbol_value(&lk, "__EMPTY_SIZE__", &v));
    CHECK_INT_EQ(v, 0);
    CHECK(link_symbol_value(&lk, "entry", &v));
    CHECK_INT_EQ(v, 0x800B);
    CHECK(!link_symbol_value(&lk, "__CODE_LOAD__", &v));
    CHECK(!link_symbol_value(&lk, "nothere", &v));
    teardown();
}

static void test_symbol_errors(void)
{
    setup("MEMORY { ROM: start = $8000, size = $100; }\n"
          "SEGMENTS { CODE: load = ROM, define = yes; }");
    ObjFile *a = object();
    segment(a, "CODE", 1, "00");
    export(a, "x", expr_const(at(0), 1), 1);
    import(a, "nothere", 2);
    ObjFile *b = object();
    export(b, "x", expr_const(at(0), 2), 3);
    export(b, "__CODE_SIZE__", expr_const(at(0), 3), 4);
    import(b, "x", 5);
    CHECK(!do_link());
    CHECK_STR_EQ(sb_cstr(&messages),
                 "3:1: 'x' is already defined by a.o\n"
                 "1:1: note: the first definition is here\n"
                 "4:1: '__CODE_SIZE__' is already defined by the linker configuration\n"
                 "2:12: note: the first definition is here\n"
                 "2:1: 'nothere' is imported, but nothing exports it");
    teardown();
}

/* Errors in an export's value are reported once, where it is defined. */
static void test_export_value_errors(void)
{
    setup("MEMORY { ROM: start = $8000, size = $100; }\n"
          "SEGMENTS { CODE: load = ROM; }");
    ObjFile *a = object();
    uint32_t code = segment(a, "CODE", 1, "00000000");
    uint32_t p = import(a, "p", 1);
    uint32_t q = import(a, "q", 2);
    uint32_t d = import(a, "d", 3);
    fixup(a, code, 0, OBJ_FIX_BYTE, expr_symbol(at(0), p), 4);
    fixup(a, code, 1, OBJ_FIX_BYTE, expr_symbol(at(0), q), 5);
    fixup(a, code, 2, OBJ_FIX_BYTE, expr_symbol(at(0), d), 6);
    fixup(a, code, 3, OBJ_FIX_BYTE, expr_symbol(at(0), d), 7);
    ObjFile *b = object();
    uint32_t bcode = segment(b, "CODE", 1, "");
    uint32_t bp = import(b, "p", 1);
    uint32_t bq = import(b, "q", 2);
    export(b, "q", sym_plus(bp, 1), 8);
    export(b, "p", sym_plus(bq, -1), 9);
    export(b, "d", expr_binary(at(10), OP_DIV, expr_segment(at(10), bcode),
                               expr_const(at(10), 0)), 10);
    /* never used, but computed anyway (after the fixups) */
    export(b, "unused", expr_binary(at(11), OP_MOD, expr_const(at(11), 1),
                                    expr_const(at(11), 0)), 11);
    CHECK(!do_link());
    CHECK_STR_EQ(sb_cstr(&messages),
                 "9:1: the value of 'p' depends on itself\n"
                 "10:1: division by zero\n"
                 "11:1: modulo by zero");
    teardown();
}

/* A segment is direct when its objects say so, and they must agree. */
static void test_direct_segments(void)
{
    setup("MEMORY { DP: start = $1080, size = $80; ROM: start = $8000, size = $10; }\n"
          "SEGMENTS { VARS: load = DP; CODE: load = ROM; }");
    ObjFile *a = object();
    uint32_t avars = reserved(a, "VARS", 2, 0, "");
    direct_segment(a);
    uint32_t acode = segment(a, "CODE", 1, "960000");
    ObjFile *b = object();
    uint32_t bvars = reserved(b, "VARS", 1, 0, "");
    direct_segment(b);
    export(b, "flag", seg_plus(bvars, 0), 1);
    direct_export(b);
    uint32_t flag = import(a, "flag", 1);
    direct_import(a);
    fixup(a, acode, 1, OBJ_FIX_DIRECT, seg_plus(avars, 1), 2);
    fixup(a, acode, 2, OBJ_FIX_DIRECT, expr_symbol(at(0), flag), 3);
    CHECK(do_link());
    CHECK_STR_EQ(sb_cstr(&messages), "");
    CHECK_INT_EQ(lk.segs[0].addrsize, OBJ_ADDR_DIRECT);
    CHECK_INT_EQ(lk.segs[1].addrsize, OBJ_ADDR_ABSOLUTE);
    CHECK_STR_EQ(image(1), "968182");
    teardown();

    /* Disagreement names both objects, once for each that disagrees. */
    setup("MEMORY { DP: start = 0, size = $100; }\n"
          "SEGMENTS { VARS: load = DP; }");
    a = object();
    reserved(a, "VARS", 1, 0, "");
    direct_segment(a);
    b = object();
    reserved(b, "VARS", 1, 0, "");
    ObjFile *c = object();
    reserved(c, "VARS", 1, 0, "");
    direct_segment(c);
    ObjFile *d = object();
    reserved(d, "VARS", 1, 0, "");
    CHECK(!do_link());
    CHECK_STR_EQ(sb_cstr(&messages),
                 "0:0: b.o: segment 'VARS' is absolute, but it's direct in a.o\n"
                 "0:0: d.o: segment 'VARS' is absolute, but it's direct in a.o");
    teardown();
}

/* A direct segment lies within one page; an absolute one needn't. */
static void test_direct_page_rule(void)
{
    setup("MEMORY { DP: start = $10F0, size = $110; RAM: start = $20F0, size = $20; }\n"
          "SEGMENTS { A: load = DP; B: load = DP; C: load = DP, optional = yes;\n"
          "           D: load = RAM; }");
    ObjFile *a = object();
    reserved(a, "A", 0x10, 0, "");      /* $10F0-$10FF: fits exactly */
    direct_segment(a);
    reserved(a, "B", 0x100, 0, "");     /* $1100-$11FF: a whole page */
    direct_segment(a);
    reserved(a, "D", 0x20, 0, "");      /* absolute, so it may cross */
    CHECK(do_link());
    CHECK_STR_EQ(sb_cstr(&messages), "");
    teardown();

    /* Every crossing is reported; the pieces of B cross together. */
    setup("MEMORY { DP: start = $10F0, size = $300; }\n"
          "SEGMENTS { A: load = DP; B: load = DP, align = $100; C: load = DP; }");
    a = object();
    reserved(a, "A", 0x11, 0, "");      /* $10F0-$1100 */
    direct_segment(a);
    reserved(a, "B", 0x10, 0, "");      /* $1200-$120F */
    direct_segment(a);
    ObjFile *b = object();
    reserved(b, "B", 0xF1, 0, "");      /* $1210-$1300 */
    direct_segment(b);
    reserved(b, "C", 1, 0, "");         /* $1301 */
    direct_segment(b);
    CHECK(!do_link());
    CHECK_STR_EQ(sb_cstr(&messages),
                 "2:12: direct segment 'A' ($10F0-$1100) crosses a page boundary\n"
                 "2:26: direct segment 'B' ($1200-$1300) crosses a page boundary");
    teardown();
}

/* A direct import of an absolute symbol is a warning, as in ld65. */
static void test_direct_imports(void)
{
    setup("MEMORY { DP: start = $0, size = $100; ROM: start = $8000, size = $10; }\n"
          "SEGMENTS { VARS: load = DP, define = yes; CODE: load = ROM; }");
    ObjFile *a = object();
    uint32_t code = segment(a, "CODE", 1, "96009600960096009600");
    const char *names[] = { "dvar", "avar", "aconst", "__VARS_LOAD__", "dfrom_abs" };
    for (uint32_t i = 0; i < 5; i++) {
        uint32_t sym = import(a, names[i], i + 1);
        if (i != 4)
            direct_import(a);
        fixup(a, code, 2 * i + 1, OBJ_FIX_DIRECT, expr_symbol(at(0), sym), 10 + i);
    }
    ObjFile *b = object();
    uint32_t vars = reserved(b, "VARS", 3, 0, "");
    direct_segment(b);
    export(b, "dvar", seg_plus(vars, 0), 1);
    direct_export(b);
    export(b, "avar", seg_plus(vars, 1), 2);
    export(b, "aconst", expr_const(at(0), 0x1234), 3);
    /* An absolute import of a direct symbol is fine. */
    export(b, "dfrom_abs", seg_plus(vars, 2), 4);
    direct_export(b);
    CHECK(do_link());
    CHECK_STR_EQ(sb_cstr(&messages),
                 "2:1: warning: 'avar' is imported as direct, but b.o defines it as absolute\n"
                 "2:1: note: it is defined here\n"
                 "3:1: warning: 'aconst' is imported as direct, but b.o defines it as absolute\n"
                 "3:1: note: it is defined here\n"
                 "4:1: warning: '__VARS_LOAD__' is imported as direct, but the linker "
                 "configuration defines it as absolute\n"
                 "2:12: note: it is defined here");
    CHECK_STR_EQ(image(1), "96009601963496009602");
    teardown();
}

static void assertion(ObjFile *o, ObjAssertAction action, Expr *e, const char *message,
                      uint32_t line)
{
    SrcPos pos = at(line);
    obj_add_assert(o, action, e, message, &pos);
}

static Expr *equals(Expr *left, int32_t right)
{
    return expr_binary(at(0), OP_EQ, left, expr_const(at(0), right));
}

/*
 * Assertions are checked after placement, every object's in order; a
 * failed error fails the link, a failed warning doesn't.
 */
static void test_assertions(void)
{
    setup("MEMORY { ROM: start = $8000, size = $10; }\n"
          "SEGMENTS { CODE: load = ROM; DATA: load = ROM; }");
    ObjFile *a = object();
    uint32_t code = segment(a, "CODE", 1, "12");
    uint32_t v = import(a, "v", 1);
    assertion(a, OBJ_ASSERT_ERROR, equals(expr_segment(at(0), code), 0x8000), "CODE moved", 2);
    assertion(a, OBJ_ASSERT_WARNING, equals(expr_symbol(at(0), v), 0x8001), "", 3);
    ObjFile *b = object();
    uint32_t data = segment(b, "DATA", 1, "00");
    export(b, "v", seg_plus(data, 0), 1);
    assertion(b, OBJ_ASSERT_ERROR, expr_const(at(0), 1), "", 2);
    CHECK(do_link());
    CHECK_STR_EQ(sb_cstr(&messages), "");
    teardown();

    setup("MEMORY { ROM: start = $8000, size = $10; }\n"
          "SEGMENTS { CODE: load = ROM; DATA: load = ROM; }");
    a = object();
    code = segment(a, "CODE", 1, "1212");
    v = import(a, "v", 1);
    assertion(a, OBJ_ASSERT_WARNING, equals(expr_symbol(at(0), v), 0x8000), "v isn't first", 2);
    assertion(a, OBJ_ASSERT_ERROR, equals(expr_segment(at(0), code), 0x9000), "", 3);
    b = object();
    data = segment(b, "DATA", 1, "00");
    export(b, "v", seg_plus(data, 0), 1);
    assertion(b, OBJ_ASSERT_ERROR,
              expr_binary(at(5), OP_DIV, expr_const(at(5), 1),
                          expr_binary(at(5), OP_SUB, expr_segment(at(5), data),
                                      expr_const(at(5), 0x8002))), "", 5);
    assertion(b, OBJ_ASSERT_WARNING, expr_const(at(0), 0), "", 6);
    CHECK(!do_link());
    CHECK_STR_EQ(sb_cstr(&messages),
                 "2:1: warning: v isn't first\n"
                 "3:1: assertion failed\n"
                 "5:1: division by zero\n"
                 "6:1: warning: assertion failed");
    teardown();

    /* Warnings alone don't fail the link. */
    setup("MEMORY { ROM: start = $8000, size = $10; }\n"
          "SEGMENTS { CODE: load = ROM; }");
    a = object();
    segment(a, "CODE", 1, "12");
    assertion(a, OBJ_ASSERT_WARNING, expr_const(at(0), 0), "only a warning", 1);
    CHECK(do_link());
    CHECK_STR_EQ(sb_cstr(&messages), "1:1: warning: only a warning");
    CHECK_STR_EQ(image(0), "12");
    teardown();
}

static void page_assertion(ObjFile *o, Expr *e, const char *segment, uint8_t page, uint32_t line)
{
    SrcPos pos = at(line);
    obj_add_page_assert(o, e, segment, page, &pos);
}

/* Page assertions (.setdp): a page, or the page a direct segment starts in. */
static void test_page_assertions(void)
{
    const char *config = "MEMORY { DP: start = $20F0, size = $10;\n"
                         "         RAM: start = $2100, size = $100;\n"
                         "         ROM: start = $8000, size = $10; }\n"
                         "SEGMENTS { DPVARS: load = DP; DATA: load = RAM, optional = yes;\n"
                         "           CODE: load = ROM; OTHER: load = ROM, optional = yes; }";
    setup(config);
    ObjFile *a = object();
    segment(a, "CODE", 1, "12");
    uint32_t v = import(a, "v", 1);
    /* b's piece of DPVARS ends the segment: an empty piece would be at
       $2100, but the segment's start decides the page. */
    page_assertion(a, expr_symbol(at(0), v), "", 0x20, 2);
    page_assertion(a, expr_symbol(at(0), v), "DPVARS", 0, 3);
    page_assertion(a, expr_const(at(0), 0x20FF), "DPVARS", 0, 4);
    ObjFile *b = object();
    uint32_t vars = reserved(b, "DPVARS", 0x10, 0, "");
    direct_segment(b);
    export(b, "v", seg_plus(vars, 5), 1);
    direct_export(b);
    CHECK(do_link());
    CHECK_STR_EQ(sb_cstr(&messages), "");
    teardown();

    setup(config);
    a = object();
    segment(a, "CODE", 1, "12");
    uint32_t data = reserved(a, "DATA", 1, 0, "");
    page_assertion(a, seg_plus(data, 0), "", 0x20, 1);
    page_assertion(a, seg_plus(data, 0), "DPVARS", 0, 2);
    page_assertion(a, expr_const(at(0), -1), "", 0x20, 3);
    page_assertion(a, expr_const(at(0), 0x2000), "NOPE", 0, 4);
    page_assertion(a, expr_const(at(0), 0x2000), "NOPE", 0, 5);
    page_assertion(a, expr_const(at(0), 0x2000), "CODE", 0, 6);
    page_assertion(a, expr_const(at(0), 0x2000), "CODE", 0, 7);
    page_assertion(a, expr_const(at(0), 0x2000), "OTHER", 0, 8);
    b = object();
    reserved(b, "DPVARS", 1, 0, "");
    direct_segment(b);
    page_assertion(b, expr_const(at(0), 0x2000), "NOPE", 0, 9);
    CHECK(!do_link());
    CHECK_STR_EQ(sb_cstr(&messages),
                 "1:1: address $2100 is not in the direct page ($2000-$20FF)\n"
                 "2:1: address $2100 is not in the direct page of 'DPVARS' ($2000-$20FF)\n"
                 "3:1: address $FFFF is not in the direct page ($2000-$20FF)\n"
                 "4:1: '.setdp' names segment 'NOPE', which isn't in the linker configuration\n"
                 "6:1: '.setdp' names segment 'CODE', which isn't direct\n"
                 "8:1: '.setdp' names segment 'OTHER', which isn't direct\n"
                 "9:1: '.setdp' names segment 'NOPE', which isn't in the linker configuration");
    teardown();
}

/* The bytes of a file, in hex; "(none)" if it can't be read. */
static const char *file_hex(const char *path)
{
    StrBuf data = STRBUF_INIT;
    diag_set_sink(capture_sink, NULL);
    bool ok = read_file(path, &data);
    diag_set_sink(NULL, NULL);
    sb_clear(&image_text);
    if (!ok)
        sb_append(&image_text, "(none)");
    for (size_t i = 0; ok && i < data.len; i++)
        sb_printf(&image_text, "%02x", (unsigned char)sb_cstr(&data)[i]);
    sb_free(&data);
    return sb_cstr(&image_text);
}

/* Areas with the same file are written one after another. */
static void test_write(void)
{
    remove("test_link_out.tmp");
    remove("test_link_b.tmp");
    setup("MEMORY { A: start = 0, size = 2;\n"
          "         B: start = $10, size = 2, file = \"test_link_b.tmp\";\n"
          "         C: start = $20, size = 2, fill = yes, fillval = $C0;\n"
          "         D: start = $30, size = 2, file = \"\";\n"
          "         E: start = $40, size = 2, file = \"test_link_out.tmp\"; }\n"
          "SEGMENTS { SA: load = A; SB: load = B; SC: load = C; SD: load = D; SE: load = E; }");
    ObjFile *a = object();
    segment(a, "SA", 1, "0a");
    segment(a, "SB", 1, "0b0b");
    segment(a, "SC", 1, "0c");
    segment(a, "SD", 1, "0d");
    segment(a, "SE", 1, "0e");
    CHECK(do_link());
    CHECK(link_write(&lk, "test_link_out.tmp"));
    CHECK_STR_EQ(file_hex("test_link_out.tmp"), "0a0cc00e");
    CHECK_STR_EQ(file_hex("test_link_b.tmp"), "0b0b");
    teardown();
    remove("test_link_out.tmp");
    remove("test_link_b.tmp");
}

/* Add object `o` to `lib` as member `name`. */
static void member(LibFile *lib, const char *name, ObjFile *o)
{
    StrBuf enc = STRBUF_INIT;
    CHECK(obj_encode(o, &enc));
    CHECK(lib_add(lib, name, (const uint8_t *)sb_cstr(&enc), enc.len, name));
    sb_free(&enc);
}

/*
 * A library: the program imports `two`, which imports `one` (a member
 * before it, linked on a second pass) and `three` (after it, on the same
 * pass); `none` is never needed. Members come in library order, after
 * the objects before the library and before those after it.
 */
static void test_library(void)
{
    setup("MEMORY { ROM: start = $8000, size = $100; }\n"
          "SEGMENTS { CODE: load = ROM; }");
    ObjFile *p = object(), *one = object(), *two = object(), *three = object();
    segment(p, "CODE", 1, "aa");
    uint32_t t = import(p, "two", 1);
    fixup(p, 0, 0, OBJ_FIX_BYTE, expr_unary(at(0), OP_LOBYTE, expr_symbol(at(0), t)), 1);
    segment(one, "CODE", 1, "01");
    export(one, "one", seg_plus(0, 0), 1);
    segment(two, "CODE", 1, "02");
    export(two, "two", seg_plus(0, 0), 1);
    import(two, "one", 1);
    import(two, "three", 1);
    fixup(two, 0, 0, OBJ_FIX_BYTE, expr_binary(at(0), OP_SUB, expr_symbol(at(0), 1),
                                              expr_symbol(at(0), 0)), 1);
    segment(three, "CODE", 1, "03");
    export(three, "three", seg_plus(0, 0), 1);
    ObjFile none;
    obj_init(&none);
    segment(&none, "CODE", 1, "ff");
    export(&none, "none", seg_plus(0, 0), 1);

    LibFile lib;
    lib_init(&lib);
    member(&lib, "none.o", &none);
    member(&lib, "one.o", one);
    member(&lib, "two.o", two);
    member(&lib, "three.o", three);
    obj_free(&none);

    link_init(&lk, &cfg);
    link_add_object(&lk, p, "p.o");
    diag_set_sink(capture_sink, NULL);
    CHECK(link_add_library(&lk, &lib, "t.lib"));
    bool ok = link_run(&lk);
    diag_set_sink(NULL, NULL);
    CHECK(ok);
    CHECK_STR_EQ(sb_cstr(&messages), "");
    CHECK_INT_EQ(lk.nobjs, 4);
    CHECK_STR_EQ(lk.objs[1].name, "t.lib(one.o)");
    CHECK_STR_EQ(lk.objs[2].name, "t.lib(two.o)");
    CHECK_STR_EQ(lk.objs[3].name, "t.lib(three.o)");
    /* p's byte is the low byte of two ($8002); two's is three - one. */
    CHECK_STR_EQ(image(0), "02010203");
    lib_free(&lib);
    teardown();
}

/* A member whose object is damaged is an error when it is needed. */
static void test_library_damaged(void)
{
    setup("MEMORY { ROM: start = $8000, size = $100; }\n"
          "SEGMENTS { CODE: load = ROM; }");
    ObjFile *p = object();
    segment(p, "CODE", 1, "aa");
    import(p, "x", 1);
    LibFile lib;
    lib_init(&lib);
    lib.members = xcalloc(1, sizeof *lib.members);
    lib.nmembers = lib.members_cap = 1;
    lib.members[0].name = xstrdup("bad.o");
    lib.members[0].data = xmalloc(12);
    memcpy(lib.members[0].data, "CA69\2\0\0\0\0\0\0\0", 12); /* version 2.0 */
    lib.members[0].size = 12;
    lib.members[0].exports = xmalloc(sizeof(char *));
    lib.members[0].exports[0] = xstrdup("x");
    lib.members[0].nexports = 1;

    link_init(&lk, &cfg);
    link_add_object(&lk, p, "p.o");
    diag_set_sink(capture_sink, NULL);
    CHECK(!link_add_library(&lk, &lib, "t.lib"));
    diag_set_sink(NULL, NULL);
    CHECK_STR_EQ(sb_cstr(&messages), "0:0: t.lib(bad.o): not a valid object file: it is "
                                     "version 2.0, and only version 1.x is supported");
    CHECK_INT_EQ(lk.nobjs, 1);
    lib_free(&lib);
    teardown();
}

int main(void)
{
    RUN_TEST(test_library);
    RUN_TEST(test_library_damaged);
    RUN_TEST(test_concatenate);
    RUN_TEST(test_alignment_and_start);
    RUN_TEST(test_uninitialized);
    RUN_TEST(test_areas);
    RUN_TEST(test_fixups);
    RUN_TEST(test_fixup_errors);
    RUN_TEST(test_segment_errors);
    RUN_TEST(test_placement_errors);
    RUN_TEST(test_full_area);
    RUN_TEST(test_symbols);
    RUN_TEST(test_symbol_errors);
    RUN_TEST(test_export_value_errors);
    RUN_TEST(test_direct_segments);
    RUN_TEST(test_direct_page_rule);
    RUN_TEST(test_direct_imports);
    RUN_TEST(test_assertions);
    RUN_TEST(test_page_assertions);
    RUN_TEST(test_write);
    sb_free(&messages);
    sb_free(&image_text);
    return test_finish();
}
