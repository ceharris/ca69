/* Tests for object output (objout): what ca69 writes for a source. */

#include <stdlib.h>
#include <string.h>

#include "ca69/objout.h"
#include "common/diag.h"
#include "common/mem.h"
#include "test.h"

static char *first_error;

static void capture_sink(const Diag *d, void *ctx)
{
    (void)ctx;
    if (d->severity >= DIAG_ERROR && !first_error)
        first_error = xstrdup(d->message);
}

/* The object for `text`, as obj_print describes it, or "error: <message>". */
static char *object_of(const char *text, const AsmOptions *opt)
{
    free(first_error);
    first_error = NULL;
    Asm a;
    asm_init(&a, opt);
    ObjFile obj;
    obj_init(&obj);
    diag_set_sink(capture_sink, NULL);
    bool ok = asm_assemble(&a, "t.s", text, strlen(text)) && objout_build(&a, &obj);
    diag_set_sink(NULL, NULL);
    StrBuf sb = STRBUF_INIT;
    if (ok && !first_error) {
        /* The object survives encoding, too. */
        StrBuf enc = STRBUF_INIT;
        ObjFile back;
        obj_init(&back);
        if (obj_encode(&obj, &enc) &&
            obj_decode(&back, "t.o", (const uint8_t *)sb_cstr(&enc), enc.len))
            obj_print(&sb, &back);
        else
            sb_append(&sb, "error: doesn't encode");
        obj_free(&back);
        sb_free(&enc);
    } else {
        sb_printf(&sb, "error: %s", first_error ? first_error : "(no message)");
    }
    obj_free(&obj);
    asm_free(&a);
    return sb_detach(&sb);
}

static void check_object_(const char *text, const char *expect, int line)
{
    AsmOptions opt;
    asm_default_options(&opt);
    char *got = object_of(text, &opt);
    if (strcmp(got, expect) != 0)
        test_fail_(__FILE__, line, "'%s':\ngot:\n%sexpected:\n%s", text, got, expect);
    free(got);
}

#define CHECK_OBJECT(text, expect) check_object_((text), (expect), __LINE__)

static void test_segments(void)
{
    CHECK_OBJECT("nop", "segment CODE: absolute, align 1, 1 bytes\n"
                        "  0000: 12\n");
    /* Segments without bytes or references aren't written. */
    CHECK_OBJECT("", "");
    CHECK_OBJECT(".segment \"DATA\"\nnop\n.segment \"BSS\"",
                 "segment DATA: absolute, align 1, 1 bytes\n"
                 "  0000: 12\n");
    /* An empty segment is written when something refers to it. */
    CHECK_OBJECT(".export e\n.segment \"BSS\"\ne:",
                 "segment BSS: absolute, align 1, 0 bytes\n"
                 "export e: absolute label = [BSS]  at t.s:3:1\n");
    /* Code known when assembling has no fixups. */
    CHECK_OBJECT("l: bra l\nldb #e-l\ne:",
                 "segment CODE: absolute, align 1, 4 bytes\n"
                 "  0000: 20 fe c6 04\n");
}

static void test_fixups(void)
{
    CHECK_OBJECT("jsr l\nl: rts", "segment CODE: absolute, align 1, 4 bytes\n"
                                  "  0000: bd 00 00 39\n"
                                  "  fixup 0001 WORD = (+ [CODE] 3)  at t.s:1:5\n");
    CHECK_OBJECT("lda #.hibyte(l)\nl:", "segment CODE: absolute, align 1, 2 bytes\n"
                                        "  0000: 86 00\n"
                                        "  fixup 0001 BYTE = (.hibyte (+ [CODE] 2))  at t.s:1:6\n");
    CHECK_OBJECT("lda <l\nl: nop", "segment CODE: absolute, align 1, 3 bytes\n"
                                   "  0000: 96 00 12\n"
                                   "  fixup 0001 DIRECT = (+ [CODE] 2)  at t.s:1:6\n");
    CHECK_OBJECT("ldd #l*2-1\nl:", "segment CODE: absolute, align 1, 3 bytes\n"
                                   "  0000: cc 00 00\n"
                                   "  fixup 0001 WORD = (+ (* [CODE] 2) 5)  at t.s:1:6\n");
    CHECK_OBJECT("ldd #-l\nl:", "segment CODE: absolute, align 1, 3 bytes\n"
                                "  0000: cc 00 00\n"
                                "  fixup 0001 WORD = (- (neg [CODE]) 3)  at t.s:1:6\n");

    /* Relative operands are offsets from the next byte; 8-bit ones wrap. */
    CHECK_OBJECT("nop\nbra d\n.segment \"DATA\"\nd: rts",
                 "segment CODE: absolute, align 1, 3 bytes\n"
                 "  0000: 12 20 00\n"
                 "  fixup 0002 SBYTE = (- (& (+ (- (- [DATA] [CODE]) 3) 32768) 65535) 32768)"
                 "  at t.s:2:5\n"
                 "segment DATA: absolute, align 1, 1 bytes\n"
                 "  0000: 39\n");
    CHECK_OBJECT("lbra $1000", "segment CODE: absolute, align 1, 3 bytes\n"
                               "  0000: 16 00 00\n"
                               "  fixup 0001 WRAP16 = (+ (neg [CODE]) 4093)  at t.s:1:6\n");
}

static void test_imports_and_exports(void)
{
    CHECK_OBJECT(".import f\njsr f", "segment CODE: absolute, align 1, 3 bytes\n"
                                     "  0000: bd 00 00\n"
                                     "  fixup 0001 WORD = f  at t.s:2:5\n"
                                     "import f: absolute  at t.s:1:9\n");
    CHECK_OBJECT(".import f\nlda f+2,x", "segment CODE: absolute, align 1, 4 bytes\n"
                                         "  0000: a6 89 00 00\n"
                                         "  fixup 0002 WORD = (+ f 2)  at t.s:2:5\n"
                                         "import f: absolute  at t.s:1:9\n");
    CHECK_OBJECT(".import f\nlda <<f,x", "segment CODE: absolute, align 1, 2 bytes\n"
                                         "  0000: a6 00\n"
                                         "  fixup 0001 OFFSET5 = f  at t.s:2:7\n"
                                         "import f: absolute  at t.s:1:9\n");
    /* Imports are numbered in order of first use; unused ones are left out. */
    CHECK_OBJECT(".import f, g, unused\nldd #g-f", "segment CODE: absolute, align 1, 3 bytes\n"
                                                   "  0000: cc 00 00\n"
                                                   "  fixup 0001 WORD = (- g f)  at t.s:2:6\n"
                                                   "import g: absolute  at t.s:1:12\n"
                                                   "import f: absolute  at t.s:1:9\n");
    CHECK_OBJECT(".import f\nlbra f", "segment CODE: absolute, align 1, 3 bytes\n"
                                      "  0000: 16 00 00\n"
                                      "  fixup 0001 WRAP16 = (- (- f [CODE]) 3)  at t.s:2:6\n"
                                      "import f: absolute  at t.s:1:9\n");
    /* = constants are substituted. */
    CHECK_OBJECT(".import f\nh = .hibyte(f)\nlda #h", "segment CODE: absolute, align 1, 2 bytes\n"
                                                      "  0000: 86 00\n"
                                                      "  fixup 0001 BYTE = (.hibyte f)  at t.s:3:6\n"
                                                      "import f: absolute  at t.s:1:9\n");

    CHECK_OBJECT(".export s, e, k\ns: nop\ne:\nk = e - s",
                 "segment CODE: absolute, align 1, 1 bytes\n"
                 "  0000: 12\n"
                 "export s: absolute label = [CODE]  at t.s:2:1\n"
                 "export e: absolute label = (+ [CODE] 1)  at t.s:3:1\n"
                 "export k: direct constant = 1  at t.s:4:1\n");
    CHECK_OBJECT(".import f\n.export g\ng = f + 1", "import f: absolute  at t.s:1:9\n"
                                                    "export g: absolute constant = (+ f 1)  at t.s:3:1\n");
}

/* .forceimport: written whether used or not, after the imports used. */
static void test_forceimport(void)
{
    CHECK_OBJECT(".forceimport f", "import f: absolute  at t.s:1:14\n");
    CHECK_OBJECT(".forceimport f, g: direct, f", "import f: absolute  at t.s:1:14\n"
                                                 "import g: direct  at t.s:1:17\n");
    CHECK_OBJECT(".forceimport f, g\n.import h\nldd #g+h",
                 "segment CODE: absolute, align 1, 3 bytes\n"
                 "  0000: cc 00 00\n"
                 "  fixup 0001 WORD = (+ g h)  at t.s:3:6\n"
                 "import g: absolute  at t.s:1:17\n"
                 "import h: absolute  at t.s:2:9\n"
                 "import f: absolute  at t.s:1:14\n");
    /* Imports are by name, so one in a scope is the same import. */
    CHECK_OBJECT(".proc p\n.forceimport f\n.endproc\n.forceimport f",
                 "import f: absolute  at t.s:2:14\n");
    CHECK_OBJECT(".forceimport g\n.global g", "import g: absolute  at t.s:1:14\n");

    /* As in ca65, not also with .import, or with another size. */
    CHECK_OBJECT(".import f\n.forceimport f",
                 "error: 'f' was imported with .import, so it can't be imported with "
                 ".forceimport");
    CHECK_OBJECT(".forceimport f\n.import f",
                 "error: 'f' was imported with .forceimport, so it can't be imported with "
                 ".import");
    CHECK_OBJECT(".forceimport f\n.forceimport f: direct",
                 "error: 'f' was declared absolute, so it can't be declared direct");
    CHECK_OBJECT(".forceimport f\nf: nop", "error: 'f' is imported, so it can't be defined here");
    CHECK_OBJECT("f = 1\n.forceimport f",
                 "error: 'f' is defined in this file, so it can't be imported");
    CHECK_OBJECT(".forceimport @f", "error: cheap local '@f' can't be imported");
    CHECK_OBJECT(".forceimport f = 1", "error: expected end of line, found '='");
}

static void test_org(void)
{
    /* Labels in an .org region are constants; the bytes stay in the segment. */
    CHECK_OBJECT(".export l\nnop\n.org $8000\nl: bra l\njmp l",
                 "segment CODE: absolute, align 1, 6 bytes\n"
                 "  0000: 12 20 fe 7e 80 00\n"
                 "export l: absolute label = 32768  at t.s:4:1\n");
    /* Branches between an .org region and relocatable code are left for the linker. */
    CHECK_OBJECT("nop\n.org $8000\nlbra r\n.reloc\nr: lbra l\n.org $9000\nl:",
                 "segment CODE: absolute, align 1, 7 bytes\n"
                 "  0000: 12 16 00 00 16 00 00\n"
                 "  fixup 0002 WRAP16 = (- [CODE] 32767)  at t.s:3:6\n"
                 "  fixup 0005 WRAP16 = (+ (neg [CODE]) 36857)  at t.s:5:9\n");
    CHECK_OBJECT(".org $8000\nbra d\n.segment \"DATA\"\nd:",
                 "segment CODE: absolute, align 1, 2 bytes\n"
                 "  0000: 20 00\n"
                 "  fixup 0001 SBYTE = (- (& (+ (- [DATA] 32770) 32768) 65535) 32768)"
                 "  at t.s:2:5\n"
                 "segment DATA: absolute, align 1, 0 bytes\n");

    /* AsmOptions.absolute is an implicit .org at the start of CODE. */
    AsmOptions opt;
    asm_default_options(&opt);
    opt.absolute = true;
    opt.org = 0x1000;
    char *got = object_of(".export l\nl: jmp l", &opt);
    CHECK_STR_EQ(got, "segment CODE: absolute, align 1, 3 bytes\n"
                      "  0000: 7e 10 00\n"
                      "export l: absolute label = 4096  at t.s:2:1\n");
    free(got);
    got = object_of("", &opt); /* nothing to write */
    CHECK_STR_EQ(got, "");
    free(got);

    /* With -i (.case -), names are upper-case in the object, as in ca65. */
    asm_default_options(&opt);
    opt.scan.ignore_case = true;
    got = object_of(".export lowUp\nLowup = 1\n.case +\n.export Mixed\nMixed = 2", &opt);
    CHECK_STR_EQ(got, "export LOWUP: direct constant = 1  at t.s:2:1\n"
                      "export Mixed: direct constant = 2  at t.s:5:1\n");
    free(got);
}

static void test_address_sizes(void)
{
    CHECK_OBJECT(".segment \"DP\": direct\n"
                 "v: .res 1\n"
                 ".segment \"CODE\"\n"
                 ".importdp i\n"
                 ".import j\n"
                 ".globaldp g\n"
                 ".export v, w, k, big, c, a: absolute\n"
                 ".global d = 1\n"
                 "w = v + 1\n"
                 "k = 3\n"
                 "big = $1234\n"
                 "a = 2\n"
                 "c: lda i\n"
                 "lda j\n"
                 "lda g\n",
                 "segment CODE: absolute, align 1, 7 bytes\n"
                 "  0000: 96 00 b6 00 00 96 00\n"
                 "  fixup 0001 DIRECT = i  at t.s:13:8\n"
                 "  fixup 0003 WORD = j  at t.s:14:5\n"
                 "  fixup 0006 DIRECT = g  at t.s:15:5\n"
                 "segment DP: direct, align 1, 1 bytes\n"
                 "  0000-0000: uninitialized\n"
                 "import i: direct  at t.s:4:11\n"
                 "import j: absolute  at t.s:5:9\n"
                 "import g: direct  at t.s:6:11\n"
                 "export v: direct label = [DP]  at t.s:2:1\n"
                 "export w: direct constant = (+ [DP] 1)  at t.s:9:1\n"
                 "export k: direct constant = 3  at t.s:10:1\n"
                 "export big: absolute constant = 4660  at t.s:11:1\n"
                 "export c: absolute label = [CODE]  at t.s:13:1\n"
                 "export a: absolute constant = 2  at t.s:12:1\n"
                 "export d: direct constant = 1  at t.s:8:9\n");
}

/* Assertions the assembler doesn't check are written for the linker. */
static void test_asserts(void)
{
    CHECK_OBJECT(".assert 1, error\n.assert 1, warning", "");
    CHECK_OBJECT(".import f\n.assert f = 1, error, \"f isn't 1\"",
                 "import f: absolute  at t.s:1:9\n"
                 "assert error: (= f 1) \"f isn't 1\"  at t.s:2:9\n");
    CHECK_OBJECT(".assert l = $1000, warning\nl: nop",
                 "segment CODE: absolute, align 1, 1 bytes\n"
                 "  0000: 12\n"
                 "assert warning: (= [CODE] 4096)  at t.s:1:9\n");
    /* lderror and ldwarning, even with constant values. */
    CHECK_OBJECT(".assert 2 > 1, ldwarning, \"m\"\n.assert 0, lderror",
                 "assert warning: 1 \"m\"  at t.s:1:9\n"
                 "assert error: 0  at t.s:2:9\n");
    /* A segment an assertion refers to is written, even without bytes. */
    CHECK_OBJECT(".segment \"BSS\"\n.assert * < $100, lderror",
                 "segment BSS: absolute, align 1, 0 bytes\n"
                 "assert error: (< [BSS] 256)  at t.s:2:9\n");
}

/*
 * Under an explicit .setdp, direct operands the assembler can't check get
 * page assertions, in source order.
 */
static void test_page_asserts(void)
{
    /* Without .setdp, none. */
    CHECK_OBJECT(".importdp e\nlda e", "segment CODE: absolute, align 1, 2 bytes\n"
                                       "  0000: 96 00\n"
                                       "  fixup 0001 DIRECT = e  at t.s:2:5\n"
                                       "import e: direct  at t.s:1:11\n");
    /* With a page: link-time direct references, forced or not. */
    CHECK_OBJECT(".setdp $20\n.importdp e\n.import f\nlda e\nlda <f+1\nlda f\nlda $2012",
                 "segment CODE: absolute, align 1, 9 bytes\n"
                 "  0000: 96 00 96 00 b6 00 00 96 12\n"
                 "  fixup 0001 DIRECT = e  at t.s:4:5\n"
                 "  fixup 0003 DIRECT = (+ f 1)  at t.s:5:6\n"
                 "  fixup 0005 WORD = f  at t.s:6:5\n"
                 "import e: direct  at t.s:2:11\n"
                 "import f: absolute  at t.s:3:9\n"
                 "assert error: e in page $20  at t.s:4:5\n"
                 "assert error: (+ f 1) in page $20  at t.s:5:6\n");
    /* With a segment: constant addresses too; the forward reference's
       assertion is made after layout, and still comes first. */
    CHECK_OBJECT(".setdp \"DP\"\nlda v\nlda <$2012\n.segment \"DP\": direct\nv: .res 1",
                 "segment CODE: absolute, align 1, 4 bytes\n"
                 "  0000: 96 00 96 12\n"
                 "  fixup 0001 DIRECT = [DP]  at t.s:2:5\n"
                 "segment DP: direct, align 1, 1 bytes\n"
                 "  0000-0000: uninitialized\n"
                 "assert error: [DP] in the page of DP  at t.s:2:5\n"
                 "assert error: 8210 in the page of DP  at t.s:3:6\n");
    /* Instructions with only direct addressing. */
    CHECK_OBJECT(".setcpu \"6309\"\n.setdp 0\n.import f\nband a,1,2,f",
                 "segment CODE: absolute, align 1, 4 bytes\n"
                 "  0000: 11 30 4a 00\n"
                 "  fixup 0003 DIRECT = f  at t.s:4:12\n"
                 "import f: absolute  at t.s:3:9\n"
                 "assert error: f in page $00  at t.s:4:12\n");
}

/*
 * With -g, the debug information: every symbol but unnamed labels, the
 * lines that made bytes or define or use them, the scopes, the files.
 */
static void test_debug_info(void)
{
    AsmOptions opt;
    asm_default_options(&opt);
    opt.debug_info = true;
    const char *src = ".export e\n"
                      "e: nop\n"
                      "@x: nop\n"
                      "f: nop\n"
                      "@x: nop\n"
                      ": nop\n"
                      "k = 5\n"
                      ".macro m\n"
                      ".local l\n"
                      "l: bra l\n"
                      ".endmacro\n"
                      "m\n"
                      ".segment \"DATA\"\n"
                      ".org $c000\n"
                      "r: .byte 0\n";
    char *got = object_of(src, &opt);
    CHECK_STR_EQ(got,
                 "segment CODE: absolute, align 1, 7 bytes\n"
                 "  0000: 12 12 12 12 12 20 fe\n"
                 "segment DATA: absolute, align 1, 1 bytes\n"
                 "  0000: 00\n"
                 "export e: absolute label = [CODE]  at t.s:2:1\n"
                 "file t.s: 129 bytes\n"
                 "scope 0: file, 7 bytes, spans [CODE] 0000-0006, [DATA] 0000-0000\n"
                 "line 0: t.s:1\n"
                 "line 1: t.s:2, spans [CODE] 0000-0000\n"
                 "line 2: t.s:3, spans [CODE] 0001-0001\n"
                 "line 3: t.s:4, spans [CODE] 0002-0002\n"
                 "line 4: t.s:5, spans [CODE] 0003-0003\n"
                 "line 5: t.s:6, spans [CODE] 0004-0004\n"
                 "line 6: t.s:7\n"
                 "line 7: t.s:12, spans [CODE] 0005-0006\n"
                 "line 8: t.s:10 macro 1, spans [CODE] 0005-0006\n"
                 "line 9: t.s:15, spans [DATA] 0000-0000\n"
                 "symbol 0 e: absolute label exported, scope 0, 1 bytes = [CODE] def 1 ref 0"
                 "  at t.s:2:1\n"
                 "symbol 1 @x: absolute label, scope 0, of 0, 1 bytes = (+ [CODE] 1) def 2"
                 "  at t.s:3:1\n"
                 "symbol 2 f: absolute label, scope 0, 1 bytes = (+ [CODE] 2) def 3  at t.s:4:1\n"
                 "symbol 3 @x: absolute label, scope 0, of 2, 1 bytes = (+ [CODE] 3) def 4"
                 "  at t.s:5:1\n"
                 "symbol 4 k: direct constant, scope 0 = 5 def 6  at t.s:7:1\n"
                 "symbol 5 l#1: absolute label, scope 0, 2 bytes = (+ [CODE] 5) def 7 8 ref 7 8"
                 "  at t.s:10:1\n"
                 "symbol 6 r: absolute label, scope 0, 1 bytes = 49152 def 9  at t.s:15:1\n");
    free(got);
    /* Without -g, none. */
    opt.debug_info = false;
    got = object_of(src, &opt);
    CHECK(strstr(got, "\nsymbol ") == NULL && strstr(got, "\nline ") == NULL);
    free(got);
    /* The last .debuginfo decides, with -g or without it; lines before it are recorded. */
    got = object_of("a: nop\n.debuginfo\nb: nop\n.debuginfo -\n.debuginfo on", &opt);
    CHECK(strstr(got, "\nsymbol 0 a: ") != NULL);
    CHECK(strstr(got, "\nsymbol 1 b: ") != NULL);
    CHECK(strstr(got, "\nline 0: t.s:1, spans [CODE] 0000-0000\n") != NULL);
    free(got);
    opt.debug_info = true;
    got = object_of("a: nop\n.debuginfo off", &opt);
    CHECK(strstr(got, "\nsymbol ") == NULL);
    free(got);
}

/*
 * Lines as ca65 records them: a macro call has its expansion's bytes, a
 * body line is one line however often it is read (a span each time),
 * with the expansions open as its count, and `.endrepeat` has the
 * passes' bytes.
 */
static void test_debug_lines(void)
{
    AsmOptions opt;
    asm_default_options(&opt);
    opt.debug_info = true;
    char *got = object_of(".macro in\n"
                          "nop\n"
                          ".endmacro\n"
                          ".macro out\n"
                          "in\n"
                          "lda #1\n"
                          ".endmacro\n"
                          "out\n"
                          ".repeat 2\n"
                          "nop\n"
                          ".endrepeat\n"
                          "out\n",
                          &opt);
    const char *lines = strstr(got, "\nline 0");
    CHECK_STR_EQ(lines ? lines + 1 : got,
                 "line 0: t.s:8, spans [CODE] 0000-0002\n"
                 "line 1: t.s:5 macro 1, spans [CODE] 0000-0000, [CODE] 0005-0005\n"
                 "line 2: t.s:2 macro 2, spans [CODE] 0000-0000, [CODE] 0005-0005\n"
                 "line 3: t.s:6 macro 1, spans [CODE] 0001-0002, [CODE] 0006-0007\n"
                 "line 4: t.s:11, spans [CODE] 0003-0004\n"
                 "line 5: t.s:10 repeat 1, spans [CODE] 0003-0003, [CODE] 0004-0004\n"
                 "line 6: t.s:12, spans [CODE] 0005-0007\n");
    free(got);
}

/*
 * The debug information's symbols: imports, a value that names an import
 * the object hasn't got (written without it), a variable's values as one
 * symbol, structure members and scopes.
 */
static void test_debug_symbols(void)
{
    AsmOptions opt;
    asm_default_options(&opt);
    opt.debug_info = true;
    char *got = object_of(".import used, unused\n"
                          "far = unused + 1\n"
                          "v .set 1\n"
                          "v .set v + 1\n"
                          ".struct pt\n"
                          "xx .byte\n"
                          ".endstruct\n"
                          ".proc p\n"
                          "jsr used\n"
                          ".endproc\n"
                          ".byte v\n",
                          &opt);
    CHECK_STR_EQ(got,
                 "segment CODE: absolute, align 1, 4 bytes\n"
                 "  0000: bd 00 00 02\n"
                 "  fixup 0001 WORD = used  at t.s:9:5\n"
                 "import used: absolute  at t.s:1:9\n"
                 "file t.s: 125 bytes\n"
                 "scope 0: file, 4 bytes, spans [CODE] 0000-0003\n"
                 "scope 1 pt: struct in 0, 1 bytes\n"
                 "scope 2 p: proc in 0, 3 bytes, symbol 4, spans [CODE] 0000-0002\n"
                 "line 0: t.s:1\n"
                 "line 1: t.s:2\n"
                 "line 2: t.s:3\n"
                 "line 3: t.s:4\n"
                 "line 4: t.s:6\n"
                 "line 5: t.s:8\n"
                 "line 6: t.s:9, spans [CODE] 0000-0002\n"
                 "line 7: t.s:11, spans [CODE] 0003-0003\n"
                 "symbol 0 used: absolute import, scope 0 = used def 0 ref 6  at t.s:1:9\n"
                 "symbol 1 far: absolute constant, scope 0 def 1  at t.s:2:1\n"
                 "symbol 2 v: direct constant, scope 0 = 2 def 2 3 ref 3 7  at t.s:4:1\n"
                 "symbol 3 xx: direct constant, scope 1, 1 bytes = 0 def 4  at t.s:6:1\n"
                 "symbol 4 p: absolute label, scope 0, 3 bytes = [CODE] def 5  at t.s:8:7\n");
    free(got);
}

/* The file assembled is the object's first file, though no position names it. */
static void test_main_file(void)
{
    AsmOptions opt;
    asm_default_options(&opt);
    Asm a;
    asm_init(&a, &opt);
    ObjFile obj;
    obj_init(&obj);
    const char *text = "        .byte 1\n";
    CHECK(asm_assemble(&a, "main.s", text, strlen(text)) && objout_build(&a, &obj));
    CHECK_INT_EQ(obj.nfiles, 1);
    CHECK_STR_EQ(srcfile_name(obj.files[0]), "main.s");
    obj_free(&obj);
    asm_free(&a);
}

int main(void)
{
    diag_set_program("test_objout");
    RUN_TEST(test_segments);
    RUN_TEST(test_fixups);
    RUN_TEST(test_imports_and_exports);
    RUN_TEST(test_forceimport);
    RUN_TEST(test_org);
    RUN_TEST(test_address_sizes);
    RUN_TEST(test_asserts);
    RUN_TEST(test_page_asserts);
    RUN_TEST(test_debug_info);
    RUN_TEST(test_debug_lines);
    RUN_TEST(test_debug_symbols);
    RUN_TEST(test_main_file);
    free(first_error);
    return test_finish();
}
