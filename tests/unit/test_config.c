/* Tests for the linker config parser (src/ld69/config). */

#include <stdlib.h>
#include <string.h>

#include "common/diag.h"
#include "common/strbuf.h"
#include "ld69/config.h"
#include "test.h"

/* Diagnostics as "line:col: message" lines; notes start with "note: ". */
static StrBuf messages;

static void capture_sink(const Diag *d, void *ctx)
{
    (void)ctx;
    if (messages.len)
        sb_appendc(&messages, '\n');
    sb_printf(&messages, "%u:%u: %s%s", (unsigned)d->pos.line, (unsigned)d->pos.col,
              d->severity == DIAG_NOTE ? "note: " : "", d->message);
}

static Config cfg;

/* Parse `text` into cfg; the diagnostics are in `messages`. */
static bool parse(const char *text)
{
    config_free(&cfg);
    config_init(&cfg);
    sb_clear(&messages);
    diag_set_sink(capture_sink, NULL);
    bool ok = config_parse(&cfg, "test.cfg", text, strlen(text));
    diag_set_sink(NULL, NULL);
    return ok;
}

/* The diagnostics for a config that must fail to parse. */
static const char *errors(const char *text)
{
    if (parse(text))
        return "(parsed without errors)";
    return sb_cstr(&messages);
}

static const char *mem_name(size_t i)
{
    return strpool_str(&cfg.pool, cfg.mems[i].name);
}

static const char *seg_name(size_t i)
{
    return strpool_str(&cfg.pool, cfg.segs[i].name);
}

static void test_example(void)
{
    CHECK(parse("MEMORY {\n"
                "    ROM: start = $8000, size = $8000, file = %O, fill = yes, fillval = $FF;\n"
                "}\n"
                "SEGMENTS {\n"
                "    CODE: load = ROM, type = ro;\n"
                "    DATA: load = ROM, type = rw, align = $100, optional = yes;\n"
                "}\n"));
    CHECK_STR_EQ(sb_cstr(&messages), "");
    CHECK_INT_EQ(cfg.nmems, 1);
    CHECK_STR_EQ(mem_name(0), "ROM");
    CHECK_INT_EQ(cfg.mems[0].pos.line, 2);
    CHECK_INT_EQ(cfg.mems[0].pos.col, 5);
    CHECK_INT_EQ(cfg.mems[0].start, 0x8000);
    CHECK_INT_EQ(cfg.mems[0].size, 0x8000);
    CHECK_INT_EQ(cfg.mems[0].file, CFG_FILE_OUTPUT);
    CHECK(cfg.mems[0].fill);
    CHECK_INT_EQ(cfg.mems[0].fillval, 0xFF);
    CHECK(!cfg.mems[0].writable);

    CHECK_INT_EQ(cfg.nsegs, 2);
    CHECK_STR_EQ(seg_name(0), "CODE");
    CHECK_INT_EQ(cfg.segs[0].load, 0);
    CHECK(!cfg.segs[0].writable);
    CHECK_INT_EQ(cfg.segs[0].align, 1);
    CHECK(!cfg.segs[0].optional);
    CHECK_STR_EQ(seg_name(1), "DATA");
    CHECK_INT_EQ(cfg.segs[1].load, 0);
    CHECK(cfg.segs[1].writable);
    CHECK_INT_EQ(cfg.segs[1].align, 0x100);
    CHECK(cfg.segs[1].optional);
    CHECK(!cfg.segs[1].has_start);
    CHECK(!cfg.segs[1].define);

    CHECK_INT_EQ(config_find_segment(&cfg, "DATA"), 1);
    CHECK_INT_EQ(config_find_segment(&cfg, "data"), -1);
    CHECK_INT_EQ(config_find_memory(&cfg, "ROM"), 0);
}

static void test_defaults(void)
{
    CHECK(parse("MEMORY { RAM: start = 0, size = 256; }\n"
                "SEGMENTS { CODE: load = RAM; }\n"));
    const CfgMemory *m = &cfg.mems[0];
    CHECK_INT_EQ(m->file, CFG_FILE_OUTPUT);
    CHECK(!m->fill);
    CHECK_INT_EQ(m->fillval, 0);
    CHECK(!m->writable);
    const CfgSegment *s = &cfg.segs[0];
    CHECK(s->writable); /* as in ld65: read-only only with type = ro */
    CHECK_INT_EQ(s->align, 1);
    CHECK_INT_EQ(s->align_load, 1);
    CHECK_INT_EQ(s->run, s->load);
    CHECK(!s->has_start);
    CHECK(!s->has_offset);
    CHECK(!s->has_fillval);
    CHECK(!s->optional);
    CHECK(!s->define);
}

static void test_values(void)
{
    CHECK(parse("memory {\n"
                "  A: start = 4096 size = %100000000 file = \"a.bin\" type = rw;\n"
                "  B: start = $ff00, size = $100, file = \"\", fill = no;\n"
                "}\n"
                "segments {\n"
                "  X: load = B, start = $FF10, define = yes, optional = false;\n"
                "  Y: load = A, Type = RW, Align = 1, Optional = TRUE;\n"
                "  Z: load = A, type = BSS;\n"
                "}\n"));
    CHECK_INT_EQ(cfg.mems[0].start, 4096);
    CHECK_INT_EQ(cfg.mems[0].size, 256);
    CHECK_INT_EQ(cfg.mems[0].file, CFG_FILE_NAMED);
    CHECK_STR_EQ(strpool_str(&cfg.pool, cfg.mems[0].file_name), "a.bin");
    CHECK(cfg.mems[0].writable);
    CHECK_INT_EQ(cfg.mems[1].start, 0xFF00);
    CHECK_INT_EQ(cfg.mems[1].file, CFG_FILE_NONE);
    CHECK(!cfg.mems[1].fill);
    CHECK_INT_EQ(cfg.segs[0].load, 1);
    CHECK(cfg.segs[0].has_start);
    CHECK_INT_EQ(cfg.segs[0].start, 0xFF10);
    CHECK(cfg.segs[0].define);
    CHECK(!cfg.segs[0].optional);
    CHECK_INT_EQ(cfg.segs[1].load, 0);
    CHECK(cfg.segs[1].writable);
    CHECK(!cfg.segs[1].bss);
    CHECK(cfg.segs[1].optional);
    CHECK(cfg.segs[2].writable);
    CHECK(cfg.segs[2].bss);
}

/* Comments, repeated sections, and areas defined after their segments. */
static void test_layout(void)
{
    CHECK(parse("# a comment\n"
                "SEGMENTS { CODE: load = ROM; }   # another\n"
                "MEMORY { ROM: start = $C000, size = $4000; }\n"
                "SEGMENTS {\n"
                "    DATA: load = RAM;\n"
                "}\n"
                "MEMORY {}\n"
                "MEMORY { RAM: start = 0, size = $1000; }"));
    CHECK_INT_EQ(cfg.nmems, 2);
    CHECK_STR_EQ(mem_name(1), "RAM");
    CHECK_INT_EQ(cfg.nsegs, 2);
    CHECK_INT_EQ(cfg.segs[0].load, 0);
    CHECK_INT_EQ(cfg.segs[1].load, 1);

    CHECK(parse(""));
    CHECK_INT_EQ(cfg.nmems, 0);
    CHECK_INT_EQ(cfg.nsegs, 0);
    CHECK(parse("\r\n  # only a comment"));
}

/* The largest areas and values that fit. */
static void test_limits(void)
{
    CHECK(parse("MEMORY { ALL: start = 0, size = $10000; TOP: start = $FFFF, size = 1;\n"
                "         NONE: start = $FFFF, size = 0; }\n"
                "SEGMENTS { S: load = ALL, align = $10000, start = $FFFF; }"));
    CHECK_INT_EQ(cfg.mems[0].size, 0x10000);
    CHECK_INT_EQ(cfg.segs[0].align, 0x10000);

    CHECK_STR_EQ(errors("MEMORY { M: start = $10000, size = 0; }"),
                 "1:21: start must be at most $FFFF");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = $10001; }"),
                 "1:31: size must be at most $10000");
    CHECK_STR_EQ(errors("MEMORY { M: start = $8000, size = $8001; }"),
                 "1:10: memory area 'M' ends past $FFFF");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1, fillval = 256; }"),
                 "1:44: fillval must be at most $FF");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1; }\n"
                        "SEGMENTS { A: load = M, align = 3; B: load = M, align = 0;\n"
                        "           C: load = M, align = $20000; }"),
                 "2:33: align must be a power of two\n"
                 "2:57: align must be a power of two\n"
                 "3:33: align must be at most $10000");
    CHECK_STR_EQ(errors("MEMORY { M: start = $FFFFFFFF, size = 0; }"),
                 "1:21: start must be at most $FFFF");
    CHECK_STR_EQ(errors("MEMORY { M: start = $100000000, size = 0; }"),
                 "1:21: number is too large");
    CHECK_STR_EQ(errors("MEMORY { M: start = 4294967296, size = 0; }"),
                 "1:21: number is too large");
}

static void test_missing_and_duplicate(void)
{
    CHECK_STR_EQ(errors("MEMORY {\n  A: size = 1;\n  B: start = 1;\n  C: ;\n}"),
                 "2:3: memory area 'A' needs a start\n"
                 "3:3: memory area 'B' needs a size\n"
                 "4:3: memory area 'C' needs a start and a size");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1; }\n"
                        "SEGMENTS { CODE: type = ro; }"),
                 "2:12: segment 'CODE' needs a load area (load = ...)");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1; }\n"
                        "SEGMENTS { CODE: load = m; DATA: load = RAM; }"),
                 "2:25: there is no memory area 'm'\n"
                 "2:41: there is no memory area 'RAM'");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1; }\n"
                        "MEMORY { M: start = 1, size = 1; }"),
                 "2:10: memory area 'M' is defined twice\n"
                 "1:10: note: the first definition is here");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1; }\n"
                        "SEGMENTS { S: load = M; M: load = M; S: load = M; }"),
                 "2:38: segment 'S' is defined twice\n"
                 "2:12: note: the first definition is here");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, start = 1, size = 1; }"),
                 "1:24: 'start' is given twice");
}

static void test_unsupported(void)
{
    CHECK_STR_EQ(errors("\n  formats {}"), "2:3: the formats section is not supported");
    CHECK_STR_EQ(errors("MEMORY {}\nSTUFF {}"), "2:1: unknown section 'STUFF'");
    /* Attributes are reported, and parsing goes on. */
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1, bank = 2, colour = red; }\n"
                        "SEGMENTS { S: load = M, bank = 1; }"),
                 "1:34: memory area attribute 'bank' is not supported\n"
                 "1:44: unknown memory area attribute 'colour'\n"
                 "2:25: unknown segment attribute 'bank'");
}

static void test_syntax_errors(void)
{
    /* Parsing stops at the first syntax error. */
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1 }"),
                 "1:33: expected an attribute or ';', found '}'");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1;"),
                 "1:33: expected a memory area name or '}', found the end of the file");
    CHECK_STR_EQ(errors("MEMORY M: start = 0;"), "1:8: expected '{', found 'M'");
    CHECK_STR_EQ(errors("MEMORY { M start = 0; }"), "1:12: expected ':', found 'start'");
    CHECK_STR_EQ(errors("MEMORY { M: start 0; }"), "1:19: expected '=', found '0'");
    CHECK_STR_EQ(errors("MEMORY { M: start = ; }"), "1:21: expected a number, found ';'");
    CHECK_STR_EQ(errors("MEMORY { M: start = (1 + 2; }"), "1:27: expected ')', found ';'");
    CHECK_STR_EQ(errors("MEMORY { M: start = 1 +; }"), "1:24: expected a number, found ';'");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1, fill = 1; }"),
                 "1:41: expected yes or no, found '1'");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1, type = rx; }"),
                 "1:41: expected ro or rw, found 'rx'");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1, type = bss; }"),
                 "1:41: expected ro or rw, found 'bss'");
    CHECK_STR_EQ(errors("SEGMENTS { S: load = M, type = rx; }"),
                 "1:32: expected ro, rw or bss, found 'rx'");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1, file = out; }"),
                 "1:41: expected a file name or %O, found 'out'");
    CHECK_STR_EQ(errors("SEGMENTS { S: load = \"M\"; }"),
                 "1:22: expected a memory area name, found a string");
    CHECK_STR_EQ(errors("SEGMENTS { 3: load = M; }"),
                 "1:12: expected a segment name or '}', found '3'");
    CHECK_STR_EQ(errors("{}"),
                 "1:1: expected MEMORY, SEGMENTS, FILES, SYMBOLS or FEATURES, found '{'");
    CHECK_STR_EQ(errors("MEMORY { M: colour = ; }"),
                 "1:13: unknown memory area attribute 'colour'\n"
                 "1:22: expected a value, found ';'");
}

static void test_files(void)
{
    /* Before MEMORY or after it; a file named again adds to its entry. */
    CHECK(parse("FILES { %O: format = ihex; \"a.bin\": ; }\n"
                "MEMORY { M: start = 0, size = 1; N: start = 1, size = 1, file = \"a.bin\";\n"
                "         P: start = 2, size = 1, file = \"b.s19\";\n"
                "         Q: start = 3, size = 1, file = \"\"; }\n"
                "FILES { \"a.bin\": format = binary; \"b.s19\": FORMAT = SRec; \"\": format = bin; }\n"));
    CHECK_STR_EQ(sb_cstr(&messages), "");
    CHECK_INT_EQ(cfg.nfiles, 4);
    CHECK_INT_EQ(config_format(&cfg, 0), CFG_FORMAT_IHEX);
    CHECK_INT_EQ(config_format(&cfg, 1), CFG_FORMAT_BIN);
    CHECK_INT_EQ(config_format(&cfg, 2), CFG_FORMAT_SREC);
    CHECK_INT_EQ(config_format(&cfg, 3), CFG_FORMAT_BIN);
    /* Without FILES, every file is a binary image. */
    CHECK(parse("MEMORY { M: start = 0, size = 1; }"));
    CHECK_INT_EQ(config_format(&cfg, 0), CFG_FORMAT_BIN);
    CHECK(parse("MEMORY { M: start = 0, size = 1; }\nFILES { %O: format = FLEX; }"));
    CHECK_INT_EQ(config_format(&cfg, 0), CFG_FORMAT_FLEX);

    /* Errors. */
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1; }\n"
                        "FILES { %O: format = srec, format = ihex; %O: format = bin; }"),
                 "2:28: the format of %O is given twice\n"
                 "2:13: note: it was first given here\n"
                 "2:47: the format of %O is given twice\n"
                 "2:28: note: it was first given here");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1, file = \"\"; }\n"
                        "FILES { \"x.bin\": format = bin; %O: format = bin; }"),
                 "2:9: no memory area is written to file 'x.bin'\n"
                 "2:32: no memory area is written to %O");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1; }\nFILES { %O: fmt = bin; }"),
                 "2:13: unknown file attribute 'fmt'");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1; }\nFILES { %O: format = hex; }"),
                 "2:22: expected bin, srec, ihex or flex, found 'hex'");
    CHECK_STR_EQ(errors("FILES { ROM: format = bin; }"),
                 "1:9: expected a file name, %O or '}', found 'ROM'");
}

static void test_token_errors(void)
{
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1, file = \"a.bin; }"),
                 "1:41: unterminated string");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0x10; }"), "1:22: invalid digit 'x' in a number");
    CHECK_STR_EQ(errors("MEMORY { M: start = $12G4; }"), "1:24: invalid digit 'G' in a number");
    CHECK_STR_EQ(errors("MEMORY { M: start = %102; }"), "1:24: invalid digit '2' in a number");
    CHECK_STR_EQ(errors("MEMORY { M: start = $; }"), "1:21: expected digits after '$'");
    CHECK_STR_EQ(errors("MEMORY { M: file = %Ox; }"), "1:21: invalid digit 'O' in a number");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1, file = ?; }"),
                 "1:41: unexpected character '?'");
    CHECK_STR_EQ(errors("MEMORY { M: start = \x01; }"),
                 "1:21: unexpected character (byte $01)");
}

/* Numbers in expressions, computed as the file is read. */
static void test_expressions(void)
{
    CHECK(parse("MEMORY { M: start = $1000 + 2 * $100, size = ($2000 - $1000) / 2, fillval = -1 + 256; }\n"
                "SEGMENTS { S: load = M, align = 2 * 2, start = $1200 + -(-4); }"));
    CHECK_STR_EQ(sb_cstr(&messages), "");
    CHECK_INT_EQ(cfg.mems[0].start, 0x1200);
    CHECK_INT_EQ(cfg.mems[0].size, 0x800);
    CHECK_INT_EQ(cfg.mems[0].fillval, 0xFF);
    CHECK_INT_EQ(cfg.segs[0].align, 4);
    CHECK_INT_EQ(cfg.segs[0].start, 0x1204);
    CHECK_INT_EQ(cfg.npending, 0);

    /* Checked as numbers are; a negative value is taken as its 32 bits. */
    CHECK_STR_EQ(errors("MEMORY { M: start = $8000 * 2, size = 1; }"),
                 "1:21: start must be at most $FFFF");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0 - 1, size = 1; }"),
                 "1:21: start must be at most $FFFF");
    CHECK_STR_EQ(errors("MEMORY { M: start = $F000, size = $800 * 4; }"),
                 "1:10: memory area 'M' ends past $FFFF");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1; }\nSEGMENTS { S: load = M, align = 6 / 2; }"),
                 "2:33: align must be a power of two");
    CHECK_STR_EQ(errors("MEMORY { M: start = 1 / 0, size = 1; }"), "1:23: division by zero");

    /*
     * %S: $200, or STARTADDRESS's default from where it is (as in ld65:
     * not before it), or -S.
     */
    CHECK(parse("MEMORY { M: start = %S, size = $1000 - %S; }"));
    CHECK_INT_EQ(cfg.mems[0].start, 0x200);
    CHECK_INT_EQ(cfg.mems[0].size, 0xE00);
    CHECK(parse("MEMORY { M: start = %S + 1, size = 1; }\n"
                "FEATURES { STARTADDRESS: default = $1000; }\n"
                "MEMORY { N: start = %S + 1, size = 1; }"));
    CHECK_INT_EQ(cfg.mems[0].start, 0x201);
    CHECK_INT_EQ(cfg.mems[1].start, 0x1001);
    CHECK_INT_EQ(cfg.npending, 0);
    config_free(&cfg);
    config_init(&cfg);
    config_set_start_address(&cfg, 0x3000);
    const char *text = "FEATURES { startaddress: DEFAULT = $1000; }\nMEMORY { M: start = %S, size = 1; }";
    CHECK(config_parse(&cfg, "test.cfg", text, strlen(text)));
    CHECK_INT_EQ(cfg.mems[0].start, 0x3000);
    CHECK_STR_EQ(errors("MEMORY { M: start = %S * $100, size = 1; }"),
                 "1:21: start must be at most $FFFF");
    CHECK_STR_EQ(errors("MEMORY { M: file = %Sx; }"), "1:21: invalid digit 'S' in a number");
}

/* What config_resolve's tests look up: a = 3, b = 5, placed isn't constant. */
static CfgLookup test_lookup(void *ctx, const char *name, int32_t *value)
{
    (void)ctx;
    if (strcmp(name, "a") == 0 || strcmp(name, "b") == 0) {
        *value = name[0] == 'a' ? 3 : 5;
        return CFG_LOOKUP_OK;
    }
    if (strcmp(name, "placed") == 0)
        return CFG_LOOKUP_NOT_CONSTANT;
    return CFG_LOOKUP_UNDEFINED;
}

/* config_resolve's diagnostics (after a successful parse of `text`). */
static const char *resolve_errors(const char *text)
{
    if (!parse(text))
        return "(didn't parse)";
    diag_set_sink(capture_sink, NULL);
    bool ok = config_resolve(&cfg, test_lookup, NULL);
    diag_set_sink(NULL, NULL);
    return ok ? "(resolved without errors)" : sb_cstr(&messages);
}

/* Values that name symbols wait for config_resolve. */
static void test_pending(void)
{
    CHECK(parse("MEMORY { M: start = $1000 + a, size = b * $100, fillval = a; }\n"
                "SEGMENTS { S: load = M, start = $1100 + b, align = a - 2; }"));
    CHECK_INT_EQ(cfg.npending, 5);
    CHECK_INT_EQ(cfg.mems[0].start, 0);
    CHECK(cfg.segs[0].has_start);
    diag_set_sink(capture_sink, NULL);
    CHECK(config_resolve(&cfg, test_lookup, NULL));
    diag_set_sink(NULL, NULL);
    CHECK_STR_EQ(sb_cstr(&messages), "");
    CHECK_INT_EQ(cfg.npending, 0);
    CHECK_INT_EQ(cfg.mems[0].start, 0x1003);
    CHECK_INT_EQ(cfg.mems[0].size, 0x500);
    CHECK_INT_EQ(cfg.mems[0].fillval, 3);
    CHECK_INT_EQ(cfg.segs[0].start, 0x1105);
    CHECK_INT_EQ(cfg.segs[0].align, 1);

    CHECK_STR_EQ(resolve_errors("MEMORY { M: start = nobody + 1, size = 1; }"),
                 "1:21: 'nobody' is used in the linker configuration, but nothing defines it");
    CHECK_STR_EQ(resolve_errors("MEMORY { M: start = 0, size = placed; }"),
                 "1:31: the size of memory area 'M' can't depend on 'placed', which isn't known "
                 "until the segments are placed");
    CHECK_STR_EQ(resolve_errors("MEMORY { M: start = $FFFF, size = a; }"),
                 "1:10: memory area 'M' ends past $FFFF");
    CHECK_STR_EQ(resolve_errors("MEMORY { M: start = 0, size = 1; }\n"
                                "SEGMENTS { S: load = M, align = a; }"),
                 "2:33: align must be a power of two");
    CHECK_STR_EQ(resolve_errors("MEMORY { M: start = a / (b - 5), size = 1; }"),
                 "1:23: division by zero");
}

/* run, offset, align_load and a segment's fillval. */
static void test_load_and_run(void)
{
    CHECK(parse("MEMORY { ROM: start = $8000, size = $100; RAM: start = 0, size = $100; }\n"
                "SEGMENTS {\n"
                "  DATA: load = ROM, run = RAM, align = 4, align_load = $10, fillval = $EE;\n"
                "  VEC: load = ROM, offset = $F0 + 2;\n"
                "  ZERO: load = RAM, offset = 0, align = 2;\n"
                "}"));
    CHECK_STR_EQ(sb_cstr(&messages), "");
    const CfgSegment *s = &cfg.segs[0];
    CHECK_INT_EQ(s->load, 0);
    CHECK_INT_EQ(s->run, 1);
    CHECK_INT_EQ(s->align, 4);
    CHECK_INT_EQ(s->align_load, 0x10);
    CHECK(s->has_fillval);
    CHECK_INT_EQ(s->fillval, 0xEE);
    CHECK(!s->has_offset);
    s = &cfg.segs[1];
    CHECK_INT_EQ(s->run, 0);
    CHECK(s->has_offset);
    CHECK_INT_EQ(s->offset, 0xF2);
    CHECK(!s->has_start);
    CHECK(cfg.segs[2].has_offset);
    CHECK_INT_EQ(cfg.segs[2].offset, 0);

    /* Areas may be defined after the segments that name them. */
    CHECK(parse("SEGMENTS { D: load = ROM, run = RAM; }\n"
                "MEMORY { RAM: start = 0, size = 1; ROM: start = 1, size = 1; }"));
    CHECK_INT_EQ(cfg.segs[0].load, 1);
    CHECK_INT_EQ(cfg.segs[0].run, 0);

    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1; }\n"
                        "SEGMENTS { S: load = M, run = R; }"),
                 "2:31: there is no memory area 'R'");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1; }\n"
                        "SEGMENTS { S: load = M, start = 0, offset = 0; }"),
                 "2:12: segment 'S' has both a start and an offset");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1; }\n"
                        "SEGMENTS { S: load = M, run = M, run = M; }"),
                 "2:34: 'run' is given twice");
    CHECK_STR_EQ(errors("MEMORY { M: start = 0, size = 1; }\n"
                        "SEGMENTS { S: load = M, offset = $10000, align = 6,\n"
                        "           fillval = $100; T: load = M, run = N, align_load = 0; }"),
                 "2:34: offset must be at most $FFFF\n"
                 "2:50: align must be a power of two\n"
                 "3:22: fillval must be at most $FF\n"
                 "3:63: align_load must be a power of two\n"
                 "3:47: there is no memory area 'N'");

    /* As in ld65, warnings: align_load where it runs where it loads, and bss loaded apart. */
    CHECK(parse("MEMORY { M: start = 0, size = 1; R: start = 1, size = 1; }\n"
                "SEGMENTS { S: load = M, align_load = 2; T: load = M, run = M, align_load = 4;\n"
                "           B: load = M, run = R, type = bss; }"));
    CHECK_STR_EQ(sb_cstr(&messages),
                 "2:12: segment 'S' runs in its load area, so align_load does nothing\n"
                 "2:41: segment 'T' runs in its load area, so align_load does nothing\n"
                 "3:12: segment 'B' is bss, but it has a load area apart from its run area "
                 "(space is kept in both)");
}

static void test_symbols(void)
{
    config_free(&cfg);
    config_init(&cfg);
    config_define(&cfg, "dee", 7);
    const char *text = "SYMBOLS {\n"
                       "  e: type = export, value = dee * 2;\n"
                       "  i: TYPE = Import, addrsize = direct;\n"
                       "  w: value = %S, type = weak, addrsize = abs;\n"
                       "}\n";
    CHECK(config_parse(&cfg, "test.cfg", text, strlen(text)));
    CHECK_INT_EQ(cfg.nsyms, 4);
    CHECK_STR_EQ(strpool_str(&cfg.pool, cfg.syms[0].name), "dee");
    CHECK_INT_EQ(cfg.syms[0].kind, CFG_SYM_DEFINE);
    CHECK_INT_EQ(cfg.syms[1].kind, CFG_SYM_EXPORT);
    CHECK_INT_EQ(cfg.syms[1].pos.line, 2);
    CHECK_INT_EQ(cfg.syms[2].kind, CFG_SYM_IMPORT);
    CHECK(cfg.syms[2].direct);
    CHECK(cfg.syms[2].value == NULL);
    CHECK_INT_EQ(cfg.syms[3].kind, CFG_SYM_WEAK);
    CHECK(!cfg.syms[3].direct);
    int32_t v = 0;
    CHECK_INT_EQ(config_eval(&cfg, cfg.syms[3].value, test_lookup, NULL, NULL, &v),
                 CFG_LOOKUP_OK);
    CHECK_INT_EQ(v, 0x200);

    CHECK_STR_EQ(errors("SYMBOLS { s: value = 1; }"),
                 "1:11: symbol 's' needs a type (type = export, import or weak)");
    CHECK_STR_EQ(errors("SYMBOLS { s: type = export; }"), "1:11: symbol 's' needs a value (value = ...)");
    CHECK_STR_EQ(errors("SYMBOLS { s: type = import, value = 1; }"),
                 "1:11: symbol 's' is imported, so it can't have a value");
    CHECK_STR_EQ(errors("SYMBOLS { s: type = weak, value = 1, type = weak, colour = 2; }"),
                 "1:38: 'type' is given twice\n"
                 "1:51: unknown symbol attribute 'colour'");
    CHECK_STR_EQ(errors("SYMBOLS { s: type = import; s: type = import; }"),
                 "1:29: symbol 's' is defined twice\n"
                 "1:11: note: the first definition is here");
    CHECK_STR_EQ(errors("SYMBOLS { s: type = global; }"),
                 "1:21: expected export, import or weak, found 'global'");
    CHECK_STR_EQ(errors("SYMBOLS { s: type = import, addrsize = zp; }"),
                 "1:40: expected direct or absolute, found 'zp'");
}

static void test_features(void)
{
    CHECK(parse("FEATURES { STARTADDRESS: default = $10 * $10; }"));
    CHECK_INT_EQ(cfg.start_address, 0x100);
    CHECK_STR_EQ(errors("FEATURES { STARTADDRESS: default = 1; STARTADDRESS: default = 2; }"),
                 "1:39: STARTADDRESS is given twice");
    CHECK_STR_EQ(errors("FEATURES { STARTADDRESS: default = x; }"),
                 "1:36: the default start address must be a number");
    CHECK_STR_EQ(errors("FEATURES { STARTADDRESS: default = $10000; }"),
                 "1:36: default must be at most $FFFF");
    CHECK_STR_EQ(errors("FEATURES { STARTADDRESS: ; }"),
                 "1:12: STARTADDRESS needs a default (default = address)");
    CHECK_STR_EQ(errors("FEATURES { CONDES: segment = RODATA, type = constructor; colours: x; }"),
                 "1:12: the CONDES feature is not supported\n"
                 "1:58: unknown feature 'colours'");
}

int main(void)
{
    RUN_TEST(test_example);
    RUN_TEST(test_defaults);
    RUN_TEST(test_values);
    RUN_TEST(test_layout);
    RUN_TEST(test_limits);
    RUN_TEST(test_missing_and_duplicate);
    RUN_TEST(test_unsupported);
    RUN_TEST(test_syntax_errors);
    RUN_TEST(test_files);
    RUN_TEST(test_token_errors);
    RUN_TEST(test_expressions);
    RUN_TEST(test_pending);
    RUN_TEST(test_load_and_run);
    RUN_TEST(test_symbols);
    RUN_TEST(test_features);
    config_free(&cfg);
    sb_free(&messages);
    return test_finish();
}
