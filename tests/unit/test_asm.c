/*
 * Tests for the assembler (asm, insn): statements, symbols, and the
 * encoding rules that golden files can't cover (ca69-only syntax, error
 * cases where lwasm is more lenient, forward references and relaxation).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ca69/asm.h"
#include "common/diag.h"
#include "common/mem.h"
#include "common/strbuf.h"
#include "test.h"
#include "version.h"

static unsigned errors;
static char *first_error;
static SrcPos first_error_pos;
static unsigned warnings;
static char *first_warning;
static unsigned notes;
static SrcPos last_note_pos;

static void capture_sink(const Diag *d, void *ctx)
{
    (void)ctx;
    if (d->severity == DIAG_NOTE) {
        notes++;
        last_note_pos = d->pos;
    }
    if (d->severity == DIAG_WARNING && warnings++ == 0)
        first_warning = xstrdup(d->message);
    if (d->severity < DIAG_ERROR)
        return;
    if (errors++ == 0) {
        first_error = xstrdup(d->message);
        first_error_pos = d->pos;
    }
}

/*
 * Append a segment's code as "86 12 ...", with ".." for bytes the linker
 * fills in and, after layout, "--" for uninitialized ones.
 */
static void append_code(StrBuf *sb, const Asm *a, size_t seg)
{
    const AsmSegment *sg = &a->segs[seg];
    for (size_t i = 0; i < sg->ncode; i++) {
        if (i)
            sb_appendc(sb, ' ');
        if (a->laid_out && !asm_initialized_byte(a, seg, i))
            sb_append(sb, "--");
        else if (asm_linked_byte(a, seg, i))
            sb_append(sb, "..");
        else
            sb_printf(sb, "%02x", sg->code[i]);
    }
}

/*
 * Assemble `text` and return the code of CODE as "86 12 ...", with ".."
 * for bytes the linker fills in, followed by " | NAME: ..." for each other
 * segment; or "error: <first message>".
 */
static char *assemble_opt(const char *text, const AsmOptions *opt)
{
    errors = 0;
    free(first_error);
    first_error = NULL;
    warnings = 0;
    notes = 0;
    free(first_warning);
    first_warning = NULL;

    Asm a;
    asm_init(&a, opt);
    diag_set_sink(capture_sink, NULL);
    bool ok = asm_assemble(&a, "<test>", text, strlen(text));
    diag_set_sink(NULL, NULL);

    StrBuf sb = STRBUF_INIT;
    if (!ok || errors) {
        sb_printf(&sb, "error: %s", first_error ? first_error : "(no message)");
    } else {
        append_code(&sb, &a, 0);
        for (size_t i = 1; i < a.nsegs; i++) {
            sb_printf(&sb, " | %s:%s", strpool_str(&a.pool, a.segs[i].name),
                      a.segs[i].ncode ? " " : "");
            append_code(&sb, &a, i);
        }
    }
    asm_free(&a);
    return sb_detach(&sb);
}

/* Absolute code at 0; most tests use it. */
static AsmOptions defaults(void)
{
    AsmOptions opt;
    asm_default_options(&opt);
    opt.absolute = true;
    return opt;
}

static void check_opt_(const char *text, const AsmOptions *opt, const char *expect, int line)
{
    char *got = assemble_opt(text, opt);
    bool match = strncmp(expect, "error: ", 7) == 0 ? strstr(got, expect + 7) != NULL
                                                    : strcmp(got, expect) == 0;
    if (strncmp(expect, "error: ", 7) == 0 && strncmp(got, "error: ", 7) != 0)
        match = false;
    if (!match)
        test_fail_(__FILE__, line, "'%s': got \"%s\", expected \"%s\"", text, got, expect);
    free(got);
}

/*
 * CHECK_ASM(text, expect): `expect` is the code as hex bytes, or
 * "error: fragment" for an error whose first message contains fragment.
 */
#define CHECK_ASM(text, expect)                                  \
    do {                                                         \
        AsmOptions o__ = defaults();                             \
        check_opt_((text), &o__, (expect), __LINE__);            \
    } while (0)
#define CHECK_ASM_OPT(text, opt, expect) check_opt_((text), (opt), (expect), __LINE__)

static void test_inherent(void)
{
    CHECK_ASM("nop", "12");
    CHECK_ASM("  NOP\n  swi2\n  Swi3\n  abx\n", "12 10 3f 11 3f 3a");
    CHECK_ASM("nop 1", "error: 'nop' takes no operand");
    CHECK_ASM("nop ; comment", "12");
}

static void test_immediate(void)
{
    CHECK_ASM("lda #$12", "86 12");
    CHECK_ASM("lda #255", "86 ff");
    CHECK_ASM("lda #-128", "86 80");
    CHECK_ASM("lda #256", "error: value 256 doesn't fit in 8 bits");
    CHECK_ASM("lda #-129", "error: value -129 doesn't fit in 8 bits");
    CHECK_ASM("ldd #$1234", "cc 12 34");
    CHECK_ASM("ldd #-1", "cc ff ff");
    CHECK_ASM("ldd #-32768", "cc 80 00");
    CHECK_ASM("ldd #$10000", "error: value 65536 doesn't fit in 16 bits");
    CHECK_ASM("ldd #-32769", "error: doesn't fit in 16 bits");
    CHECK_ASM("cmpd #1", "10 83 00 01");
    CHECK_ASM("cmps #1", "11 8c 00 01");
    CHECK_ASM("sta #1", "error: 'sta' doesn't allow immediate addressing");
    CHECK_ASM("andcc $10", "error: 'andcc' needs an immediate ('#') operand");
    /* Unary < and > aren't byte operators by default. */
    CHECK_ASM("lda #<$1234", "error: '<' forces an operand size");
}

static void test_direct_and_extended(void)
{
    /* DP = 0 is assumed by default, so page-0 addresses are direct. */
    CHECK_ASM("lda $12", "96 12");
    CHECK_ASM("lda $0100", "b6 01 00");
    CHECK_ASM("lda -1", "b6 ff ff");
    CHECK_ASM("lda <$12", "96 12");
    CHECK_ASM("lda >$12", "b6 00 12");
    /* Forcing direct keeps the low byte when no .setdp is in effect. */
    CHECK_ASM("lda <$1234", "96 34");
    CHECK_ASM("lda $10000", "error: value 65536 doesn't fit in 16 bits");
    CHECK_ASM("lda <$10000", "error: value 65536 doesn't fit in 16 bits");
    CHECK_ASM("ldy $1234", "10 be 12 34");
    CHECK_ASM("sts $12", "10 df 12");
    CHECK_ASM("neg $12", "00 12");
    CHECK_ASM("jmp >$12", "7e 00 12");
    CHECK_ASM("leax $10", "error: 'leax' needs an indexed operand");
    CHECK_ASM("lda", "error: 'lda' needs an operand");
    CHECK_ASM("lda $10 $20", "error: expected end of line, found integer 32");
}

static void test_size_prefixes(void)
{
    CHECK_ASM("lda dp:$12", "96 12");
    CHECK_ASM("lda DP:$1234", "96 34");
    CHECK_ASM("lda ext:$12", "b6 00 12");
    CHECK_ASM("lda Ext:$12", "b6 00 12");
    CHECK_ASM("lda b8:$12", "error: 'b8:' sets the size of an indexed offset");
    CHECK_ASM("lda b5:$12", "error: 'b5:'");
    CHECK_ASM("lda b16:$12", "error: 'b16:'");
    CHECK_ASM("lda <<$12", "error: '<<' sets the size of an indexed offset");
    /* Not a prefix: a space before the colon, or an unknown name. */
    CHECK_ASM("lda dp :$12", "error: expected end of line");
    CHECK_ASM("lda foo:$12", "error: expected end of line");
    /* dp::name is a scoped symbol, not a prefix. */
    CHECK_ASM("lda dp::x", "error: there is no scope 'dp'");
}

static void test_setdp(void)
{
    AsmOptions opt = defaults();
    opt.setdp = true;
    opt.dp_page = 0x20;
    CHECK_ASM_OPT("lda $2012", &opt, "96 12");
    CHECK_ASM_OPT("lda $12", &opt, "b6 00 12");
    CHECK_ASM_OPT("lda <$2034", &opt, "96 34");
    CHECK_ASM_OPT("lda dp:$2034", &opt, "96 34");
    CHECK_ASM_OPT("lda >$2012", &opt, "b6 20 12");
    CHECK_ASM_OPT("lda <$1234", &opt, "error: address $1234 is not in the direct page ($2000-$20FF)");
    CHECK_ASM_OPT("lda <x\nx = $1234", &opt, "error: address $1234 is not in the direct page");
    CHECK_ASM_OPT("lda <x\nx = $2077", &opt, "96 77");

    /* An assumed page other than 0, without .setdp's checking. */
    opt.setdp = false;
    CHECK_ASM_OPT("lda $2012", &opt, "96 12");
    CHECK_ASM_OPT("lda <$1234", &opt, "96 34");
}

static void test_byte_mode(void)
{
    AsmOptions opt = defaults();
    opt.lt_gt_bytes = true;
    CHECK_ASM_OPT("lda #<$1234", &opt, "86 34");
    CHECK_ASM_OPT("lda #>$1234", &opt, "86 12");
    CHECK_ASM_OPT("lda <$1234", &opt, "96 34"); /* lda $34 */
    CHECK_ASM_OPT("lda >$1234", &opt, "96 12"); /* lda $12 */
    CHECK_ASM_OPT("lda dp:$12", &opt, "96 12");
    CHECK_ASM_OPT("lda ext:$12", &opt, "b6 00 12");
}

static void test_labels_and_constants(void)
{
    AsmOptions opt = defaults();
    opt.org = 0x1000;
    CHECK_ASM_OPT("start: nop\nldx #start", &opt, "12 8e 10 00");
    CHECK_ASM_OPT("start:\nnop\nldx #start", &opt, "12 8e 10 00");
    CHECK_ASM_OPT("nop\nhere:ldx #here", &opt, "12 8e 10 01");
    CHECK_ASM_OPT("nop\nldx #*", &opt, "12 8e 10 01");
    CHECK_ASM_OPT("nop\nx = * + 2\nldx #x", &opt, "12 8e 10 03");
    CHECK_ASM("value = $12\nlda #value", "86 12");
    CHECK_ASM("value := $12\nlda value", "96 12");
    CHECK_ASM("Value = 1\nvalue = 2\nlda #Value", "86 01"); /* case-sensitive */
    CHECK_ASM("x = 1\nx = 2", "error: 'x' is already defined");
    CHECK_ASM("x: nop\nx: nop", "error: 'x' is already defined");
    CHECK_ASM("x = 1/0", "error: division by zero");
    CHECK_ASM("lda #y\nx = 1/0\ny = x", "error: division by zero");
}

static void test_forward_references(void)
{
    AsmOptions opt = defaults();
    opt.org = 0x1000;
    /* An unforced forward reference gets the smallest form that holds it. */
    CHECK_ASM("lda later\nlater = $12", "96 12");
    CHECK_ASM("lda later\nlater = $1234", "b6 12 34");
    CHECK_ASM("lda <later\nlater = $12", "96 12");
    CHECK_ASM("lda #later\nlater = $12", "86 12");
    CHECK_ASM("lda #later\nlater = $123", "error: value 291 doesn't fit in 8 bits");
    CHECK_ASM_OPT("ldx #end\nnop\nend:", &opt, "8e 10 04 12");
    CHECK_ASM_OPT("ldx #size\nsize = end - start\nstart: nop\nnop\nend:", &opt,
                  "8e 00 02 12 12");
    CHECK_ASM("lda a\na = b + 1\nb = 2", "96 03");
    CHECK_ASM("lda #undefined", "error: undefined symbol 'undefined'");
    CHECK_ASM("lda #a\na = b\nb = a", "error: circular definition");
}

static void test_statements(void)
{
    CHECK_ASM("", "");
    CHECK_ASM("\n\n; just a comment\n", "");
    CHECK_ASM("label:", "");
    CHECK_ASM("foo", "error: unknown instruction 'foo'");
    CHECK_ASM("foo 1", "error: unknown instruction 'foo'");
    CHECK_ASM(".fcb 1", "error: unknown or unsupported directive '.fcb'");
    CHECK_ASM("123", "error: expected instruction, found integer 123");
    /* Not yet supported operand kinds. */
    /* Errors are reported once per line, and assembly continues. */
    CHECK_ASM("lda #1 2 3\nfoo", "error: expected end of line");
    CHECK_INT_EQ(errors, 2);
}

static void test_indexed_forms(void)
{
    CHECK_ASM("lda ,x", "a6 84");
    CHECK_ASM("lda ,y", "a6 a4");
    CHECK_ASM("lda ,u", "a6 c4");
    CHECK_ASM("lda ,s", "a6 e4");
    CHECK_ASM("lda ,x+", "a6 80");
    CHECK_ASM("lda ,x++", "a6 81");
    CHECK_ASM("lda ,-x", "a6 82");
    CHECK_ASM("lda ,--x", "a6 83");
    CHECK_ASM("lda ,y+", "a6 a0");
    CHECK_ASM("lda ,--s", "a6 e3");
    CHECK_ASM("lda a,x", "a6 86");
    CHECK_ASM("lda b,y", "a6 a5");
    CHECK_ASM("lda d,u", "a6 cb");
    CHECK_ASM("lda [,x]", "a6 94");
    CHECK_ASM("lda [,y++]", "a6 b1");
    CHECK_ASM("lda [,--u]", "a6 d3");
    CHECK_ASM("lda [a,x]", "a6 96");
    CHECK_ASM("lda [b,s]", "a6 f5");
    CHECK_ASM("lda [d,y]", "a6 bb");
    CHECK_ASM("lda [$1234]", "a6 9f 12 34");
    CHECK_ASM("lda [>$1234]", "a6 9f 12 34");
    CHECK_ASM("lda [ext:$1234]", "a6 9f 12 34");
    CHECK_ASM("jmp [vec]\nvec = $fffe", "6e 9f ff fe");
    CHECK_ASM("leax ,x", "30 84");
    CHECK_ASM("ldy ,x", "10 ae 84");
    CHECK_ASM("cmps [,s]", "11 ac f4");
    /* Register names are case-insensitive, and spaces are allowed. */
    CHECK_ASM("lda A,X", "a6 86");
    CHECK_ASM("lda , x +", "a6 80");
    CHECK_ASM("lda [ , x ]", "a6 94");
}

static void test_indexed_offset_sizes(void)
{
    /* Unforced: the smallest form; zero uses the no-offset form. */
    CHECK_ASM("lda 0,x", "a6 84");
    CHECK_ASM("lda 1,x", "a6 01");
    CHECK_ASM("lda -1,x", "a6 1f");
    CHECK_ASM("lda 15,x", "a6 0f");
    CHECK_ASM("lda -16,s", "a6 70");
    CHECK_ASM("lda 16,x", "a6 88 10");
    CHECK_ASM("lda -17,x", "a6 88 ef");
    CHECK_ASM("lda 127,y", "a6 a8 7f");
    CHECK_ASM("lda -128,x", "a6 88 80");
    CHECK_ASM("lda 128,x", "a6 89 00 80");
    CHECK_ASM("lda -129,x", "a6 89 ff 7f");
    CHECK_ASM("lda $c000,u", "a6 c9 c0 00");
    CHECK_ASM("lda $10000,x", "error: value 65536 doesn't fit in 16 bits");
    CHECK_ASM("field = 0\nlda field,x", "a6 84");
    /* There is no 5-bit indirect offset, so small indirect offsets are 8-bit. */
    CHECK_ASM("lda [0,x]", "a6 94");
    CHECK_ASM("lda [1,x]", "a6 98 01");
    CHECK_ASM("lda [$1000,x]", "a6 99 10 00");

    /* Forced sizes are kept, including for zero. */
    CHECK_ASM("lda <<0,x", "a6 00");
    CHECK_ASM("lda <0,x", "a6 88 00");
    CHECK_ASM("lda >0,x", "a6 89 00 00");
    CHECK_ASM("lda [<0,x]", "a6 98 00");
    CHECK_ASM("lda [>1,x]", "a6 99 00 01");
    CHECK_ASM("lda b5:0,x", "a6 00");
    CHECK_ASM("lda B8:1,y", "a6 a8 01");
    CHECK_ASM("lda b16:1,u", "a6 c9 00 01");
    CHECK_ASM("lda [b8:0,x]", "a6 98 00");
    CHECK_ASM("lda <<-16,s", "a6 70");
    CHECK_ASM("lda <<16,x", "error: offset 16 doesn't fit in 5 bits");
    CHECK_ASM("lda <128,x", "error: offset 128 doesn't fit in 8 bits");
    CHECK_ASM("lda >$10000,x", "error: value 65536 doesn't fit in 16 bits");

    /* Forward references get the smallest size too. */
    CHECK_ASM("lda f,x\nf = 1", "a6 01");
    CHECK_ASM("lda f,x\nf = 0", "a6 84");
    CHECK_ASM("lda f,x\nf = -100", "a6 88 9c");
    CHECK_ASM("lda f,x\nf = $80", "a6 89 00 80");
    CHECK_ASM("lda [f,x]\nf = 5", "a6 98 05");
    CHECK_ASM("lda [f,x]\nf = 0", "a6 94");
    CHECK_ASM("lda <<f,x\nf = 3", "a6 03");
    CHECK_ASM("lda <<f,y\nf = -1", "a6 3f");
    CHECK_ASM("lda <f,x\nf = -2", "a6 88 fe");
    CHECK_ASM("lda <<f,x\nf = 16", "error: offset 16 doesn't fit in 5 bits");
    CHECK_ASM("lda <f,x\nf = 200", "error: offset 200 doesn't fit in 8 bits");

    /* In byte mode only the prefixes force sizes. */
    AsmOptions opt = defaults();
    opt.lt_gt_bytes = true;
    CHECK_ASM_OPT("lda b8:1,x", &opt, "a6 88 01");
    CHECK_ASM_OPT("lda <$1234,x", &opt, "a6 88 34"); /* .lobyte($1234),x */
}

static void test_pc_relative(void)
{
    AsmOptions opt = defaults();
    opt.org = 0x1000;
    /* n,PCR: n is the target; the offset is from the end of the instruction. */
    CHECK_ASM_OPT("lda $1010,pcr", &opt, "a6 8c 0d");
    CHECK_ASM_OPT("lda $1003,PCR", &opt, "a6 8c 00");
    CHECK_ASM_OPT("lda *,pcr", &opt, "a6 8c fd");
    CHECK_ASM_OPT("lda $1082,pcr", &opt, "a6 8c 7f");
    CHECK_ASM_OPT("lda $1083,pcr", &opt, "a6 8d 00 7f");
    CHECK_ASM_OPT("lda $f84,pcr", &opt, "a6 8c 81");
    CHECK_ASM_OPT("lda $f83,pcr", &opt, "a6 8c 80");
    CHECK_ASM_OPT("lda $f82,pcr", &opt, "a6 8d ff 7e");
    CHECK_ASM_OPT("ldy $1010,pcr", &opt, "10 ae 8c 0c");
    CHECK_ASM_OPT("lda [$1010,pcr]", &opt, "a6 9c 0d");
    CHECK_ASM_OPT("lda <$1010,pcr", &opt, "a6 8c 0d");
    CHECK_ASM_OPT("lda >$1010,pcr", &opt, "a6 8d 00 0c");
    CHECK_ASM_OPT("lda b16:$1010,pcr", &opt, "a6 8d 00 0c");
    CHECK_ASM_OPT("lda <$1100,pcr", &opt, "error: target is 253 bytes away");
    /* Offsets wrap around the address space. */
    CHECK_ASM_OPT("lda 0,pcr", &opt, "a6 8d ef fc");
    CHECK_ASM_OPT("lda $f000,pcr", &opt, "a6 8d df fc");
    AsmOptions high = opt;
    high.org = 0xFFF0;
    CHECK_ASM_OPT("lda $10,pcr", &high, "a6 8c 1d");
    /* Forward references get the smallest size too. */
    CHECK_ASM_OPT("leax t,pcr\nnop\nt:", &opt, "30 8c 01 12");
    CHECK_ASM_OPT("lda f,pc\nf = $100", &opt, "a6 8d 01 00");
    CHECK_ASM_OPT("leax <t,pcr\nnop\nt:", &opt, "30 8c 01 12");

    /* n,PC: n is the offset itself. */
    CHECK_ASM_OPT("lda 5,pc", &opt, "a6 8c 05");
    CHECK_ASM_OPT("lda 0,pc", &opt, "a6 8c 00");
    CHECK_ASM_OPT("lda -1,pc", &opt, "a6 8c ff");
    CHECK_ASM_OPT("lda $1010,pc", &opt, "a6 8d 10 10");
    CHECK_ASM_OPT("lda >5,pc", &opt, "a6 8d 00 05");
    CHECK_ASM_OPT("lda [5,pc]", &opt, "a6 9c 05");
    CHECK_ASM_OPT("lda <200,pc", &opt, "error: offset 200 doesn't fit in 8 bits");
}

static void test_indexed_errors(void)
{
    CHECK_ASM("lda ,pc", "error: PC-relative addressing needs an offset");
    CHECK_ASM("lda ,pcr", "error: PC-relative addressing needs an offset");
    CHECK_ASM("lda ,pc+", "error: PC can't be auto-incremented or auto-decremented");
    CHECK_ASM("lda ,--pcr", "error: PC can't be auto-incremented or auto-decremented");
    CHECK_ASM("lda a,pc", "error: an accumulator offset needs X, Y, U or S");
    CHECK_ASM("lda 1,x+", "error: auto-increment and auto-decrement can't have an offset");
    CHECK_ASM("lda b,-x", "error: auto-increment and auto-decrement can't have an offset");
    CHECK_ASM("lda [,x+]", "error: indirect auto-increment and auto-decrement must be by 2");
    CHECK_ASM("lda [,-y]", "error: indirect auto-increment and auto-decrement must be by 2");
    CHECK_ASM("lda ,z", "error: expected index register (X, Y, U, S, PC or PCR), found "
                        "identifier 'z'");
    CHECK_ASM("lda 1,", "error: expected index register");
    CHECK_ASM("lda ,---x", "error: expected index register (X, Y, U, S, PC or PCR), found '-'");
    CHECK_ASM("lda ,x+++", "error: expected end of line, found '+'");
    CHECK_ASM("lda [,x", "error: expected ']', found end of line");
    CHECK_ASM("lda [$1234", "error: expected ']', found end of line");
    CHECK_ASM("lda [<$12]", "error: there is no direct-page indirect mode");
    CHECK_ASM("lda [dp:$12]", "error: there is no direct-page indirect mode");
    CHECK_ASM("lda [b8:$12]", "error: 'b8:' sets the size of an indexed offset");
    CHECK_ASM("lda [<<$12]", "error: '<<' sets the size of an indexed offset");
    CHECK_ASM("lda dp:1,x", "error: 'dp:' selects direct or extended addressing; it can't be "
                            "used with an indexed operand");
    CHECK_ASM("lda ext:1,x", "error: 'ext:' selects direct or extended addressing");
    CHECK_ASM("lda <,x", "error: '<' sets the size of an offset, but there is no offset");
    CHECK_ASM("lda <a,x", "error: '<' sets the size of an offset, but there is no offset");
    CHECK_ASM("lda b8:,x+", "error: 'b8:' sets the size of an offset, but there is no offset");
    CHECK_ASM("lda <<1,pcr", "error: there is no 5-bit PC-relative offset");
    CHECK_ASM("lda b5:1,pc", "error: there is no 5-bit PC-relative offset");
    CHECK_ASM("lda [<<1,x]", "error: there is no 5-bit indirect offset");
    CHECK_ASM("lda [b5:1,x]", "error: there is no 5-bit indirect offset");
    CHECK_ASM("andcc ,x", "error: 'andcc' doesn't allow indexed addressing");
    CHECK_ASM("cwai [$1234]", "error: 'cwai' doesn't allow indexed addressing");
}

static void test_branches(void)
{
    AsmOptions opt = defaults();
    opt.org = 0x1000;
    /* The offset is from the end of the instruction. */
    CHECK_ASM_OPT("bra *", &opt, "20 fe");
    CHECK_ASM_OPT("BRA *+2", &opt, "20 00");
    CHECK_ASM_OPT("bra *+129", &opt, "20 7f");
    CHECK_ASM_OPT("bra *-126", &opt, "20 80");
    CHECK_ASM_OPT("bra *+130", &opt, "error: target is 128 bytes away");
    CHECK_ASM_OPT("bra *-127", &opt, "error: target is -129 bytes away");
    CHECK_ASM_OPT("bsr *", &opt, "8d fe");
    CHECK_ASM_OPT("lbra *", &opt, "16 ff fd");
    CHECK_ASM_OPT("lbsr *", &opt, "17 ff fd");
    CHECK_ASM_OPT("lbeq *", &opt, "10 27 ff fc");
    CHECK_ASM_OPT("lbrn *", &opt, "10 21 ff fc");
    /* Long branches reach anywhere by wrapping around 64K. */
    CHECK_ASM_OPT("lbra 0", &opt, "16 ef fd");
    CHECK_ASM_OPT("lbeq $ffff", &opt, "10 27 ef fb");
    /* Backward and forward references. */
    CHECK_ASM_OPT("loop: deca\nbne loop", &opt, "4a 26 fd");
    CHECK_ASM_OPT("bne done\nnop\ndone:", &opt, "26 01 12");
    CHECK_ASM_OPT("lbne done\nnop\ndone:", &opt, "10 26 00 01 12");
    CHECK_ASM_OPT("bra far\nfar = $1100", &opt, "error: target is 254 bytes away");
    CHECK_ASM_OPT("bra nowhere", &opt, "error: undefined symbol 'nowhere'");

    CHECK_ASM("bra", "error: 'bra' needs a target address");
    CHECK_ASM("bra <*", "error: '<' can't be used on a branch target; short and long branches "
                        "are separate instructions");
    CHECK_ASM("lbra >*", "error: '>' can't be used on a branch target");
    CHECK_ASM("bra b8:*", "error: 'b8:' can't be used on a branch target");
    CHECK_ASM("bra #1", "error: expected expression, found '#'");
    CHECK_ASM("bra 1,x", "error: expected end of line, found ','");
}

static void test_register_lists(void)
{
    CHECK_ASM("pshs a,b", "34 06");
    CHECK_ASM("pshs d", "34 06");
    CHECK_ASM("PULS A,B", "35 06");
    CHECK_ASM("pshs x,a", "34 12"); /* the order of the list doesn't matter */
    CHECK_ASM("pshs cc,a,b,dp,x,y,u,pc", "34 ff");
    CHECK_ASM("pulu cc,a,b,dp,x,y,s,pc", "37 ff");
    CHECK_ASM("pshu s", "36 40");
    CHECK_ASM("puls pc", "35 80");
    CHECK_ASM("pshs #$ff", "34 ff");
    CHECK_ASM("pshs #mask\nmask = $16", "34 16");
    CHECK_INT_EQ(warnings, 0);

    /* Duplicates are harmless but probably mistakes. */
    CHECK_ASM("pshs a,a", "34 02");
    CHECK_INT_EQ(warnings, 1);
    CHECK_STR_EQ(first_warning, "'a' is already in the register list");
    CHECK_ASM("pshs d,b", "34 06");
    CHECK_INT_EQ(warnings, 1);

    CHECK_ASM("pshs s", "error: 'pshs' can't push or pull S, its own stack pointer");
    CHECK_ASM("pulu u", "error: 'pulu' can't push or pull U, its own stack pointer");
    CHECK_ASM("pshs", "error: 'pshs' needs a register list");
    CHECK_ASM("pshs a,", "error: expected register (CC, A, B, D, DP, X, Y, U, S or PC), found "
                         "end of line");
    CHECK_ASM("pshs a b", "error: expected end of line, found identifier 'b'");
    CHECK_ASM("pshs w", "error: expected register");
    CHECK_ASM("pshs #$100", "error: value 256 doesn't fit in 8 bits");
}

static void test_register_pairs(void)
{
    CHECK_ASM("tfr a,b", "1f 89");
    CHECK_ASM("exg d,x", "1e 01");
    CHECK_ASM("tfr x,y", "1f 12");
    CHECK_ASM("tfr cc,dp", "1f ab");
    CHECK_ASM("tfr x,pc", "1f 15");
    CHECK_ASM("TFR S,U", "1f 43");
    /* Registers of different sizes are allowed (the result is documented). */
    CHECK_ASM("tfr a,x", "1f 81");
    CHECK_ASM("exg dp,d", "1e b0");

    CHECK_ASM("tfr", "error: 'tfr' needs two registers");
    CHECK_ASM("tfr a", "error: expected ',', found end of line");
    CHECK_ASM("tfr a,z", "error: expected register (A, B, D, CC, DP, X, Y, U, S or PC), found "
                         "identifier 'z'");
    CHECK_ASM("tfr w,d", "error: 'w' is a 6309 register");
    CHECK_ASM("tfr 0,a", "error: the zero register ('0') is a 6309 register");
    CHECK_ASM("tfr #1,a", "error: expected register");
    CHECK_ASM("tfr a,b,x", "error: expected end of line, found ','");
}

static AsmOptions cpu6309(void)
{
    AsmOptions opt = defaults();
    opt.cpu = CPU_6309;
    return opt;
}

static void test_6309_instructions(void)
{
    AsmOptions opt = cpu6309();
    CHECK_ASM_OPT("ldq #$12345678", &opt, "cd 12 34 56 78");
    CHECK_ASM_OPT("ldq #-1", &opt, "cd ff ff ff ff");
    CHECK_ASM_OPT("ldq #big\nbig = $01020304", &opt, "cd 01 02 03 04");
    CHECK_ASM_OPT("ldq >$1234", &opt, "10 fc 12 34");
    CHECK_ASM_OPT("stq <$40", &opt, "10 dd 40");
    CHECK_ASM_OPT("lde #1", &opt, "11 86 01");
    CHECK_ASM_OPT("ldf $40", &opt, "11 d6 40");
    CHECK_ASM_OPT("ldw #$1234", &opt, "10 86 12 34");
    CHECK_ASM_OPT("divd #3", &opt, "11 8d 03");
    CHECK_ASM_OPT("divd #$100", &opt, "error: value 256 doesn't fit in 8 bits");
    CHECK_ASM_OPT("muld #$1234", &opt, "11 8f 12 34");
    CHECK_ASM_OPT("SEXW", &opt, "14");
    CHECK_ASM_OPT("pshsw", &opt, "10 38");
    CHECK_ASM_OPT("clrf", &opt, "11 5f");
    CHECK_ASM_OPT("bitmd #$80", &opt, "11 3c 80");
    CHECK_ASM_OPT("ste #1", &opt, "error: 'ste' doesn't allow immediate addressing");
    /* On a 6309, its mnemonics are instructions, not symbol names. */
    CHECK_ASM_OPT("addr = 5", &opt, "error: expected register");

    /* On a 6809, 6309 instructions are errors, but their names can be symbols. */
    CHECK_ASM("ldq #1", "error: 'ldq' is a 6309 instruction");
    CHECK_ASM("sexw", "error: 'sexw' is a 6309 instruction");
    CHECK_ASM("addr = 5\nlda #addr", "86 05");
    CHECK_ASM("ldq: nop\nldx #ldq", "12 8e 00 00");
}

static void test_6309_registers(void)
{
    AsmOptions opt = cpu6309();
    /* Inter-register postbytes with the 6309's codes. */
    CHECK_ASM_OPT("tfr w,d", &opt, "1f 60");
    CHECK_ASM_OPT("tfr v,x", &opt, "1f 71");
    CHECK_ASM_OPT("tfr e,f", &opt, "1f ef");
    CHECK_ASM_OPT("tfr 0,a", &opt, "1f c8");
    CHECK_ASM_OPT("exg W,V", &opt, "1e 67");
    CHECK_ASM_OPT("addr a,b", &opt, "10 30 89");
    CHECK_ASM_OPT("cmpr x,y", &opt, "10 37 12");
    CHECK_ASM_OPT("subr 0,w", &opt, "10 32 c6");
    CHECK_ASM_OPT("tfr q,d", &opt, "error: expected register (A, B, D, E, F, W, CC, DP, X, Y, U, "
                                   "S, V, PC or 0)");
    CHECK_ASM_OPT("pshs w", &opt, "error: expected register");

    /* Indexed from W: no offset or 16 bits, and auto-increment/decrement by 2. */
    CHECK_ASM_OPT("lda ,w", &opt, "a6 8f");
    CHECK_ASM_OPT("lda 0,w", &opt, "a6 8f");
    CHECK_ASM_OPT("lda 5,W", &opt, "a6 af 00 05");
    CHECK_ASM_OPT("lda >0,w", &opt, "a6 af 00 00");
    CHECK_ASM_OPT("lda b16:5,w", &opt, "a6 af 00 05");
    CHECK_ASM_OPT("lda off,w\noff = 1", &opt, "a6 af 00 01");
    CHECK_ASM_OPT("lda ,w++", &opt, "a6 cf");
    CHECK_ASM_OPT("lda ,--w", &opt, "a6 ef");
    CHECK_ASM_OPT("lda [,w]", &opt, "a6 90");
    CHECK_ASM_OPT("lda [0,w]", &opt, "a6 90");
    CHECK_ASM_OPT("lda [5,w]", &opt, "a6 b0 00 05");
    CHECK_ASM_OPT("lda [,w++]", &opt, "a6 d0");
    CHECK_ASM_OPT("lda [,--w]", &opt, "a6 f0");
    CHECK_ASM_OPT("lda <5,w", &opt, "error: an offset from W is always 16 bits");
    CHECK_ASM_OPT("lda <<5,w", &opt, "error: an offset from W is always 16 bits");
    CHECK_ASM_OPT("lda ,w+", &opt, "error: W can only be auto-incremented or auto-decremented "
                                   "by 2");
    CHECK_ASM_OPT("lda ,-w", &opt, "error: W can only be auto-incremented");
    CHECK_ASM_OPT("lda a,w", &opt, "error: an accumulator offset needs X, Y, U or S");
    CHECK_ASM_OPT("lda ,z", &opt, "error: expected index register (X, Y, U, S, W, PC or PCR)");

    /* E, F and W accumulator offsets. */
    CHECK_ASM_OPT("lda e,x", &opt, "a6 87");
    CHECK_ASM_OPT("lda f,y", &opt, "a6 aa");
    CHECK_ASM_OPT("lda w,u", &opt, "a6 ce");
    CHECK_ASM_OPT("lda [e,s]", &opt, "a6 f7");
    CHECK_ASM_OPT("lda [f,x]", &opt, "a6 9a");
    CHECK_ASM_OPT("lda [w,x]", &opt, "a6 9e");

    /* On a 6809, W is reported as a 6309 register, and E, F and W before a
       comma are symbols. */
    CHECK_ASM("lda ,w", "error: 'w' is a 6309 register");
    CHECK_ASM("e = 3\nlda e,x", "a6 03");
}

static void test_6309_memory_and_bits(void)
{
    AsmOptions opt = cpu6309();
    opt.org = 0x1000;
    /* aim/oim/eim/tim: opcode, immediate byte, then the address. */
    CHECK_ASM_OPT("aim #$3f,4,u", &opt, "62 3f 44");
    CHECK_ASM_OPT("oim #$12,$40", &opt, "01 12 40");
    CHECK_ASM_OPT("oim #$12,<$1240", &opt, "01 12 40");
    CHECK_ASM_OPT("oim #$12,>$40", &opt, "71 12 00 40");
    CHECK_ASM_OPT("eim #1,$1234", &opt, "75 01 12 34");
    CHECK_ASM_OPT("tim #1,[,x]", &opt, "6b 01 94");
    CHECK_ASM_OPT("tim #1,[$1234]", &opt, "6b 01 9f 12 34");
    CHECK_ASM_OPT("aim #mask,$40\nmask = 3", &opt, "02 03 40");
    /* The PC-relative offset is still from the end of the instruction. */
    CHECK_ASM_OPT("oim #1,$1010,pcr", &opt, "61 01 8c 0c");
    CHECK_ASM_OPT("oim #1,>$1010,pcr", &opt, "61 01 8d 00 0b");
    CHECK_ASM_OPT("oim #$100,$40", &opt, "error: value 256 doesn't fit in 8 bits");
    CHECK_ASM_OPT("aim", &opt, "error: 'aim' needs an operand");
    CHECK_ASM_OPT("aim $40", &opt, "error: 'aim' needs an immediate value and an address");
    CHECK_ASM_OPT("aim #1", &opt, "error: expected ',', found end of line");
    CHECK_ASM_OPT("aim #1,#2", &opt, "error: expected expression, found '#'");

    /* Bit operations: register, source bit, destination bit, direct address. */
    CHECK_ASM_OPT("band a,5,1,$40", &opt, "11 30 69 40");
    CHECK_ASM_OPT("ldbt cc,7,0,$40", &opt, "11 36 38 40");
    CHECK_ASM_OPT("stbt B,0,7,<$1234", &opt, "11 37 87 34");
    CHECK_ASM_OPT("bor a,1,2,dp:$40", &opt, "11 32 4a 40");
    CHECK_ASM_OPT("band a,1,1,fwd\nfwd = $40", &opt, "11 30 49 40");
    CHECK_ASM_OPT("band a,5,1,$1240", &opt,
                  "error: address $1240 is not in the direct page ($0000-$00FF)");
    CHECK_ASM_OPT("band a,1,1,fwd\nfwd = $1240", &opt, "error: address $1240 is not in the direct page");
    CHECK_ASM_OPT("band a,5,1,>$40", &opt, "error: 'band' only has direct addressing");
    CHECK_ASM_OPT("band a,5,1,b8:$40", &opt, "error: 'band' only has direct addressing");
    CHECK_ASM_OPT("band a,8,1,$40", &opt, "error: a bit number must be a constant from 0 to 7");
    CHECK_ASM_OPT("band a,n,1,$40\nn = 1", &opt, "error: a bit number must be a constant");
    CHECK_ASM_OPT("band x,1,1,$40", &opt, "error: expected register (CC, A or B), found "
                                          "identifier 'x'");
    CHECK_ASM_OPT("band a,1,1", &opt, "error: expected ',', found end of line");
    CHECK_ASM_OPT("band", &opt, "error: 'band' needs a register, two bit numbers and an address");
    AsmOptions page = opt;
    page.setdp = true;
    page.dp_page = 0x12;
    CHECK_ASM_OPT("band a,5,1,$1240", &page, "11 30 69 40");

    /* tfm: four forms, and only D, X, Y, U and S. */
    CHECK_ASM_OPT("tfm x+,y+", &opt, "11 38 12");
    CHECK_ASM_OPT("tfm x-,y-", &opt, "11 39 12");
    CHECK_ASM_OPT("tfm x+,y", &opt, "11 3a 12");
    CHECK_ASM_OPT("tfm x,y+", &opt, "11 3b 12");
    CHECK_ASM_OPT("TFM D+,S+", &opt, "11 38 04");
    CHECK_ASM_OPT("tfm x,y", &opt, "error: tfm's forms are r0+,r1+  r0-,r1-  r0+,r1  and r0,r1+");
    CHECK_ASM_OPT("tfm x+,y-", &opt, "error: tfm's forms are");
    CHECK_ASM_OPT("tfm pc+,x+", &opt, "error: expected register (D, X, Y, U or S), found "
                                      "identifier 'pc'");
    CHECK_ASM_OPT("tfm x+", &opt, "error: expected ',', found end of line");
    CHECK_ASM_OPT("tfm", &opt, "error: 'tfm' needs two registers");

    CHECK_ASM("aim #1,$40", "error: 'aim' is a 6309 instruction");
    CHECK_ASM("tfm x+,y+", "error: 'tfm' is a 6309 instruction");
}

static void test_positions(void)
{
    AsmOptions opt = defaults();
    char *got = assemble_opt("nop\n  lda #$100\n", &opt);
    free(got);
    CHECK_INT_EQ(first_error_pos.line, 2);
    CHECK_INT_EQ(first_error_pos.col, 8);
}

static void test_statement_records(void)
{
    AsmOptions opt = defaults();
    opt.org = 0x2000;
    Asm a;
    asm_init(&a, &opt);
    const char *text = "x = 1\nstart: lda #x\n\nldd $1234\n";
    CHECK(asm_assemble(&a, "<test>", text, strlen(text)));
    CHECK_INT_EQ(a.nstmts, 2);
    CHECK_INT_EQ(a.stmts[0].pos.line, 2);
    CHECK_INT_EQ(a.stmts[0].addr, 0x2000);
    CHECK_INT_EQ(a.stmts[0].offset, 0);
    CHECK_INT_EQ(a.stmts[0].len, 2);
    CHECK_INT_EQ(a.stmts[1].pos.line, 4);
    CHECK_INT_EQ(a.stmts[1].addr, 0x2002);
    CHECK_INT_EQ(a.stmts[1].offset, 2);
    CHECK_INT_EQ(a.stmts[1].len, 3);
    asm_free(&a);
}

/* Emit one operand with a known value at `pc`; returns the code or "error: ...". */
static char *emit_known(OperandSize size, int32_t value, uint32_t pc, uint8_t first)
{
    errors = 0;
    free(first_error);
    first_error = NULL;
    AsmOptions opt = defaults();
    Asm a;
    asm_init(&a, &opt);
    a.segs[0].pc = pc;
    asm_emit_opcode(&a, first);
    SrcPos pos = { 1, 1, 1 };
    diag_set_sink(capture_sink, NULL);
    asm_emit_operand(&a, size, expr_const(pos, value), &pos);
    diag_set_sink(NULL, NULL);
    StrBuf sb = STRBUF_INIT;
    if (errors) {
        sb_printf(&sb, "error: %s", first_error);
    } else {
        append_code(&sb, &a, 0);
    }
    asm_free(&a);
    return sb_detach(&sb);
}

static void check_emit_(OperandSize size, int32_t value, uint32_t pc, uint8_t first,
                        const char *expect, int line)
{
    char *got = emit_known(size, value, pc, first);
    bool match = strncmp(expect, "error: ", 7) == 0
                     ? strncmp(got, "error: ", 7) == 0 && strstr(got, expect + 7) != NULL
                     : strcmp(got, expect) == 0;
    if (!match)
        test_fail_(__FILE__, line, "size %d, value %ld: got \"%s\", expected \"%s\"", (int)size,
                   (long)value, got, expect);
    free(got);
}

#define CHECK_EMIT(size, value, pc, first, expect) \
    check_emit_((size), (value), (pc), (first), (expect), __LINE__)

static void test_operand_sizes(void)
{
    CHECK_EMIT(OSIZE_SBYTE, 127, 0, 0x88, "88 7f");
    CHECK_EMIT(OSIZE_SBYTE, -128, 0, 0x88, "88 80");
    CHECK_EMIT(OSIZE_SBYTE, 128, 0, 0x88, "error: offset 128 doesn't fit in 8 bits (-128 to 127)");
    CHECK_EMIT(OSIZE_SBYTE, -129, 0, 0x88, "error: offset -129 doesn't fit in 8 bits");

    /* A 5-bit offset goes into the low bits of the postbyte just emitted. */
    CHECK_EMIT(OSIZE_OFFSET5, 15, 0, 0x20, "2f");
    CHECK_EMIT(OSIZE_OFFSET5, -16, 0, 0x20, "30");
    CHECK_EMIT(OSIZE_OFFSET5, -1, 0, 0x60, "7f");
    CHECK_EMIT(OSIZE_OFFSET5, 16, 0, 0x20, "error: offset 16 doesn't fit in 5 bits (-16 to 15)");
    CHECK_EMIT(OSIZE_OFFSET5, -17, 0, 0x20, "error: offset -17 doesn't fit in 5 bits");

    /* Relative offsets are from the end of the operand: pc + 1 + size. */
    CHECK_EMIT(OSIZE_REL8, 0x1002, 0x1000, 0x8c, "8c 00");
    CHECK_EMIT(OSIZE_REL8, 0x1002 + 127, 0x1000, 0x8c, "8c 7f");
    CHECK_EMIT(OSIZE_REL8, 0x1002 - 128, 0x1000, 0x8c, "8c 80");
    CHECK_EMIT(OSIZE_REL8, 0x1002 + 128, 0x1000, 0x8c,
               "error: target is 128 bytes away, which doesn't fit in an 8-bit offset");
    CHECK_EMIT(OSIZE_REL8, 0x1002 - 129, 0x1000, 0x8c, "error: target is -129 bytes away");
    CHECK_EMIT(OSIZE_REL16, 0x1003, 0x1000, 0x8d, "8d 00 00");
    CHECK_EMIT(OSIZE_REL16, 0x2000, 0x1000, 0x8d, "8d 0f fd");
    CHECK_EMIT(OSIZE_REL16, 0x0000, 0x1000, 0x8d, "8d ef fd");
    /* Offsets wrap around the 64K address space. */
    CHECK_EMIT(OSIZE_REL16, 0xF000, 0x1000, 0x8d, "8d df fd");
    CHECK_EMIT(OSIZE_REL8, 0x0010, 0xFFF0, 0x8c, "8c 1e");
    CHECK_EMIT(OSIZE_REL8, 0xFFF0, 0x0010, 0x8c, "8c de");
    CHECK_EMIT(OSIZE_REL16, -1, 0x1000, 0x8d, "8d ef fc");
    CHECK_EMIT(OSIZE_REL16, 0x10000, 0x1000, 0x8d, "error: value 65536 doesn't fit in 16 bits");
}

/* `before`, then `n` nops on lines of their own, then `after`. */
static char *with_nops(const char *before, int n, const char *after)
{
    StrBuf sb = STRBUF_INIT;
    sb_append(&sb, before);
    for (int i = 0; i < n; i++)
        sb_append(&sb, "nop\n");
    sb_append(&sb, after);
    return sb_detach(&sb);
}

/* Check the first bytes of the code (or an error, as CHECK_ASM does). */
static void check_prefix_(char *text, const AsmOptions *opt, const char *expect, int line)
{
    char *got = assemble_opt(text, opt);
    if (strncmp(got, expect, strlen(expect)) != 0)
        test_fail_(__FILE__, line, "got \"%.60s...\", expected \"%s...\"", got, expect);
    free(got);
    free(text);
}

#define CHECK_PREFIX(text, opt, expect) check_prefix_((text), (opt), (expect), __LINE__)

static void test_relaxation(void)
{
    AsmOptions opt = defaults();
    opt.org = 0x1000;

    /* A PC-relative forward reference grows when its target is too far. */
    CHECK_PREFIX(with_nops("leax t,pcr\n", 127, "t:"), &opt, "30 8c 7f 12");
    CHECK_PREFIX(with_nops("leax t,pcr\n", 128, "t:"), &opt, "30 8d 00 80 12");
    CHECK_PREFIX(with_nops("lda t,x\n", 0, "t = $10"), &opt, "a6 88 10");

    /*
     * One instruction growing can push another's target out of reach:
     * leay grows first, which moves t 128 bytes past the end of leax.
     */
    CHECK_PREFIX(with_nops("leax t,pcr\nleay u,pcr\n", 124, "t: nop\nnop\nnop\nnop\nu:"), &opt,
                 "30 8d 00 80 31 8d 00 80 12");

    /* Addresses after a sizable instruction. */
    CHECK_ASM_OPT("lda fwd\nback: nop\nbra back\nfwd = $1234", &opt, "b6 12 34 12 20 fd");
    CHECK_ASM_OPT("bra done\nlda fwd\ndone: nop\nfwd = $1234", &opt, "20 03 b6 12 34 12");
    CHECK_ASM_OPT("lda fwd\nldx #*\nfwd = $1234", &opt, "b6 12 34 8e 10 03");
    CHECK_ASM_OPT("lda fwd\nldx #*\nfwd = $12", &opt, "96 12 8e 10 02");
    CHECK_ASM_OPT("lda fwd\nhere = *\nldx #here\nfwd = $1234", &opt, "b6 12 34 8e 10 03");

    /* A forward label in the direct page gets direct addressing. */
    CHECK_ASM("lda var\nvar: nop", "96 02 12");
    CHECK_ASM("jmp start\nstart: nop", "0e 02 12");
    AsmOptions dp = defaults();
    dp.setdp = true;
    dp.dp_page = 0x10;
    CHECK_ASM_OPT("lda var\nvar = $1020", &dp, "96 20");
    CHECK_ASM_OPT("lda var\nvar = $20", &dp, "b6 00 20");

    /*
     * Values that depend on code size are worked out again in each layout
     * pass: the first pass gives size = 2 (lda direct) and q a division by
     * zero, neither of which is kept or reported.
     */
    CHECK_ASM_OPT("start: lda fwd\nend:\nldb #size\nsize = end - start\nfwd = $1234", &opt,
                  "b6 12 34 c6 03");
    CHECK_ASM_OPT("start: lda fwd\nend:\nldb size,x\nsize = end - start\nfwd = $1234", &opt,
                  "b6 12 34 e6 03");
    CHECK_ASM_OPT("lda q,x\nq = 6 / (end - start - 2)\nstart: lda fwd\nend:\nfwd = $1234", &opt,
                  "a6 06 b6 12 34");
    CHECK_ASM_OPT("lda q,x\nq = 6 / (end - start - 3)\nstart: lda fwd\nend:\nfwd = $1234", &opt,
                  "error: division by zero");

    /* 6309 forms. */
    AsmOptions h = cpu6309();
    CHECK_ASM_OPT("lda off,w\noff = 0", &h, "a6 8f");
    CHECK_ASM_OPT("lda off,w\noff = 1", &h, "a6 af 00 01");
    CHECK_ASM_OPT("lda [off,w]\noff = 0", &h, "a6 90");
    CHECK_ASM_OPT("aim #m,v\nv = $40\nm = $3f", &h, "02 3f 40");
    CHECK_ASM_OPT("aim #m,v\nv = $1240\nm = $3f", &h, "72 3f 12 40");
    CHECK_ASM_OPT("aim #m,v,pcr\nv: nop\nm = $3f", &h, "62 3f 8c 00 12");

    /* Errors in sizable operands are reported once, after layout. */
    CHECK_ASM("lda nowhere,x", "error: undefined symbol 'nowhere'");
    CHECK_INT_EQ(errors, 1);
    CHECK_ASM("leax nowhere,pcr", "error: undefined symbol 'nowhere'");
    CHECK_INT_EQ(errors, 1);
    CHECK_ASM("lda big\nbig = $10000", "error: value 65536 doesn't fit in 16 bits");
    CHECK_INT_EQ(errors, 1);
}

static void test_address_overflow(void)
{
    AsmOptions opt = defaults();
    opt.org = 0xFFFE;
    CHECK_ASM_OPT("nop\nnop", &opt, "12 12");
    CHECK_ASM_OPT("nop\nnop\nnop", &opt, "error: code extends past address $FFFF");
    /* Found after layout, when forward references have grown. */
    opt.org = 0xFFFC;
    CHECK_ASM_OPT("lda fwd\nnop\nfwd = $1234", &opt, "b6 12 34 12");
    CHECK_ASM_OPT("lda fwd\nnop\nnop\nfwd = $1234", &opt,
                  "error: code extends past address $FFFF");
    CHECK_INT_EQ(first_error_pos.line, 3);
    CHECK_INT_EQ(errors, 1);
}

static void test_relocatable(void)
{
    AsmOptions r;
    asm_default_options(&r); /* relocatable */

    /* Branches within the segment are known when assembling. */
    CHECK_ASM_OPT("l: bra l", &r, "20 fe");
    CHECK_ASM_OPT("bra l\nnop\nl: nop", &r, "20 01 12 12");
    CHECK_ASM_OPT("lbra l\nl: nop", &r, "16 00 00 12");
    /* To an absolute address, the offset depends on where the code goes. */
    CHECK_ASM_OPT("bra $10", &r, "20 ..");
    CHECK_ASM_OPT("lbra $1000", &r, "16 .. ..");

    /* Addresses in the segment are known only at link time: extended. */
    CHECK_ASM_OPT("jsr l\nl: rts", &r, "bd .. .. 39");
    CHECK_ASM_OPT("l: jsr l", &r, "bd .. ..");
    CHECK_ASM_OPT("lda <l\nl: nop", &r, "96 .. 12");
    CHECK_ASM_OPT("lda l,x\nl: nop", &r, "a6 89 .. .. 12");
    CHECK_ASM_OPT("lda <<l,x\nl: nop", &r, "a6 .. 12");
    /* Constants are as in absolute code. */
    CHECK_ASM_OPT("lda $10", &r, "96 10");
    CHECK_ASM_OPT("lda >$10", &r, "b6 00 10");

    /* PC-relative operands within the segment are known, and relaxed. */
    CHECK_ASM_OPT("leax l,pcr\nl: nop", &r, "30 8c 00 12");
    CHECK_ASM_OPT("l: leax l,pcr", &r, "30 8c fd");
    CHECK_PREFIX(with_nops("leax t,pcr\n", 128, "t:"), &r, "30 8d 00 80 12");
    CHECK_ASM_OPT("leax $1234,pcr", &r, "30 8d .. ..");
    CHECK_ASM_OPT("leax <$1234,pcr", &r, "30 8c ..");
    CHECK_ASM_OPT("leax t,pcr\nlda u\nt: nop\nu: nop", &r, "30 8c 03 b6 .. .. 12 12");

    /* Differences within the segment are constants. */
    CHECK_ASM_OPT("s: nop\ne: ldb #e-s", &r, "12 c6 01");
    CHECK_ASM_OPT("ldb #e-s\ns: lda fwd\ne:\nfwd = $1234", &r, "c6 03 b6 12 34");
    CHECK_ASM_OPT("size = e - s\ns: nop\ne: lda #size", &r, "12 86 01");
    CHECK_ASM_OPT("lda l-*,x\nl: nop", &r, "a6 02 12");
    CHECK_ASM_OPT("lda #l-l\nl:", &r, "86 00");

    /* '*' and other relocatable values are left for the linker. */
    CHECK_ASM_OPT("ldd #*", &r, "cc .. ..");
    CHECK_ASM_OPT("here = *\nldd #here+1", &r, "cc .. ..");
    CHECK_ASM_OPT("ldd #l*2\nl:", &r, "cc .. ..");
    CHECK_ASM_OPT("lda #.hibyte(l)\nl:", &r, "86 ..");
    CHECK_ASM_OPT("lda #l\nl:", &r, "86 .."); /* range checked by the linker */
    CHECK_ASM_OPT("lda #l/0\nl:", &r, "error: division by zero");

    AsmOptions h = r;
    h.cpu = CPU_6309;
    CHECK_ASM_OPT("aim #l,$10\nl:", &h, "02 .. 10");
    CHECK_ASM_OPT("band a,l,1,$10\nl:", &h, "error: a bit number must be a constant");

    /* Statement addresses are offsets in the segment. */
    Asm a;
    asm_init(&a, &r);
    const char *text = "nop\njsr l\nl: nop\n";
    CHECK(asm_assemble(&a, "<test>", text, strlen(text)));
    CHECK_INT_EQ(a.nstmts, 3);
    CHECK_INT_EQ(a.stmts[1].addr, 1);
    CHECK_INT_EQ(a.stmts[2].addr, 4);
    CHECK_INT_EQ(a.segs[0].nfixups, 1);
    CHECK(a.segs[0].fixups[0].link);
    CHECK_INT_EQ(a.segs[0].fixups[0].size, OSIZE_WORD);
    CHECK_INT_EQ(a.segs[0].fixups[0].offset, 2);
    asm_free(&a);

    /* A segment can't be larger than the address space. */
    CHECK_PREFIX(with_nops("", 65536, ""), &r, "12 12");
    CHECK_PREFIX(with_nops("", 65537, ""), &r, "error: segment 'CODE' is larger than 64K");
}

static void test_segments(void)
{
    AsmOptions r;
    asm_default_options(&r);

    /* Each segment has its own code; switching back continues it. */
    CHECK_ASM_OPT("nop\n.segment \"DATA\"\nlda #1\n.segment \"CODE\"\nswi", &r,
                  "12 3f | DATA: 86 01");
    CHECK_ASM_OPT(".SEGMENT \"DATA\"\nnop\n.Segment \"BSS\"", &r, " | DATA: 12 | BSS:");
    CHECK_ASM_OPT("l: nop\n.segment \"DATA\"\nnop\n.segment \"CODE\"\nbra l", &r,
                  "12 20 fd | DATA: 12");
    /* A label before .segment is in the segment it was in. */
    CHECK_ASM_OPT("nop\nl: .segment \"DATA\"\nnop\n.segment \"CODE\"\nbra l", &r,
                  "12 20 fe | DATA: 12");

    /* Addresses in another segment are known only at link time. */
    CHECK_ASM_OPT("jsr d\n.segment \"DATA\"\nd: rts", &r, "bd .. .. | DATA: 39");
    CHECK_ASM_OPT("bra d\n.segment \"DATA\"\nd: rts", &r, "20 .. | DATA: 39");
    CHECK_ASM_OPT("leax t,pcr\n.segment \"DATA\"\nt: rts", &r, "30 8d .. .. | DATA: 39");
    CHECK_ASM_OPT("ldb #d-c\nc: nop\n.segment \"DATA\"\nd:", &r, "c6 .. 12 | DATA:");

    /* Segments are laid out separately, but together. */
    char *text = with_nops("leax t,pcr\n.segment \"DATA\"\n", 200, ".segment \"CODE\"\nt: nop");
    CHECK_PREFIX(text, &r, "30 8c 00 12 | DATA: 12");
    CHECK_ASM_OPT("lda #size\n.segment \"DATA\"\ns: lda fwd\ne:\n.segment \"CODE\"\n"
                  "size = e - s\nfwd = $1234",
                  &r, "86 03 | DATA: b6 12 34");

    /* With absolute CODE, other segments are relocatable. */
    AsmOptions abs = defaults();
    abs.org = 0x1000;
    CHECK_ASM_OPT("jsr d\n.segment \"DATA\"\nd: rts", &abs, "bd .. .. | DATA: 39");
    CHECK_ASM_OPT("jsr c\n.segment \"DATA\"\nrts\n.segment \"CODE\"\nc: rts", &abs,
                  "bd 10 03 39 | DATA: 39");

    /* Statements record their segment. */
    Asm a;
    asm_init(&a, &r);
    const char *src = "nop\n.segment \"DATA\"\nswi\nswi2\n";
    CHECK(asm_assemble(&a, "<test>", src, strlen(src)));
    CHECK_INT_EQ(a.nstmts, 3);
    CHECK_INT_EQ(a.stmts[0].seg, 0);
    CHECK_INT_EQ(a.stmts[1].seg, 1);
    CHECK_INT_EQ(a.stmts[2].seg, 1);
    CHECK_INT_EQ(a.stmts[2].addr, 1);
    asm_free(&a);

    CHECK_ASM_OPT(".segment DATA", &r,
                  "error: expected segment name (a string), found identifier 'DATA'");
    CHECK_ASM_OPT(".segment", &r, "error: expected segment name (a string), found end of line");
    CHECK_ASM_OPT(".segment \"1X\"", &r, "error: '1X' is not a valid segment name");
    CHECK_ASM_OPT(".segment \"\"", &r, "error: '' is not a valid segment name");
    CHECK_ASM_OPT(".segment \"D-1\"", &r, "error: 'D-1' is not a valid segment name");
    CHECK_ASM_OPT(".segment \"A\" \"B\"", &r, "error: expected end of line, found string");
    CHECK_PREFIX(with_nops(".segment \"DATA\"\n", 65537, ""), &r,
                 "error: segment 'DATA' is larger than 64K");
}

static void test_imports_and_exports(void)
{
    AsmOptions r;
    asm_default_options(&r);

    /* Imported symbols are known only at link time. */
    CHECK_ASM_OPT(".import f\njsr f", &r, "bd .. ..");
    CHECK_ASM_OPT(".import f\nlda f,x", &r, "a6 89 .. ..");
    CHECK_ASM_OPT(".import f\nbra f", &r, "20 ..");
    CHECK_ASM_OPT(".import f\nleax f,pcr", &r, "30 8d .. ..");
    CHECK_ASM_OPT(".import f, g\nldd #g-f", &r, "cc .. ..");
    CHECK_ASM_OPT(".import f\nldd #f-f", &r, "cc 00 00");
    CHECK_ASM_OPT(".import f\nx = f + 1\nlda x,x", &r, "a6 89 .. ..");
    CHECK_ASM_OPT("jsr f\n.import f", &r, "bd .. ..");
    CHECK_ASM_OPT(".IMPORT f\n.Import f\njsr f", &r, "bd .. ..");
    AsmOptions abs = defaults();
    CHECK_ASM_OPT(".import f\njsr f", &abs, "bd .. ..");

    CHECK_ASM_OPT(".import f\nf: nop", &r, "error: 'f' is imported, so it can't be defined here");
    CHECK_ASM_OPT("f = 1\n.import f", &r,
                  "error: 'f' is defined in this file, so it can't be imported");
    CHECK_ASM_OPT(".import", &r, "error: expected symbol name, found end of line");
    CHECK_ASM_OPT(".import f,", &r, "error: expected symbol name, found end of line");
    CHECK_ASM_OPT(".import 1", &r, "error: expected symbol name, found integer 1");
    CHECK_ASM_OPT(".import f g", &r, "error: expected end of line, found identifier 'g'");

    /* Exported symbols must be defined in the file. */
    CHECK_ASM_OPT(".export l\nl: nop", &r, "12");
    CHECK_ASM_OPT(".export l, m\nl: nop\nm = 5", &r, "12");
    CHECK_ASM_OPT("l: .export l", &r, "");
    CHECK_ASM_OPT(".export nowhere", &r, "error: exported symbol 'nowhere' is never defined");
    CHECK_ASM_OPT(".import f\n.export f", &r, "error: 'f' is imported, so it can't be exported");
    CHECK_ASM_OPT(".export f\n.import f", &r, "error: 'f' is exported, so it can't be imported");

    CHECK_ASM_OPT(".foo", &r, "error: unknown or unsupported directive '.foo'");
}

static void test_direct_symbols(void)
{
    AsmOptions r;
    asm_default_options(&r);

    /* Direct imports and labels in direct segments get direct addressing. */
    CHECK_ASM_OPT(".importdp v\nlda v", &r, "96 ..");
    CHECK_ASM_OPT(".import v: direct\nlda v", &r, "96 ..");
    CHECK_ASM_OPT(".import v: DIRECT, w\nlda v\nlda w", &r, "96 .. b6 .. ..");
    CHECK_ASM_OPT(".import v: absolute\nlda v", &r, "b6 .. ..");
    CHECK_ASM_OPT(".import v: dp, w: DP, x: abs, y: ABS\nlda v\nlda w\nlda x\nlda y", &r,
                  "96 .. 96 .. b6 .. .. b6 .. ..");
    CHECK_ASM_OPT(".segment \"DP\": dp\nv: .res 1\n.segment \"CODE\"\nlda v", &r,
                  "96 .. | DP: --");
    CHECK_ASM_OPT(".segment \"DATA\": abs\n.segment \"DATA\": absolute", &r, " | DATA:");
    CHECK_ASM_OPT(".segment \"DP\": direct\nv: .res 1\n.segment \"CODE\"\nlda v", &r,
                  "96 .. | DP: --");
    CHECK_ASM_OPT("lda v\n.segment \"DP\": direct\nv: .res 1", &r, "96 .. | DP: --");
    CHECK_ASM_OPT(".segment \"DP\": direct\nl: lda l", &r, " | DP: 96 ..");
    CHECK_ASM_OPT(".segment \"DP\": direct\n.segment \"CODE\"\n.segment \"DP\"\nv: .res 1\n"
                  ".segment \"CODE\"\nlda v", &r, "96 .. | DP: --");
    /* ... plus or minus a constant, directly or through a constant. */
    CHECK_ASM_OPT(".importdp v\nlda v+1\nlda v-1", &r, "96 .. 96 ..");
    CHECK_ASM_OPT(".importdp v\nk = v + 2\nlda k", &r, "96 ..");
    CHECK_ASM_OPT(".importdp v\nlda v*2\nlda 1-v", &r, "b6 .. .. b6 .. ..");
    /* Forcing, indexing and immediates are as before. */
    CHECK_ASM_OPT(".importdp v\nlda >v\nlda <v", &r, "b6 .. .. 96 ..");
    CHECK_ASM_OPT(".importdp v\nlda v,x\nldd #v", &r, "a6 89 .. .. cc .. ..");
    /* In an .org region, labels are constants whatever the segment. */
    CHECK_ASM_OPT(".segment \"DP\": direct\n.org $1000\nv: .res 1\n.segment \"CODE\"\nlda v", &r,
                  "b6 10 00 | DP: --");
    /* A .global symbol that isn't defined is an import, with its address size. */
    CHECK_ASM_OPT("lda g\n.globaldp g", &r, "96 ..");
    CHECK_ASM_OPT(".global g\nlda g", &r, "b6 .. ..");
    CHECK_ASM_OPT(".global g: direct\nlda g", &r, "96 ..");
    CHECK_ASM_OPT(".global g\ng: lda g", &r, "b6 .. ..");
    CHECK_ASM_OPT(".global g = 1\nlda g", &r, "96 01");

    CHECK_ASM_OPT(".segment \"DP\": direct\n.segment \"DP\": absolute", &r,
                  "error: segment 'DP' is direct, so it can't be absolute");
    CHECK_ASM_OPT(".segment \"DP\"\n.segment \"DP\": direct", &r,
                  "error: segment 'DP' is absolute, so it can't be direct");
    CHECK_ASM_OPT(".segment \"CODE\": direct", &r,
                  "error: segment 'CODE' is absolute, so it can't be direct");
    CHECK_ASM_OPT(".segment \"CODE\": absolute", &r, "");
    CHECK_ASM_OPT(".segment \"DP\": zp", &r,
                  "error: expected address size (direct or absolute), found identifier 'zp'");
    CHECK_ASM_OPT(".segment \"DP\":", &r, "error: expected address size (direct or absolute)");
    CHECK_ASM_OPT(".import m: far", &r, "error: expected address size (direct or absolute)");

    CHECK_ASM_OPT(".import m\n.importdp m", &r,
                  "error: 'm' was declared absolute, so it can't be declared direct");
    CHECK_ASM_OPT(".importdp m\n.import m", &r,
                  "error: 'm' was declared direct, so it can't be declared absolute");
    CHECK_ASM_OPT(".importdp m\n.import m: direct\n.globaldp m\nlda m", &r, "96 ..");
    CHECK_ASM_OPT(".globaldp m\n.import m", &r,
                  "error: 'm' was declared direct, so it can't be declared absolute");
    CHECK_ASM_OPT(".exportdp m\n.export m: absolute\nm = 1", &r,
                  "error: 'm' was declared direct, so it can't be declared absolute");
    CHECK_ASM_OPT(".exportdp m\n.export m\nm = 1", &r, "");

    /* A direct export must have a direct value. */
    CHECK_ASM_OPT(".exportdp k\nk = $12", &r, "");
    CHECK_ASM_OPT(".exportdp v\n.segment \"DP\": direct\nv: .res 1", &r, " | DP: --");
    CHECK_ASM_OPT(".exportdp l\nl: nop", &r,
                  "error: 'l' is exported as direct, but its address is absolute");
    CHECK_ASM_OPT(".export k: direct\nk = $1234", &r,
                  "error: 'k' is exported as direct, but its address is absolute");
    CHECK_ASM_OPT(".globaldp k\nk = -1", &r,
                  "error: 'k' is exported as direct, but its address is absolute");
    CHECK_ASM_OPT(".import f\n.exportdp k\nk = f", &r,
                  "error: 'k' is exported as direct, but its address is absolute");
    CHECK_ASM_OPT(".import f\n.exportdp k\nk = .lobyte(f)", &r, ""); /* can't tell */

    /* .export and .global can define what they export. */
    CHECK_ASM_OPT(".export k = 5, j = k + 1\nlda #j", &r, "86 06");
    CHECK_ASM_OPT(".exportdp k: absolute = $1234", &r, "");
    CHECK_ASM_OPT(".export k = 5\nk = 6", &r, "error: 'k' is already defined");
    CHECK_ASM_OPT(".import i = 1", &r, "error: expected end of line");
    CHECK_ASM_OPT(".global @l", &r, "error: cheap local '@l' can't be declared global");
    CHECK_ASM_OPT(".global g\n.export g", &r, "error: exported symbol 'g' is never defined");
    CHECK_ASM_OPT(".global g\n.import g\nlda g", &r, "b6 .. ..");
}

static void test_data(void)
{
    CHECK_ASM(".byte 1, $ff, -128, 'a'", "01 ff 80 61");
    CHECK_ASM(".BYT \"ab\", 1, \"c\"", "61 62 01 63");
    CHECK_ASM(".byte \"\"", "");
    CHECK_ASM(".word $1234, -1", "12 34 ff ff"); /* big-endian */
    CHECK_ASM(".addr $1234\n.dbyt $5678", "12 34 56 78");
    CHECK_ASM(".dword $12345678, -2", "12 34 56 78 ff ff ff fe");
    CHECK_ASM(".lobytes $1234, $5678, $123456", "34 78 56");
    CHECK_ASM(".hibytes $1234, $5678, -1", "12 56 ff");
    CHECK_ASM(".asciiz \"ab\", \"c\"", "61 62 63 00"); /* one 0, after the last */
    CHECK_ASM(".asciiz \"\"", "00");

    /* Labels and forward references, including ones that layout moves. */
    CHECK_ASM("nop\nl: .word l, *", "12 00 01 00 03");
    CHECK_ASM(".word l\nlda fwd\nl: .byte l\nfwd = $1234", "00 05 b6 12 34 05");
    CHECK_ASM(".lobytes e-s, e\ns: nop\ne:", "01 03 12");

    /* '*' is the address of the value it is in. */
    AsmOptions o = defaults();
    o.org = 0x1000;
    CHECK_ASM_OPT(".word *, *", &o, "10 00 10 02");
    CHECK_ASM_OPT(".byte 1, *-$1000, *-$1000", &o, "01 01 02");
    CHECK_ASM_OPT("lda fwd\n.word *, *\nfwd = $1234", &o, "b6 12 34 10 03 10 05");

    CHECK_ASM(".byte 256", "error: value 256 doesn't fit in 8 bits");
    CHECK_ASM(".byte -129", "error: value -129 doesn't fit in 8 bits");
    CHECK_ASM(".word $10000", "error: value 65536 doesn't fit in 16 bits");
    CHECK_ASM(".byte l\nl = 300", "error: value 300 doesn't fit in 8 bits");
    CHECK_ASM(".byte", "error: expected expression, found end of line");
    CHECK_ASM(".byte 1,", "error: expected expression, found end of line");
    CHECK_ASM(".byte \"a\"+1", "error: expected end of line");
    CHECK_ASM(".word \"ab\"", "error: a string can't be used as a number here");
    CHECK_ASM(".lobytes \"a\"", "error: a string can't be used as a number here");
    CHECK_ASM(".asciiz", "error: expected string, found end of line");
    CHECK_ASM(".asciiz \"a\", 1", "error: expected string");

    o.org = 0xFFFE;
    CHECK_ASM_OPT(".word 1", &o, "00 01");
    CHECK_ASM_OPT(".byte 1, 2, 3", &o, "error: code extends past address $FFFF");

    /* In relocatable code, addresses are left for the linker. */
    AsmOptions r;
    asm_default_options(&r);
    CHECK_ASM_OPT(".word l, *\nl:", &r, ".. .. .. ..");
    CHECK_ASM_OPT(".dword l\nl:", &r, ".. .. .. ..");
    CHECK_ASM_OPT(".byte 1, l\n.lobytes l\n.hibytes l\nl:", &r, "01 .. .. ..");
    CHECK_ASM_OPT(".byte e-s\ns: .word 0\ne:", &r, "02 00 00");

    Asm a;
    asm_init(&a, &r);
    const char *text = "l: .word 1, l, *\n.lobytes l\n";
    CHECK(asm_assemble(&a, "<test>", text, strlen(text)));
    CHECK_INT_EQ(a.nstmts, 2);
    CHECK_INT_EQ(a.stmts[0].len, 6);
    CHECK_INT_EQ(a.segs[0].nfixups, 3);
    CHECK_INT_EQ(a.segs[0].fixups[0].offset, 2);
    CHECK_INT_EQ(a.segs[0].fixups[1].offset, 4);
    CHECK_INT_EQ(a.segs[0].fixups[2].offset, 6);
    CHECK_INT_EQ(a.segs[0].fixups[2].size, OSIZE_BYTE);
    CHECK_INT_EQ(a.segs[0].fixups[2].expr->kind, EXPR_UNARY);
    CHECK_INT_EQ(a.segs[0].fixups[2].expr->op, OP_LOBYTE);
    asm_free(&a);
}

static void test_reserve(void)
{
    CHECK_ASM(".res 3", "-- -- --");
    CHECK_ASM(".RES 1+1, 'a'", "61 61");
    CHECK_ASM("nop\n.res 2\nnop", "12 -- -- 12");
    CHECK_ASM(".res 0\nnop", "12");
    CHECK_ASM(".res 2\nl: .word l, *", "-- -- 00 02 00 04");
    CHECK_ASM("l: .res 2\n.word l, e\ne:", "-- -- 00 00 00 06");
    /* After an instruction that layout sizes. */
    CHECK_ASM("lda fwd\n.res 2\nl: .word l\nfwd = $1234", "b6 12 34 -- -- 00 05");
    CHECK_ASM("lda fwd\n.res 2\nl: .word l\nfwd = $12", "96 12 -- -- 00 04");

    CHECK_ASM(".res -1", "error: the count must be from 0 to 65536, not -1");
    CHECK_ASM(".res 65537", "error: the count must be from 0 to 65536, not 65537");
    CHECK_ASM(".res fwd\nfwd = 1", "error: the count must be a constant known at this point");
    CHECK_ASM(".res 1, 256", "error: the fill value must be from 0 to 255, not 256");
    CHECK_ASM(".res 1, -1", "error: the fill value must be from 0 to 255, not -1");
    CHECK_ASM(".res 1, fwd\nfwd = 1",
              "error: the fill value must be a constant known at this point");
    CHECK_ASM(".res", "error: expected expression, found end of line");
    CHECK_ASM(".res 1,", "error: expected expression, found end of line");
    CHECK_ASM(".res 1, 2, 3", "error: expected end of line");

    AsmOptions o = defaults();
    o.org = 0xFFFE;
    CHECK_ASM_OPT(".res 2", &o, "-- --");
    CHECK_ASM_OPT(".res 3", &o, "error: code extends past address $FFFF");
    CHECK_ASM_OPT(".res 3, 0", &o, "error: code extends past address $FFFF");
    CHECK_INT_EQ(errors, 1);
    CHECK_ASM_OPT("lda fwd\n.res 1\nfwd = $1234", &o, "error: code extends past address $FFFF");
    CHECK_INT_EQ(first_error_pos.line, 2);

    AsmOptions r;
    asm_default_options(&r);
    CHECK_ASM_OPT(".res 4\n.word *", &r, "-- -- -- -- .. ..");
    CHECK_PREFIX(xstrdup("nop\n.res 65535"), &r, "12 -- --");
    CHECK_ASM_OPT("nop\n.res 65536", &r, "error: segment 'CODE' is larger than 64K");

    /* The statement covers the space; the runs, the rest. */
    Asm a;
    asm_init(&a, &r);
    const char *text = "nop\n.res 3\nnop\nnop\n.res 1\n.res 2\n";
    CHECK(asm_assemble(&a, "<test>", text, strlen(text)));
    CHECK_INT_EQ(a.nstmts, 6);
    CHECK_INT_EQ(a.stmts[1].offset, 1);
    CHECK_INT_EQ(a.stmts[1].len, 3);
    CHECK_INT_EQ(a.segs[0].ncode, 9);
    CHECK_INT_EQ(a.segs[0].nruns, 2);
    CHECK_INT_EQ(a.segs[0].runs[0].offset, 0);
    CHECK_INT_EQ(a.segs[0].runs[0].len, 1);
    CHECK_INT_EQ(a.segs[0].runs[1].offset, 4);
    CHECK_INT_EQ(a.segs[0].runs[1].len, 2);
    asm_free(&a);
}

static void test_align(void)
{
    CHECK_ASM("nop\n.align 4\nnop", "12 -- -- -- 12");
    CHECK_ASM("nop\n.ALIGN 4, $ff\nnop", "12 ff ff ff 12");
    CHECK_ASM(".align 4\nnop", "12");
    CHECK_ASM("nop\n.align 1", "12");
    CHECK_ASM("nop\n.align 2\nl: .word l", "12 -- 00 02");
    AsmOptions o = defaults();
    o.org = 0x1001; /* absolute: from address 0 */
    CHECK_ASM_OPT(".align 4\nnop", &o, "-- -- -- 12");

    /*
     * After an instruction that layout sizes, layout works the padding out
     * (here it shrinks as the instruction grows).
     */
    CHECK_ASM("lda fwd\n.align 4\nl: .word l\nfwd = $1234", "b6 12 34 -- 00 04");
    CHECK_ASM("lda fwd\n.align 4\nl: .word l\nfwd = $12", "96 12 -- -- 00 04");
    CHECK_ASM("lda fwd\n.align 4, 0\nnop\nfwd = $12", "96 12 00 00 12");
    CHECK_ASM("lda fwd\n.align 2\n.align 4\nnop\nfwd = $1234", "b6 12 34 -- 12");
    /* Instructions that layout sizes see the padding. */
    o.org = 0;
    CHECK_PREFIX(xstrdup("leax t,pcr\n.align 128\nt: nop"), &o, "30 8c 7d --");
    CHECK_PREFIX(xstrdup("leax t,pcr\n.align 256\nt: nop"), &o, "30 8d 00 fc --");
    CHECK_PREFIX(xstrdup("leax t,pcr\nlda fwd\n.align 128\nt: nop\nfwd = $1234"), &o,
                 "30 8c 7d b6 12 34 --");

    CHECK_ASM(".align 3", "error: the alignment must be a power of two from 1 to $10000, not 3");
    CHECK_ASM(".align 0", "error: the alignment must be a power of two from 1 to $10000, not 0");
    CHECK_ASM(".align $20000",
              "error: the alignment must be a power of two from 1 to $10000, not 131072");
    CHECK_ASM(".align fwd\nfwd = 4", "error: the alignment must be a constant known at this point");
    CHECK_ASM(".align 2, 256", "error: the fill value must be from 0 to 255, not 256");

    /* The segment's alignment is the largest. */
    AsmOptions r;
    asm_default_options(&r);
    Asm a;
    asm_init(&a, &r);
    const char *text = ".align 16\n.align $10000\n.align 2\n"
                       ".segment \"DATA\"\nnop\n.align 8, 1\nnop\n.align 4\n"
                       ".segment \"BSS\"\n";
    CHECK(asm_assemble(&a, "<test>", text, strlen(text)));
    CHECK_INT_EQ(a.segs[0].align, 0x10000);
    CHECK_INT_EQ(a.segs[0].ncode, 0);
    CHECK_INT_EQ(a.segs[1].align, 8);
    CHECK_INT_EQ(a.segs[1].ncode, 12);
    CHECK_INT_EQ(a.segs[1].nruns, 1); /* filled padding joins the code around it */
    CHECK_INT_EQ(a.segs[1].runs[0].len, 9);
    CHECK_INT_EQ(a.segs[2].align, 1);
    asm_free(&a);

    /* A statement's length is its padding. */
    asm_init(&a, &r);
    text = "lda fwd\n.align 8\nfwd = $1234\n";
    CHECK(asm_assemble(&a, "<test>", text, strlen(text)));
    CHECK_INT_EQ(a.nstmts, 2);
    CHECK_INT_EQ(a.stmts[1].offset, 3);
    CHECK_INT_EQ(a.stmts[1].len, 5);
    asm_free(&a);
}

static void test_org(void)
{
    AsmOptions r;
    asm_default_options(&r); /* relocatable */

    /* Labels and '*' in an .org region are constants. */
    CHECK_ASM_OPT("nop\n.org $8000\nl: ldd #l\nlda l", &r, "12 cc 80 00 b6 80 00");
    CHECK_ASM_OPT(".org $8000\nldd #*\n.word *, *", &r, "cc 80 00 80 03 80 05");
    CHECK_ASM_OPT(".ORG $8000\nnop\n.org $9000\nl: ldd #l", &r, "12 cc 90 00");
    CHECK_ASM_OPT(".org $10\nl: lda l", &r, "96 10");
    /* A label before .org is at the address before it. */
    CHECK_ASM_OPT("nop\nl: .org $8000\n.reloc\nbra l", &r, "12 20 fe");

    /* Branches within the region are known; to or from relocatable code, not. */
    CHECK_ASM_OPT(".org $8000\nl: bra l\nbra m\nnop\nm:", &r, "20 fe 20 01 12");
    CHECK_ASM_OPT(".org $8000\nbra r\n.reloc\nr:", &r, "20 ..");
    CHECK_ASM_OPT("bra l\n.org $8000\nl:", &r, "20 ..");
    CHECK_ASM_OPT(".org $8000\nleax r,pcr\n.reloc\nr:", &r, "30 8d .. ..");
    CHECK_ASM_OPT(".org $FFF0\nbra $10", &r, "20 1e"); /* wraps around 64K */

    /* .reloc goes back to offsets in the segment. */
    CHECK_ASM_OPT("nop\n.org $8000\nnop\n.reloc\nl: ldd #l", &r, "12 12 cc .. ..");
    CHECK_ASM_OPT("nop\n.org $8000\nnop\n.reloc\nl: bra l", &r, "12 12 20 fe");
    CHECK_ASM_OPT(".reloc\nnop", &r, "12"); /* outside a region, nothing */

    /* Addresses in a region are known from its start, whatever came before. */
    CHECK_ASM_OPT("lda fwd\n.org $8000\nl: ldd #l\nfwd = $1234", &r, "b6 12 34 cc 80 00");
    CHECK_ASM_OPT(".org $8000\nlda fwd\nldd #*\nfwd = $12", &r, "96 12 cc 80 02");
    CHECK_ASM_OPT(".org $8000\nlda fwd\nldd #*\nfwd = $1234", &r, "b6 12 34 cc 80 03");

    /* Each segment has its own region. */
    CHECK_ASM_OPT(".org $8000\nnop\n.segment \"DATA\"\nl: ldd #l\n.segment \"CODE\"\nm: ldd #m",
                  &r, "12 cc 80 01 | DATA: cc .. ..");
    CHECK_ASM_OPT(".feature org_per_seg", &r, "");
    CHECK_ASM_OPT(".feature org_per_seg +", &r, "");
    CHECK_ASM_OPT(".feature org_per_seg -", &r, "error: org_per_seg can't be turned off");

    /* .align pads to a multiple of the address, and leaves the segment's alignment. */
    CHECK_ASM_OPT("nop\n.org $8001\n.align 4\nnop", &r, "12 -- -- -- 12");
    CHECK_ASM_OPT(".org $8001\nlda fwd\n.align 4\nnop\nfwd = $1234", &r, "b6 12 34 12");

    /* Statements record their addresses and offsets; .org and .reloc have no bytes. */
    Asm a;
    asm_init(&a, &r);
    const char *text = "lda fwd\n.align 2\n.org $8000\nnop\n.reloc\n.align 8\nnop\nfwd = $1234";
    CHECK(asm_assemble(&a, "<test>", text, strlen(text)));
    CHECK_INT_EQ(a.segs[0].align, 8);
    CHECK_INT_EQ(a.nstmts, 5);
    CHECK_INT_EQ(a.stmts[2].pos.line, 4);
    CHECK_INT_EQ(a.stmts[2].addr, 0x8000);
    CHECK_INT_EQ(a.stmts[2].offset, 4);
    CHECK_INT_EQ(a.stmts[3].addr, 5);
    CHECK_INT_EQ(a.stmts[3].len, 3);
    CHECK_INT_EQ(a.stmts[4].addr, 8);
    CHECK_INT_EQ(a.stmts[4].offset, 8);
    asm_free(&a);
    asm_init(&a, &r);
    text = ".org $8000\n.align 4";
    CHECK(asm_assemble(&a, "<test>", text, strlen(text)));
    CHECK_INT_EQ(a.segs[0].align, 1);
    asm_free(&a);

    CHECK_ASM_OPT(".org $10000", &r, "error: the address must be from 0 to $FFFF, not 65536");
    CHECK_ASM_OPT(".org -1", &r, "error: the address must be from 0 to $FFFF, not -1");
    CHECK_ASM_OPT(".org fwd\nfwd = 1", &r,
                  "error: the address must be a constant known at this point");
    CHECK_ASM_OPT(".org", &r, "error: expected expression");
    CHECK_ASM_OPT(".reloc 1", &r, "error: expected end of line");
    CHECK_ASM_OPT(".org $FFFF\nnop\nnop", &r, "error: code extends past address $FFFF");
    CHECK_ASM_OPT(".org $FFFF\n.res 2", &r, "error: code extends past address $FFFF");
    CHECK_ASM_OPT(".org $FFFE\nlda fwd\nfwd = $1234", &r,
                  "error: code extends past address $FFFF");
}

static void test_cheap_locals(void)
{
    CHECK_ASM("g: nop\n@x: nop\nbra @x", "12 12 20 fd");
    CHECK_ASM("g: bra @x\nnop\n@x: nop", "20 01 12 12");
    /* Each label starts a new scope. */
    CHECK_ASM("a: nop\n@x: nop\nb: nop\n@x: nop\nbra @x", "12 12 12 12 20 fd");
    CHECK_ASM("a: bra @x\n@x: nop\nb: bra @x\nnop\n@x: nop", "20 00 12 20 01 12 12");
    /* ... and so does a constant, but not an import. */
    CHECK_ASM("g: bra @x\nc = 5\n@x: nop", "error: undefined symbol '@x'");
    CHECK_INT_EQ(first_error_pos.line, 1);
    CHECK_INT_EQ(errors, 1);
    CHECK_ASM("g: bra @x\n.import f\n@x: nop", "20 00 12");
    /* A cheap local can be a constant, which doesn't start a scope. */
    CHECK_ASM("g:\n@x = 5\n@y: lda #@x\nbra @y", "86 05 20 fc");
    /* A constant's expression is in the scope before it. */
    CHECK_ASM("g:\n@x = 3\nc = @x\nlda #c", "86 03");
    CHECK_ASM("g: lda fwd\n@x: bra @x\nfwd = $1234", "b6 12 34 20 fe");
    /* Scopes don't depend on segments. */
    CHECK_ASM("g: nop\n@x: nop\n.segment \"DATA\"\n.word @x", "12 12 | DATA: 00 01");
    /* Unnamed labels don't start a scope. */
    CHECK_ASM("g:\n@x: nop\n: nop\nbra @x", "12 12 20 fc");

    CHECK_ASM("@x: nop", "error: cheap local '@x' must come after a label or constant, "
                         "which it belongs to");
    CHECK_ASM("lda #@x\ng:", "error: cheap local '@x' must come after a label or constant");
    CHECK_ASM("g:\n@x: nop\n@x: nop", "error: '@x' is already defined");
    CHECK_ASM("g:\n@x nop", "error: expected ':', '=' or '.set' after a cheap local");
    CHECK_ASM("g:\n.export @x\n@x:", "error: cheap local '@x' can't be exported");
    CHECK_ASM("g:\n.import f, @x", "error: cheap local '@x' can't be imported");
}

static void test_unnamed_labels(void)
{
    CHECK_ASM(": nop\nbra :-", "12 20 fd");
    CHECK_ASM("bra :+\nnop\n: nop", "20 01 12 12");
    /* ':-' includes a label on the same line. */
    CHECK_ASM(": bra :-", "20 fe");
    CHECK_ASM(": bra :+\n: bra :-\n: bra :--", "20 00 20 fe 20 fc");
    CHECK_ASM("bra :++\n: nop\n: nop", "20 01 12 12");
    CHECK_ASM(".word :+, :++, :+++\n:\n: nop\n:", "00 06 00 06 00 07 12");
    CHECK_ASM(": lda fwd\nbra :-\nfwd = $1234", "b6 12 34 20 fb");

    CHECK_ASM("bra :-", "error: there is no unnamed label before this reference");
    CHECK_ASM(": nop\nbra :--", "error: there aren't 2 unnamed labels before this reference");
    CHECK_ASM("nop\nbra :+", "error: there is no unnamed label after this reference");
    CHECK_INT_EQ(first_error_pos.line, 2);
    CHECK_ASM("bra :++\n: nop", "error: there aren't 2 unnamed labels after this reference");
    CHECK_INT_EQ(errors, 1);
    CHECK_ASM(".word :+, :++\n.word :+", "error: there is no unnamed label after this reference");
    CHECK_INT_EQ(errors, 2);
    CHECK_ASM(".export :+", "error: an unnamed label can't be exported");
}

static void test_modes(void)
{
    CHECK_ASM("sexw", "error: 'sexw' is a 6309 instruction");
    CHECK_ASM(".setcpu \"6309\"\nsexw", "14");
    CHECK_ASM(".setcpu \"6309\"\nsexw\n.setcpu \"6809\"\nsexw",
              "error: 'sexw' is a 6309 instruction");
    CHECK_INT_EQ(first_error_pos.line, 4);
    /* Which names are mnemonics changes too. */
    CHECK_ASM("addr: nop", "12");
    CHECK_ASM(".setcpu \"6309\"\naddr: nop", "error: expected register");
    CHECK_ASM(".setcpu \"6502\"", "error: unknown CPU '6502' (use \"6809\" or \"6309\")");
    CHECK_ASM(".setcpu 6309", "error: expected CPU name (a string), found integer 6309");

    CHECK_ASM("lda #<$1234", "error: '<' forces an operand size");
    CHECK_ASM(".feature lt_gt_bytes\nlda #<$1234\nldb #>$1234", "86 34 c6 12");
    CHECK_ASM(".FEATURE LT_GT_BYTES +\nlda #<$1234", "86 34");
    CHECK_ASM(".feature lt_gt_bytes\n.feature lt_gt_bytes -\nlda <$12\nlda >$12",
              "96 12 b6 00 12");
    CHECK_ASM(".feature lt_gt_bytes, lt_gt_bytes -\nlda <$12", "96 12");
    AsmOptions o = defaults();
    o.lt_gt_bytes = true;
    CHECK_ASM_OPT(".feature lt_gt_bytes -\nlda <$12", &o, "96 12");
    CHECK_ASM(".feature lt_gt_bytes off, lt_gt_bytes on\nlda <$12", "96 12");
    CHECK_ASM(".feature labels_without_colons",
              "error: ca69 has no feature 'labels_without_colons'");
    CHECK_ASM(".feature", "error: expected feature name, found end of line");
    CHECK_ASM(".feature lt_gt_bytes yes",
              "error: expected '+', '-', 'on' or 'off', found identifier 'yes'");
}

static void test_conditionals(void)
{
    CHECK_ASM(".if 1\nnop\n.endif", "12");
    CHECK_ASM(".if 0\nnop\n.endif", "");
    CHECK_ASM(".IF 0\nnop\n.ELSE\nswi\n.ENDIF", "3f");
    CHECK_ASM(".if 0\n.byte 1\n.elseif 1\n.byte 2\n.elseif 1\n.byte 3\n.else\n.byte 4\n.endif",
              "02");
    CHECK_ASM(".if 0\n.byte 1\n.elseif 0\n.byte 2\n.else\n.byte 4\n.endif", "04");
    CHECK_ASM(".if 0\n.if 1\n.byte 1\n.else\n.byte 2\n.endif\n.byte 3\n.else\n.byte 4\n.endif",
              "04");
    CHECK_ASM(".if 1\n.if 0\n.byte 1\n.else\n.byte 2\n.endif\n.byte 3\n.endif", "02 03");
    /* Skipped lines aren't read, except to follow nesting. */
    CHECK_ASM(".if 0\n.if garbage(\nlda #300\nfoo bar\n.elseif nope\n.endif\n.endif\nnop", "12");
    CHECK_ASM(".if 1\n.elseif nope\n.endif", "");
    CHECK_ASM(".if 0\nl: .endif\nnop", "12");
    CHECK_ASM(".if 0\nl: nop\n.endif\n.ifdef l\n.byte 1\n.endif", "");
    CHECK_ASM("l: .if 1\n.word l\n.endif", "00 00");
    CHECK_ASM("c = 3\n.if c = 3 && 2 > 1\nnop\n.endif", "12");

    CHECK_ASM(".if fwd\n.endif\nfwd = 1",
              "error: the condition must be a constant known at this point");
    CHECK_ASM(".if nope\n.endif", "error: the condition must be a constant known at this point");
    AsmOptions r;
    asm_default_options(&r);
    CHECK_ASM_OPT("l: .if l\n.endif", &r, "error: the condition must be a constant");

    /* .ifdef: a label or constant defined at this point; not an import (as in ca65). */
    CHECK_ASM("c = 1\n.ifdef c\nnop\n.endif", "12");
    CHECK_ASM(".ifdef c\nnop\n.endif\nc = 1", "");
    CHECK_ASM(".byte foo\n.ifdef foo\n.byte 1\n.else\n.byte 2\n.endif\nfoo = 3", "03 02");
    CHECK_ASM(".import f\n.ifdef f\nnop\n.endif", "");
    CHECK_ASM(".ifndef G\nG = 1\nnop\n.endif\n.ifndef G\nswi\n.endif", "12");
    CHECK_ASM("g:\n@x:\n.ifdef @x\nnop\n.endif\n.ifdef @y\nswi\n.endif", "12");
    CHECK_ASM("a:\n@x:\nb:\n.ifdef @x\nnop\n.endif", "");
    /* .ifconst: a constant known at this point. */
    CHECK_ASM(".ifconst 1+1\nnop\n.endif\n.ifnconst 1\nswi\n.endif", "12");
    CHECK_ASM(".ifconst fwd\nnop\n.else\nswi\n.endif\nfwd = 1", "3f");
    CHECK_ASM_OPT("l: .ifconst l\nnop\n.else\nswi\n.endif", &r, "3f");
    CHECK_ASM_OPT(".ifnconst *\nnop\n.endif", &r, "12");
    CHECK_ASM(".ifconst nope\n.endif", "error: undefined symbol 'nope'");
    /* The functions. */
    CHECK_ASM("c = 1\n.byte .defined(c), .def(d), .DEFINED(fwd), .const(c), .const(fwd)\nfwd = 2",
              "01 00 00 01 00");
    CHECK_ASM_OPT("l: .byte .const(*), .const(l - l), .const(l)", &r, "00 01 00");
    /* As in ca65, && and || evaluate both sides. */
    CHECK_ASM(".if .defined(c) && c > 1\nnop\n.endif",
              "error: the condition must be a constant known at this point");
    CHECK_ASM(".byte .defined(1)", "error: expected symbol name");

    CHECK_ASM(".endif", "error: '.endif' without '.if'");
    CHECK_ASM(".else", "error: '.else' without '.if'");
    CHECK_ASM(".elseif 1", "error: '.elseif' without '.if'");
    CHECK_ASM(".if 1\n.else\n.else\n.endif", "error: '.else' after '.else'");
    CHECK_ASM(".if 1\n.else\n.elseif 1\n.endif", "error: '.elseif' after '.else'");
    CHECK_ASM("nop\n.if 1\n.if 0\n.endif", "error: '.if' has no '.endif' in this file");
    CHECK_INT_EQ(first_error_pos.line, 2);
    CHECK_INT_EQ(errors, 1);
    CHECK_ASM(".IFDEF x", "error: '.IFDEF' has no '.endif' in this file");
    CHECK_ASM(".if 1 2\n.endif", "error: expected end of line");
    CHECK_ASM(".ifdef 1\n.endif", "error: expected symbol name");
    CHECK_ASM(".if 1\n.endif junk", "error: expected end of line");
    CHECK_ASM(".if 1\n.else junk\n.endif", "error: expected end of line");
}

static void test_messages(void)
{
    CHECK_ASM(".error \"bad value\"", "error: bad value");
    CHECK_INT_EQ(first_error_pos.col, 8);
    CHECK_ASM(".if 0\n.error \"x\"\n.endif", "");
    CHECK_ASM(".warning \"careful\"\nnop", "12");
    CHECK_INT_EQ(warnings, 1);
    CHECK_STR_EQ(first_warning, "careful");
    CHECK_ASM(".error 1", "error: expected message (a string), found integer 1");
    CHECK_ASM(".warning", "error: expected message (a string)");
    CHECK_ASM(".out", "error: expected message (a string)");
}

/* The .setdp directive. */
static void test_setdp_directive(void)
{
    /* Without .setdp, page 0 is assumed, and forcing keeps the low byte. */
    CHECK_ASM("lda $12\nlda $2012\nlda <$2012", "96 12 b6 20 12 96 12");
    CHECK_ASM(".setdp $20\nlda $2012\nlda $12\nlda <$2034\nlda >$2012",
              "96 12 b6 00 12 96 34 b6 20 12");
    CHECK_ASM(".setdp $20\nlda <$1234",
              "error: address $1234 is not in the direct page ($2000-$20FF)");
    CHECK_ASM("lda $12\n.setdp $20\nlda $12\n.setdp 0\nlda $12", "96 12 b6 00 12 96 12");
    /* An instruction keeps the page in effect where it is, whenever its
       operand becomes known. */
    CHECK_ASM(".setdp $20\nlda v\n.setdp 0\nv = $2005", "96 05");
    CHECK_ASM("lda v\n.setdp $20\nv = $2005", "b6 20 05");
    CHECK_ASM(".setdp $20\nlda <v\n.setdp 0\nv = $2005", "96 05");
    CHECK_ASM("lda <v\n.setdp $20\nv = $2005", "96 05");
    CHECK_ASM(".setdp $20\nlda <v\n.setdp 0\nv = $0005",
              "error: address $0005 is not in the direct page ($2000-$20FF)");
    /* Bit operations have only direct addressing; unforced, the address
       must be in the page. */
    AsmOptions opt = cpu6309();
    CHECK_ASM_OPT(".setdp $20\nband a,1,2,$2010", &opt, "11 30 4a 10");
    CHECK_ASM_OPT(".setdp $20\nband a,1,2,$10", &opt,
                  "error: address $0010 is not in the direct page ($2000-$20FF)");
    CHECK_ASM_OPT("band a,1,2,$2010", &opt,
                  "error: address $2010 is not in the direct page ($0000-$00FF)");
    /* With a segment, the page isn't known: absolute addresses are direct
       only when forced, and the linker checks them. */
    CHECK_ASM(".setdp \"DPVARS\"\nlda $12\nlda <$2012", "b6 00 12 96 12");
    CHECK_ASM_OPT(".setdp \"DPVARS\"\nband a,1,2,$2010", &opt, "11 30 4a 10");
    CHECK_ASM(".setdp \"DPVARS\"\n.segment \"DPVARS\": direct\nv: .res 1", " | DPVARS: --");
    CHECK_ASM(".segment \"DPVARS\"\n.setdp \"DPVARS\"",
              "error: '.setdp' names segment 'DPVARS', which isn't direct");
    CHECK_INT_EQ(first_error_pos.line, 2);
    CHECK_INT_EQ(first_error_pos.col, 8);
    CHECK_ASM(".setdp \"DPVARS\"\n.segment \"DPVARS\"",
              "error: '.setdp' names segment 'DPVARS', which isn't direct");
    /* Errors. */
    CHECK_ASM(".setdp $2000", "error: direct page 8192 isn't from 0 to 255 (a page number: $20 "
                              "for $2000-$20FF)");
    CHECK_ASM(".setdp -1", "error: direct page -1 isn't from 0 to 255");
    CHECK_ASM(".setdp p\np = 2", "error: the direct page must be a constant known at this point");
    CHECK_ASM(".setdp \"1x\"", "error: '1x' is not a valid segment name");
    CHECK_ASM(".setdp", "error: expected expression");
}

/*
 * .assert: error and warning are checked once the source is read, if the
 * value is a constant then; the rest go to the linker.
 */
static void test_assert(void)
{
    CHECK_ASM(".assert 1, error, \"fine\"\nnop", "12");
    CHECK_INT_EQ(warnings, 0);
    CHECK_ASM(".assert 0, error, \"bad value\"", "error: bad value");
    CHECK_INT_EQ(first_error_pos.line, 1);
    CHECK_INT_EQ(first_error_pos.col, 9);
    CHECK_ASM(".assert 0, error", "error: assertion failed");
    CHECK_ASM(".assert 0, ERROR, \"\"", "error: assertion failed");
    CHECK_ASM(".assert 0, Warning, \"careful\"\nnop", "12");
    CHECK_INT_EQ(warnings, 1);
    CHECK_STR_EQ(first_warning, "careful");
    CHECK_ASM(".assert 0, warning", "");
    CHECK_STR_EQ(first_warning, "assertion failed");
    /* A constant defined later counts, as do addresses after layout. */
    CHECK_ASM(".assert k = 2, error, \"k isn't 2\"\nk = 3", "error: k isn't 2");
    CHECK_ASM("nop\n.assert * = 1, error\nnop", "12 12");
    CHECK_ASM("nop\n.assert * = 2, error\nnop", "error: assertion failed");
    CHECK_ASM("s: lbra e\n.assert e - s = 3, error\ne:", "16 00 00");
    CHECK_ASM("s: bra e\n.assert e - s = 3, error\ne:", "error: assertion failed");
    /* Not checked: lderror and ldwarning, and link-time values. */
    CHECK_ASM(".assert 0, lderror\n.assert 0, ldwarning", "");
    CHECK_INT_EQ(warnings, 0);
    AsmOptions rel;
    asm_default_options(&rel);
    CHECK_ASM_OPT(".import f\n.assert f = 1, error\nl: .assert l = 0, warning", &rel, "");
    CHECK_INT_EQ(warnings, 0);
    /* Not assembled. */
    CHECK_ASM(".if 0\n.assert 0, error\n.endif", "");
    /* Errors. */
    CHECK_ASM(".assert 0", "error: expected ','");
    CHECK_ASM(".assert 0, fatal", "error: expected assertion action (error, warning, lderror or "
                                  "ldwarning), found identifier 'fatal'");
    CHECK_ASM(".assert 0, error, 5", "error: expected message (a string)");
    CHECK_ASM(".assert 0, error, \"a\", \"b\"", "error: expected end of line");
    CHECK_ASM(".assert 1/0, error", "error: division by zero");
}

static void test_defines(void)
{
    AsmDefine defs[] = { { "P", 16 }, { "Q", 0 }, { "N", -1 } };
    AsmOptions o = defaults();
    o.defines = defs;
    o.ndefines = 3;
    CHECK_ASM_OPT(".byte P, Q, N", &o, "10 00 ff");
    CHECK_ASM_OPT(".ifdef Q\nnop\n.endif\n.if Q\nswi\n.endif", &o, "12");
    CHECK_ASM_OPT("P = 2", &o, "error: 'P' is already defined");
    /* They don't start a scope for cheap locals. */
    CHECK_ASM_OPT("@x: nop", &o, "error: cheap local '@x' must come after a label or constant");
}

static void test_macros(void)
{
    CHECK_ASM(".macro m\nnop\n.endmacro\nm\nm", "12 12");
    CHECK_ASM(".MACRO m\nnop\n.ENDMAC\n.mac n\nswi\n.endmacro\nm\nn", "12 3f");
    /* Arguments replace parameters as tokens. */
    CHECK_ASM(".macro m p\n.byte p * 2\n.endmacro\nm 1+1\nm {1+1}", "03 03");
    CHECK_ASM(".macro m p, q, r\n.byte .paramcount\n.endmacro\nm\nm 1\nm 1,\nm 1,,\nm ,2\n"
              "m 1,2,3\nm ,,",
              "00 01 02 03 02 03 03");
    CHECK_ASM(".macro m p, q\n.byte p\n.endmacro\nm (1),2\nm {3,4}", "01 03 04");
    CHECK_ASM(".macro m p, q\n.byte p+q\n.endmacro\nm (1,2)", "03"); /* parentheses don't group */
    CHECK_ASM(".macro m p, q\n.byte p q\n.endmacro\nm 1", "01");
    CHECK_ASM(".macro m p\n.ifblank p\n.byte 1\n.else\n.byte 2\n.endif\n"
              ".byte .blank(p), .blank({p})\n.endmacro\nm\nm 5",
              "01 01 01 02 00 00");
    CHECK_ASM(".macro m p\n.ifnblank p\n.byte p\n.endif\n.endmacro\nm\nm {}\nm 7", "07");
    /* .local names are unique to each call, wherever .local is in the body. */
    CHECK_ASM(".macro m\n.local l\nl: bra l\n.endmacro\nm\nm", "20 fe 20 fe");
    CHECK_ASM(".macro m\nl: nop\n.local l, k\nk: .word l\n.endmacro\nm\nm", "12 00 00 12 00 03");
    /* A label before a call is defined at the call. */
    CHECK_ASM(".macro m p\n.word p\n.endmacro\nl: nop\nx: m x", "12 00 01");
    /* Calls in expansions, and recursion that ends. */
    CHECK_ASM(".macro inner\nnop\n.endmacro\n.macro outer\ninner\nswi\n.endmacro\nouter",
              "12 3f");
    CHECK_ASM(".macro count n\n.if n > 0\n.byte n\ncount n-1\n.endif\n.endmacro\ncount 3",
              "03 02 01");
    CHECK_ASM(".macro m\nm\n.endmacro\nm", "error: macro calls are nested more than 256 deep");
    CHECK_INT_EQ(errors, 1);
    /* .exitmacro, from inside a conditional. */
    CHECK_ASM(".macro m\n.if 1\n.exitmacro\n.endif\n.byte 1\n.endmacro\nm\n.byte 2", "02");
    CHECK_ASM(".exitmacro", "error: '.exitmacro' outside of a macro");
    /* An expansion doesn't start a scope for cheap locals. */
    CHECK_ASM("g:\n.macro m\n@x: nop\n.endmacro\nm\nbra @x", "12 20 fd");
    CHECK_ASM("g:\n.macro m\n@x: nop\n.endmacro\nm\nm", "error: '@x' is already defined");
    /* Conditionals end in the expansion they start in. */
    CHECK_ASM(".macro m\n.if 1\n.endmacro\nm", "error: '.if' has no '.endif' in this macro");
    CHECK_ASM(".if 1\n.macro m\n.endif\n.endmacro\nm\n.endif",
              "error: '.endif' without '.if' in this macro");
    /* A macro in a branch that isn't assembled isn't defined. */
    CHECK_ASM(".if 0\n.macro m\nnop\n.endmacro\n.endif\nm", "error: unknown instruction 'm'");
    /* The mode at the call applies. */
    CHECK_ASM(".macro m\nlda #<$1234\n.endmacro\n.feature lt_gt_bytes\nm", "86 34");
    /* Names are case-sensitive, and a call comes before a label, as in ca65. */
    CHECK_ASM(".macro M\nnop\n.endmacro\nm", "error: unknown instruction 'm'");
    CHECK_ASM(".macro m\nnop\n.endmacro\nm: nop",
              "error: too many arguments for macro 'm' (it takes 0)");
    CHECK_ASM(".macro sexw\nnop\n.endmacro\nsexw", "12"); /* not a 6809 instruction */

    /* Errors in an expansion are at the body's line, with a note at the call. */
    CHECK_ASM(".macro m\nlda #300\n.endmacro\nnop\nm", "error: value 300 doesn't fit in 8 bits");
    CHECK_INT_EQ(first_error_pos.line, 2);
    CHECK_INT_EQ(notes, 1);
    CHECK_INT_EQ(last_note_pos.line, 5);

    CHECK_ASM(".macro lda\n.endmacro", "error: 'lda' is an instruction, so it can't be a macro name");
    CHECK_ASM(".macro m\n.endmacro\n.macro m\n.endmacro", "error: macro 'm' is already defined");
    CHECK_ASM(".macro m p, p\n.endmacro", "error: 'p' is given twice");
    CHECK_ASM(".macro m p q\n.endmacro", "error: expected ',' or end of line, found identifier 'q'");
    CHECK_ASM(".macro 1\n.endmacro", "error: expected macro name, found integer 1");
    CHECK_ASM("nop\n.macro m\nnop", "error: '.macro' has no '.endmacro'");
    CHECK_INT_EQ(first_error_pos.line, 2);
    CHECK_ASM(".macro m\n.macro n\n.endmacro", "error: a macro can't be defined inside another");
    CHECK_ASM(".macro m\n.local 1\n.endmacro", "error: expected local name");
    CHECK_ASM(".endmacro", "error: '.endmacro' without '.macro'");
    CHECK_ASM(".local x", "error: '.local' can only be used in a macro body");
    CHECK_ASM(".byte .paramcount", "error: '.paramcount' can only be used in a macro body");
    CHECK_ASM(".macro m p\n.byte p\n.endmacro\nm 1, 2",
              "error: too many arguments for macro 'm' (it takes 1)");
    CHECK_ASM(".macro m p\n.byte p\n.endmacro\nm {1", "error: missing '}'");
    CHECK_ASM(".macro m p\n.byte p\n.endmacro\nm 1}", "error: '}' without '{'");
}

static void test_repeat(void)
{
    CHECK_ASM(".repeat 3\nnop\n.endrepeat\nclra", "12 12 12 4f");
    CHECK_ASM(".REPEAT 2, i\nlda i,x\n.ENDREP", "a6 84 a6 01");
    CHECK_ASM(".repeat 2, i\n.repeat 2, j\n.byte i*16+j\n.endrep\n.endrep", "00 01 10 11");
    CHECK_ASM(".repeat 0\nnop\n.endrep\n.repeat 2\n.endrep\nclra", "4f");
    CHECK_ASM("n = 2\n.repeat n, k\n.byte k\n.endrep", "00 01");
    /* Only identifiers are replaced, so labels can't be named like the counter. */
    CHECK_ASM(".repeat 2, s\n.byte .strlen(\"s\")\n.endrep", "01 01");
    CHECK_ASM(".repeat 1, k\nk: nop\n.endrep", "error: expected instruction, found integer 0");
    CHECK_ASM(".repeat 1, i\n.repeat 1, i\n.endrep\n.endrep",
              "error: expected the name of the counter, found integer 0");
    /* `.endrepeat` after something on its line ends that line. */
    CHECK_ASM(".repeat 2\nnop .endrep\nclra", "12 12 4f");
    /* In a macro, with a parameter as the count. */
    CHECK_ASM(".macro m n\n.repeat n\nnop\n.endrep\n.endmacro\nm 2\nm 0", "12 12");
    /* `.exitmacro` ends the repeats in the macro too (decided; ca65 finishes them). */
    CHECK_ASM(".macro m\n.repeat 3, q\n.if q = 1\n.exitmacro\n.endif\n.byte $50+q\n.endrep\n"
              ".byte $5f\n.endmacro\nm\n.byte $aa",
              "50 aa");
    CHECK_ASM(".repeat 2\n.exitmacro\n.endrep", "error: '.exitmacro' outside of a macro");
    CHECK_INT_EQ(errors, 2);
    /* Conditionals end in the pass they start in. */
    CHECK_ASM(".repeat 2, k\n.if k = 0\n.byte 1\n.else\n.byte 2\n.endif\n.endrep", "01 02");
    CHECK_ASM(".repeat 1\n.if 1\n.endrep", "error: '.if' has no '.endif' in this '.repeat'");
    CHECK_ASM(".if 1\n.repeat 1\n.endif\n.endrep\n.endif",
              "error: '.endif' without '.if' in this '.repeat'");
    /* Errors in a pass get a note at the `.repeat`, saying which pass. */
    CHECK_ASM("nop\n.repeat 2, k\n.byte 255+k\n.endrep", "error: value 256 doesn't fit in 8 bits");
    CHECK_INT_EQ(first_error_pos.line, 3);
    CHECK_INT_EQ(last_note_pos.line, 2);
    /* A repeat in a branch that isn't assembled isn't. */
    CHECK_ASM(".if 0\n.repeat 2\nnop\n.endrep\n.endif\nclra", "4f");

    CHECK_ASM(".repeat n\nnop\n.endrep\nn = 1", "error: the count must be a constant known at this point");
    CHECK_INT_EQ(errors, 1); /* and the body isn't assembled */
    CHECK_ASM(".repeat -1\n.endrep", "error: the count must be at least 0, not -1");
    CHECK_ASM(".repeat 1, 2\n.endrep", "error: expected the name of the counter, found integer 2");
    CHECK_ASM(".repeat 1 2\n.endrep", "error: expected ',' or end of line, found integer 2");
    CHECK_ASM(".repeat 1\n.endrep 2", "error: expected end of line, found integer 2");
    CHECK_ASM("nop\n.repeat 1\nnop", "error: '.repeat' has no '.endrepeat'");
    CHECK_INT_EQ(first_error_pos.line, 2);
    CHECK_ASM(".endrepeat", "error: '.endrepeat' without '.repeat'");
}

static void test_define(void)
{
    CHECK_ASM(".define ONE 1\n.define LIST 1, 2\n.byte ONE, LIST", "01 01 02");
    CHECK_ASM(".define EMPTY\n.byte 3 EMPTY", "03");
    /* A call's arguments aren't in parentheses (ca65's manual says so). */
    CHECK_ASM(".define TWICE(v) (v*2)\n.byte TWICE 3, TWICE(3)+1, TWICE {3}+1", "06 05 07");
    CHECK_ASM(".define SUM(p, q) p+q\n.byte SUM 1, 2\n.byte SUM {1, 2}, 3", "03 01 05");
    /* In operands: the last argument ends at a comma. */
    CHECK_ASM(".define OFF(v) v+1\nlda OFF 2,x\nlda [OFF 2,y]", "a6 03 a6 b8 03");
    CHECK_ASM(".define IMM #\nlda IMM 5", "86 05");
    /* Anywhere: a statement, a label, a directive's name. */
    CHECK_ASM(".define EQU =\nv EQU 4\nlda #v", "86 04");
    CHECK_ASM(".define LBL here\nLBL: bra here", "20 fe");
    CHECK_ASM(".define ZERO clra\nZERO\nl: ZERO", "4f 4f");
    CHECK_ASM(".define IFX .if 1\nIFX\nnop\n.endif", "12");
    /* Names are case-sensitive; a body keeps replacements as they were. */
    CHECK_ASM(".define ONE 1\n.define one 2\n.byte ONE, one", "01 02");
    CHECK_ASM(".define ONE 1\n.macro m\n.byte ONE\n.endmacro\n.undefine ONE\n.define ONE 2\n"
              "m\n.byte ONE",
              "01 02");
    CHECK_ASM(".define A B\n.define B 5\n.byte A", "05");
    CHECK_ASM(".define ONE 1\n.define TWO ONE+ONE\n.undef ONE\n.byte TWO", "02");
    /* With a `.repeat`'s counter, and in one. */
    CHECK_ASM(".define SQ(v) v*v\n.repeat 3, k\n.byte SQ k\n.endrep", "00 01 04");
    CHECK_ASM(".define N 2\n.repeat N\nnop\n.endrep", "12 12");

    /* Even in a line that isn't assembled, as in ca65. */
    CHECK_ASM(".define F(p) p\n.if 0\nF\n.endif", "error: argument 1 of 'F' is empty");
    CHECK_ASM(".define F(p, q) p+q\n.byte F 1", "error: 'F' takes 2 arguments, separated by commas");
    CHECK_INT_EQ(errors, 1);
    CHECK_ASM(".define F(p) p\n.byte F {1", "error: missing '}' in argument 1 of 'F'");
    CHECK_ASM(".define F(p) p\n.byte F {}", "error: argument 1 of 'F' is empty");
    CHECK_ASM(".define SELF SELF+1", "error: 'SELF' can't be used in its own definition");
    CHECK_ASM(".define SP (9)", "error: expected a parameter name or ')', found integer 9");
    CHECK_ASM(".define F(p, p) p", "error: 'p' is given twice");
    CHECK_ASM(".define 1", "error: expected the name of the define, found integer 1");
    CHECK_ASM(".define lda 1", "error: 'lda' is an instruction, so it can't be a macro name");
    CHECK_ASM(".macro m\n.endmacro\n.define m 1", "error: macro 'm' is already defined");
    CHECK_ASM(".define m 1\n.define m 2", "error: macro 'm' is already defined");
    CHECK_ASM(".undefine nope", "error: 'nope' wasn't defined with '.define'");
    CHECK_ASM(".undefine 1", "error: expected the name of a define, found integer 1");
    /* An error in a replacement's tokens is at the `.define`'s line. */
    CHECK_ASM(".define BIG 300\nnop\nlda #BIG", "error: value 300 doesn't fit in 8 bits");
    CHECK_INT_EQ(first_error_pos.line, 1);
}

static void test_macro_names(void)
{
    CHECK_ASM(".macro m\n.endmacro\n.byte .definedmacro(m), .definedmacro(n)", "01 00");
    CHECK_ASM(".define D 1\n.byte .definedmacro(D)", "error: expected the name of a macro, found integer 1");
    CHECK_ASM(".macro m\nnop\n.endmacro\nm\n.delmacro m\n.byte .definedmacro(m)", "12 00");
    CHECK_ASM(".macro m\nnop\n.endmacro\n.delmac m\n.macro m\nclra\n.endmacro\nm", "4f");
    CHECK_ASM(".delmacro nope", "error: there is no macro 'nope'");
    CHECK_ASM(".macro m\n.delmacro m\n.endmacro\nm",
              "error: 'm' can't be deleted while it is being expanded");
}

static void test_token_functions(void)
{
    CHECK_ASM(".byte .concat(\"a\", \"\", \"b\")", "61 62");
    CHECK_ASM(".byte .string(nm), .string(@l), .string(2*3)", "6e 6d 40 6c 36");
    /* .ident makes a label, a cheap local, an instruction, an operand. */
    CHECK_ASM(".ident(\"lab\"): nop\nbra .ident(\"lab\")", "12 20 fd");
    CHECK_ASM("g:\n.ident(\"@l\"): nop\nbra @l", "12 20 fd");
    CHECK_ASM(".ident(.concat(\"ld\", \"a\")) #1", "86 01");
    CHECK_ASM(".ident(\"1ab\") = 1", "error: \"1ab\" isn't a name, so '.ident' can't make one of it");
    /* .left, .mid and .right, in an operand. */
    CHECK_ASM("lda .mid(2, 3, {b c 5,x d})", "a6 05");
    CHECK_ASM("lda .left(1, 6),x\nlda .right(2, {b ,y})", "a6 06 a6 a4");
    CHECK_ASM(".byte .left(1, .right(2, 4 5 6)), .left(0, 7) 8", "05 08");
    CHECK_ASM(".byte .left(1, 2 3", "error: expected ')', found end of line");
    CHECK_ASM(".byte .left(n, 2)", "error: the count must be a constant known at this point");

    /* .sprintf follows C's rules on 32-bit values (decided; ca65 differs). */
    CHECK_ASM(".byte .sprintf(\"%3s|%-3s|%3c\", \"a\", \"b\", 'c')",
              "20 20 61 7c 62 20 20 7c 20 20 63");
    CHECK_ASM(".byte .sprintf(\"%x\", -1)", "66 66 66 66 66 66 66 66");
    CHECK_ASM(".byte .sprintf(\"%u\", -1)", "34 32 39 34 39 36 37 32 39 35");
    CHECK_ASM(".byte .sprintf(\"%#o|%#x|%+.2d|% d\", 0, 0, 3, -4)", "30 7c 30 7c 2b 30 33 7c 2d 34");
    CHECK_ASM(".byte .strlen(.sprintf(\"%.0d\", 0))", "00");
    CHECK_ASM(".byte .sprintf(\"%q\", 1)", "error: '.sprintf' has no conversion 'q'");
    CHECK_ASM(".byte .sprintf(\"%5\", 1)", "error: the format ends inside a conversion");
    CHECK_ASM(".byte .sprintf(\"%c\", 0)", "error: the character must be from 1 to 255, not 0");
    CHECK_ASM(".byte .sprintf(\"%d\")", "error: expected ',' and an argument, found ')'");
    CHECK_ASM(".byte .sprintf(\"%d\", 1, 2)", "error: expected ')', found ','");

    /* An error ends the line, with one message. */
    CHECK_ASM(".byte .left(1, .concat(1)), 5\nnop", "error: expected a string, found integer 1");
    CHECK_INT_EQ(errors, 1);

    /* In stored bodies they run where the body is used. */
    CHECK_ASM("n .set 1\n.define S .string(0+n)\nn .set 2\n.byte S", "32");
    CHECK_ASM(".macro m\n.byte .string(0+n)\n.endmacro\nn .set 3\nm", "33");
    CHECK_ASM(".repeat 2, i\n.byte .string(i)\n.endrep", "30 31");
    /* Not in a branch that isn't assembled; but in an .elseif being decided. */
    CHECK_ASM(".if 0\n.byte .concat(1)\n.endif\nnop", "12");
    CHECK_ASM(".if 0\n.elseif .xmatch(.left(1, b c), b)\nnop\n.endif", "12");
    CHECK_ASM(".if 1\nnop\n.elseif .concat(1)\n.endif", "12");
    /* A define's arguments are passed unrun; braces keep a comma in one. */
    CHECK_ASM(".define SUM(p, q) p+q\n.byte SUM {.left(1, 2 3)}, 4", "06");
}

static void test_token_tests(void)
{
    CHECK_ASM(".byte .tcount(), .tcount(b c), .tcount({1, 2}), .tcount({})", "00 02 03 00");
    CHECK_ASM(".byte .match(1 2, 3 4), .match(b, \"s\"), .xmatch(b 2, b 2), .xmatch(b, B)",
              "01 00 01 00");
    /* Operators by kind, directives by name, with ca65's aliases. */
    CHECK_ASM(".byte .xmatch(.and, &&), .match(+, -), .match(.byte, .res), .xmatch(.byt, .BYTE)",
              "01 00 00 01");
    CHECK_ASM(".byte .match({b, c}, {d, e}), .match(, ), .match(b, b c), .match(b c, b)",
              "01 01 00 00");
    CHECK_ASM(".byte .match(1 2)", "error: expected ',', found end of line");
    CHECK_ASM(".byte .strat(\"AB\", 1), .ismnem(LDA), .ismnemonic(foo)", "42 01 00");
    CHECK_ASM(".byte .strat(\"AB\", 2)",
              "error: the index 2 is outside the string, whose length is 2");
    CHECK_ASM(".byte .strat(\"AB\", n)", "error: the index must be a constant known at this point");
    /* .ismnemonic is for the current CPU. */
    CHECK_ASM(".byte .ismnemonic(ldq)\n.setcpu \"6309\"\n.byte .ismnemonic(ldq)", "00 01");
}

/*
 * Assemble `text` for a listing (listing expansions if `expansions`) and
 * describe the lines recorded: "line[+...]=text@addr" for each, then
 * "| " and the line of each statement.
 */
static char *listed_lines(const char *text, bool expansions)
{
    AsmOptions opt;
    asm_default_options(&opt);
    opt.listing = true;
    opt.list_expansions = expansions;
    Asm a;
    asm_init(&a, &opt);
    diag_set_sink(capture_sink, NULL);
    bool ok = asm_assemble(&a, "<test>", text, strlen(text));
    diag_set_sink(NULL, NULL);
    StrBuf sb = STRBUF_INIT;
    if (!ok)
        sb_append(&sb, "error ");
    for (size_t i = 0; i < a.list.nlines; i++) {
        const ListLine *l = &a.list.lines[i];
        sb_printf(&sb, "%lu", (unsigned long)l->pos.line);
        for (uint32_t j = 0; j < l->level; j++)
            sb_appendc(&sb, '+');
        sb_appendc(&sb, '=');
        sb_appendn(&sb, sb_cstr(&a.list.text) + l->text, l->len);
        sb_printf(&sb, "@%X%s ", (unsigned)l->addr, l->shown ? "" : "(off)");
    }
    sb_append(&sb, "|");
    for (size_t i = 0; i < a.nstmts; i++)
        sb_printf(&sb, " %lu", (unsigned long)a.stmts[i].line);
    asm_free(&a);
    return sb_detach(&sb);
}

static void test_scopes(void)
{
    /* A name not defined in the scope is found in the scopes around it,
       defined before or after. */
    CHECK_ASM("v = 1\n.proc pr\nlda #v\n.endproc", "86 01");
    CHECK_ASM(".proc pr\nlda #v\n.endproc\nv = 2", "86 02");
    CHECK_ASM(".proc pr\nlda v\n.endproc\nv = $12", "96 12");
    CHECK_ASM(".proc pr\nlda #v\nv = 3\n.endproc\nv = 2", "86 03");
    CHECK_ASM("v = 1\n.proc pr\nv = 2\nlda #v\nlda #::v\n.endproc\nlda #v", "86 02 86 01 86 01");
    /* One defined before is known at once (in ca65, only at the end). */
    CHECK_ASM("v = 1\n.proc pr\n.if v = 1\nnop\n.endif\n.res v, 0\n.endproc", "12 00");
    /* ... so defining it in the scope afterwards is an error, in that
       scope or one between. */
    CHECK_ASM("v = 1\n.proc pr\nlda #v\nv = 3\n.endproc",
              "error: 'v' can't be defined in this scope after a use of '::v' from a scope "
              "around it");
    CHECK_INT_EQ(first_error_pos.line, 4);
    CHECK_INT_EQ(last_note_pos.line, 3);
    CHECK_ASM("v = 1\n.scope m\n.scope i\nlda #v\n.endscope\nv = 2\n.endscope",
              "error: 'v' can't be defined in this scope after a use of '::v'");
    CHECK_ASM(".scope m\nv = 1\n.scope i\nlda #v\nv: nop\n.endscope\n.endscope",
              "error: 'v' can't be defined in this scope after a use of 'm::v'");
    CHECK_ASM("v = 1\n.scope s1\nlda #v\n.endscope\n.scope s2\nv = 2\nlda #v\n.endscope",
              "86 01 86 02");

    /* Names with scopes. */
    CHECK_ASM(".scope sc\nk = 5\n.endscope\nlda #sc::k", "86 05");
    CHECK_ASM(".proc pr\ninner: nop\n.endproc\njmp pr::inner\njmp pr", "12 0e 00 0e 00");
    CHECK_ASM(".scope sc\n.endscope\nlda #sc::k\nsc::k = 7", "86 07");
    CHECK_ASM(".scope o\n.scope i\nk = 4\n.endscope\n.endscope\nlda #o::i::k", "86 04");
    CHECK_ASM(".scope o\n.scope i\nk = 4\n.endscope\n.scope j\nlda #i::k\n.endscope\n.endscope",
              "86 04");
    CHECK_ASM(".scope sc\n::g = 6\n::h: nop\n.endscope\nlda #g\njmp h", "12 86 06 0e 00");
    CHECK_ASM("sc = 3\n.scope sc\n.endscope\nlda #sc", "86 03"); /* separate names */
    CHECK_ASM(".scope\nk = 1\n.endscope\nlda #k", "error: undefined symbol 'k'");
    CHECK_ASM("lda #nope::k", "error: there is no scope 'nope'");
    CHECK_ASM("lda #sc::k\n.scope sc\nk = 1\n.endscope", "error: there is no scope 'sc'");
    CHECK_ASM(".scope sc\n.endscope\nlda #sc::i::k", "error: there is no scope 'sc::i'");
    CHECK_ASM(".scope sc\n.endscope\nlda #::i::k", "error: there is no scope '::i'");
    CHECK_ASM(".scope sc\n.endscope\nlda #sc::k", "error: undefined symbol 'sc::k'");
    CHECK_ASM(".proc pr\nlda nope\n.endproc", "error: undefined symbol 'pr::nope'");
    CHECK_ASM("nope::k = 1", "error: there is no scope 'nope'");
    CHECK_ASM("sc::k nop", "error: expected ':', '=' or '.set' after the symbol name");

    /* Opening and closing. */
    CHECK_ASM(".scope sc\n.endscope\n.scope sc\n.endscope",
              "error: there is already a scope 'sc' here");
    CHECK_ASM(".scope sc\n.endscope\n.proc sc\n.endproc",
              "error: there is already a scope 'sc' here");
    CHECK_ASM(".proc pr\n.endproc\n.proc pr\n.endproc", "error: 'pr' is already defined");
    CHECK_ASM(".proc pr\n.endscope", "error: '.endscope' can't end a '.proc'");
    CHECK_ASM(".scope\n.endproc", "error: '.endproc' can't end a '.scope'");
    CHECK_ASM(".endproc", "error: '.endproc' without '.proc'");
    CHECK_ASM(".endscope", "error: '.endscope' without '.scope'");
    CHECK_ASM(".proc pr\nnop", "error: '.proc pr' has no '.endproc'");
    CHECK_ASM(".scope\nnop", "error: this '.scope' has no '.endscope'");
    CHECK_ASM(".proc", "error: expected name of the .proc");
    CHECK_ASM(".proc 1", "error: expected name of the .proc");

    /* .defined and .ifdef. */
    CHECK_ASM("v = 1\n.proc pr\n.byte .defined(v), .defined(pr::w), .defined(::v)\nw = 2\n"
              ".endproc\n.byte .defined(pr::w), .defined(w)",
              "01 00 01 01 00");
    CHECK_ASM(".scope sc\nk = 1\n.endscope\n.ifdef sc::k\nnop\n.endif\n.ifndef ::k\nnop\n.endif",
              "12 12");
    CHECK_ASM(".byte .defined(nope::k)", "error: there is no scope 'nope'");

    /* Cheap locals: .proc starts a new scope for them (its label), and
       closing any scope does (as in ca65); .scope doesn't. */
    CHECK_ASM("g:\n@c: nop\n.proc pr\nbra @c\n@c: nop\n.endproc", "12 20 00 12");
    CHECK_ASM("g:\n@c: nop\n.proc pr\n.endproc\nbra @c", "error: undefined symbol '@c'");
    CHECK_ASM("g:\n@c: nop\n.scope\nbra @c\n.endscope", "12 20 fd");
    CHECK_ASM("g:\n@c: nop\n.scope\n.endscope\nbra @c", "error: undefined symbol '@c'");
    /* Unnamed labels don't depend on scopes. */
    CHECK_ASM(": nop\n.proc pr\nbra :-\n.endproc", "12 20 fd");
}

static void test_sizeof(void)
{
    AsmOptions r;
    asm_default_options(&r);

    /* The bytes put into the segment the scope was opened in. */
    CHECK_ASM(".proc pr\nnop\nnop\n.endproc\nlda #.sizeof(pr)", "12 12 86 02");
    CHECK_ASM_OPT(".proc pr\nnop\nnop\n.endproc\nlda #.sizeof(pr)", &r, "12 12 86 02");
    CHECK_ASM(".proc pr\nnop\n.segment \"DATA\"\n.byte 1, 2\n.segment \"CODE\"\nnop\n"
              ".endproc\n.byte .sizeof(pr)",
              "12 12 02 | DATA: 01 02");
    CHECK_ASM(".scope sc\nnop\n.segment \"DATA\"\n.byte 1\n.endscope\n.byte .sizeof(sc)",
              "12 | DATA: 01 01");
    CHECK_ASM(".scope o\n.scope i\nnop\n.endscope\nnop\n.endscope\n"
              ".byte .sizeof(o), .sizeof(o::i)",
              "12 12 02 01");
    /* An empty scope's size is 0 (an error in ca65). */
    CHECK_ASM(".scope sc\n.endscope\n.byte .sizeof(sc)", "00");
    /* Known once the size of everything in it is: inside the scope, or
       before layout sizes a forward reference (an error in ca65). */
    CHECK_ASM(".proc pr\nlda #.sizeof(pr)\n.endproc", "86 02");
    CHECK_ASM_OPT(".proc pr\nlda fwd\nfwd: nop\n.endproc\n.byte .sizeof(pr)\n", &r,
                  "b6 .. .. 12 04");
    CHECK_ASM(".proc pr\nlda fwd\n.endproc\n.byte .sizeof(pr)\nfwd = $1234", "b6 12 34 03");
    CHECK_ASM(".proc pr\nnop\n.endproc\n.if .sizeof(pr) = 1\nnop\n.endif", "12 12");
    CHECK_ASM(".proc pr\nlda fwd\n.endproc\n.if .sizeof(pr) = 3\n.endif\nfwd = 1",
              "error: must be a constant known at this point");

    CHECK_ASM(".byte .sizeof(nope)",
              "error: there is no symbol or scope 'nope' to take the size of");
    CHECK_ASM("v = 1\n.byte .sizeof(v)",
              "error: 'v' has no size: only labels, structure members and scopes have one");
    CHECK_ASM(".byte .sizeof(1)", "error: expected symbol name, found integer 1");
    CHECK_ASM(".sizeof(x)", "error: unknown or unsupported directive '.sizeof'");
}

static void test_structs(void)
{
    AsmOptions r;
    asm_default_options(&r);
    const char *pt = ".struct pt\nxx .word\nyy .byte\n.union\nu1 .byte\nu2 .dword\n.endunion\n"
                     "arr .byte 3\n.endstruct\n";
    char text[512];

    /* Offsets and sizes (as in ca65; tests/ca65/structs.s compares more). */
    snprintf(text, sizeof text, "%s.byte pt::xx, pt::yy, pt::u1, pt::u2, pt::arr, .sizeof(pt)",
             pt);
    CHECK_ASM(text, "00 02 03 03 07 0a");
    snprintf(text, sizeof text, "%s.byte .sizeof(pt::xx), .sizeof(pt::u2), .sizeof(pt::arr)",
             pt);
    CHECK_ASM(text, "02 04 03");
    /* As operands: members are constants, so offsets can be indexed (5-bit). */
    snprintf(text, sizeof text, "%sldx #$1000\nlda pt::yy,x\nldd pt::arr+1,x", pt);
    CHECK_ASM(text, "8e 10 00 a6 02 ec 08");
    CHECK_ASM(".union un\nb1 .byte\nw1 .word\n.endunion\n.byte un::b1, un::w1, .sizeof(un)",
              "00 00 02");
    /* Anonymous ones nested continue the offsets; named ones start at 0. */
    CHECK_ASM(".struct o\nh .byte\n.struct\nx1 .byte\n.endstruct\n.struct n\nn1 .byte\n"
              "n2 .byte\n.endstruct\nt .byte\n.endstruct\n"
              ".byte o::x1, o::n::n2, o::t, .sizeof(o), .sizeof(o::n)",
              "01 01 04 05 02");
    /* A member naming a nested structure has its size. */
    CHECK_ASM(".struct o\nh .byte\nm .union\nm1 .byte\nm2 .word\n.endunion\n.endstruct\n"
              ".byte o::m, o::m1, o::m2, .sizeof(o::m)",
              "01 01 01 02");
    /* .org moves the next member, without changing the size (as ca65). */
    CHECK_ASM(".struct st\na1 .byte\n.org 10\na2 .byte\n.endstruct\n.byte st::a2, .sizeof(st)",
              "0a 02");
    CHECK_ASM(".struct in\ni1 .byte\ni2 .word\n.endstruct\n.struct st\nt .tag in 2\n"
              "r .res 4\nd .dbyt\n.endstruct\n.byte st::r, st::d, .sizeof(st), .sizeof(st::t)",
              "06 0a 0c 06");
    /* An anonymous structure defines its members in the current scope. */
    CHECK_ASM(".struct\nm1 .byte\nm2 .word\n.endstruct\n.byte m1, m2", "00 01");
    /* Inside a scope; the scope's own size doesn't count them. */
    CHECK_ASM(".proc pr\n.struct st\ns1 .byte\ns2 .byte\n.endstruct\nlda #st::s2\n.endproc\n"
              ".byte pr::st::s2, .sizeof(pr)",
              "86 01 01 02");
    /* Conditionals and macros work inside. */
    CHECK_ASM(".struct st\na1 .byte\n.if 0\na2 .word\n.endif\na3 .byte\n.endstruct\n"
              ".byte st::a3, .sizeof(st)",
              "01 02");
    CHECK_ASM(".macro two nm\nnm .word\n.endmacro\n.struct st\na1 .byte\ntwo a2\na3 .byte\n"
              ".endstruct\n.byte st::a2, st::a3, .sizeof(st)",
              "01 03 04");
    /* Directives' names in any case, as elsewhere. */
    CHECK_ASM(".STRUCT st\nm .BYTE 2\n.ENDSTRUCT\n.byte .sizeof(st)", "02");

    /* Enums. */
    CHECK_ASM(".enum col\nred\ngreen = 5\nblue\n.endenum\n.byte col::red, col::green, col::blue",
              "00 05 06");
    CHECK_ASM(".enum\ne0\ne1 = e0 + 10\ne2\n.endenum\n.byte e0, e1, e2", "00 0a 0b");
    /* A value can be any expression, such as an address the linker knows. */
    CHECK_ASM_OPT(".enum\ne0 = lbl\ne1\n.endenum\nlbl: ldx #e1", &r, "8e .. ..");
    CHECK_ASM(".enum\ne0 = fwd\ne1\n.endenum\nlda #e1\nfwd = 3", "86 04");

    /* .tag: uninitialized space; the label's size is the space. */
    snprintf(text, sizeof text, "%sp1: .tag pt\np2: .tag pt, 2\n.byte .sizeof(p1), .sizeof(p2)",
             pt);
    CHECK_ASM(text, "-- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- -- "
                    "-- -- -- -- -- -- 0a 14");
    snprintf(text, sizeof text, "%s.segment \"DATA\"\np1: .tag pt\n.segment \"CODE\"\n"
             "ldd p1+pt::arr", pt);
    CHECK_ASM_OPT(text, &r, "fc .. .. | DATA: -- -- -- -- -- -- -- -- -- --");

    /* Cheap-local scopes: a member, or a named structure's end, starts one. */
    CHECK_ASM("g: nop\n@l: nop\n.enum\n.endenum\n.struct\n.endstruct\nbra @l", "12 12 20 fd");
    CHECK_ASM("g: nop\n@l: nop\n.struct st\n.endstruct\nbra @l", "error: undefined symbol '@l'");
    CHECK_ASM("g: nop\n@l: nop\n.enum\nq\n.endenum\nbra @l", "error: undefined symbol '@l'");

    /* Errors. */
    CHECK_ASM(".struct st\na1 .byte\n", "error: '.struct st' has no '.endstruct'");
    CHECK_ASM(".enum\na1\n", "error: this '.enum' has no '.endenum'");
    CHECK_ASM(".struct st\na1 .byte\n.endunion\nnop", "error: '.endunion' can't end a '.struct'");
    CHECK_ASM(".endstruct", "error: '.endstruct' without '.struct'");
    CHECK_ASM(".endenum", "error: '.endenum' without '.enum'");
    /* A name is a member's, even a mnemonic (as in ca65). */
    CHECK_ASM(".struct st\nlda #1\n.endstruct",
              "error: expected a storage directive (.byte, .word, .res, .tag, ...), found '#'");
    CHECK_ASM(".struct st\nm: .byte\n.endstruct", "error: expected a storage directive");
    CHECK_ASM(".struct st\n.out \"x\"\n.endstruct", "error: expected a storage directive");
    CHECK_ASM(".struct st\nm .endstruct", "error: '.endstruct' must be on a line of its own");
    CHECK_ASM(".struct st\nm .byte 0\n.endstruct", "error: the count must be at least 1, not 0");
    CHECK_ASM(".struct st\nm .byte n\n.endstruct\nn = 2",
              "error: the count must be a constant known at this point");
    CHECK_ASM(".struct st\nm .res\n.endstruct", "error: '.res' in a structure needs a size");
    CHECK_ASM(".struct st\nm .res $1000000\n.endstruct",
              "error: a member can't be larger than $FFFFFF bytes");
    CHECK_ASM(".struct st\nm .byte\nm .byte\n.endstruct", "error: 'st::m' is already defined");
    CHECK_ASM(".struct st\n.res .sizeof(st)\n.endstruct",
              "error: the count must be a constant known at this point");
    CHECK_ASM(".struct st\nm .byte\n.endstruct\n.scope st\n.endscope",
              "error: there is already a scope 'st' here");
    CHECK_ASM(".enum\n.byte\n.endenum", "error: expected the name of a member, found "
                                       "directive '.byte'");
    CHECK_ASM(".enum en\nred\n.endenum\n.tag en", "error: 'en' isn't a structure or union");
    CHECK_ASM(".enum en\nred\n.endenum\n.byte .sizeof(en)",
              "error: 'en' is an enum, which has no size");
    CHECK_ASM(".enum en\nred\n.endenum\n.byte .sizeof(en::red)",
              "error: 'en::red' has no size");
    CHECK_ASM(".tag nope", "error: there is no scope 'nope'");
    CHECK_ASM(".tag @x", "error: expected the name of a structure or union");
    CHECK_ASM(".struct st\nm .tag st\n.endstruct",
              "error: the size of 'st' isn't known before its end");
    CHECK_ASM(".struct st\nm .byte\n.endstruct\n.tag st, 0",
              "error: the count must be at least 1, not 0");
    CHECK_ASM(".struct st\nm .res $8000\n.endstruct\n.tag st, 3",
              "error: '.tag' can reserve at most 65536 bytes, not 98304");
}

static void test_label_sizes(void)
{
    AsmOptions r;
    asm_default_options(&r);

    /* A label's size is the bytes of its line, as in ca65. */
    CHECK_ASM("l1: lda #1\nl2: .byte 1, 2, 3\nl3:\nl4: .res 5, 0\n"
              ".byte .sizeof(l1), .sizeof(l2), .sizeof(l3), .sizeof(l4)",
              "86 01 01 02 03 00 00 00 00 00 02 03 00 05");
    CHECK_ASM("g: nop\n@lo: ldd #1\n.byte .sizeof(@lo)", "12 cc 00 01 03");
    CHECK_ASM(".scope sc\nin: ldx #1\n.endscope\n.byte .sizeof(sc::in)", "8e 00 01 03");
    CHECK_ASM("sc::in: ldx #1\n.scope sc\n.endscope\n.byte .sizeof(sc::in)",
              "error: there is no scope 'sc'");
    /* Sizes of instructions that layout decides. */
    CHECK_ASM("lb: lda fwd\nlc: bra fwd2\n.byte .sizeof(lb), .sizeof(lc)\n"
              "ld: .align 4\n.byte .sizeof(ld)\nfwd2: rts\nfwd = $1234",
              "b6 12 34 20 04 03 02 -- 01 39");
    CHECK_ASM_OPT("lb: lda fwd\n.byte .sizeof(lb)\nfwd: nop", &r, "b6 .. .. 03 12");
    /* None for a line that switches segments or regions, or calls a macro
       (whose lines come after it). */
    CHECK_ASM_OPT("l1: .segment \"DATA\"\n.byte 1\n.segment \"CODE\"\nl2: .org $1000\n"
                  "l3: .reloc\n.macro m\nnop\n.endmacro\nl4: m\n"
                  ".byte .sizeof(l1), .sizeof(l2), .sizeof(l3), .sizeof(l4)",
                  &r, "12 00 00 00 00 | DATA: 01");
    /* A .proc's label has the proc's size. */
    CHECK_ASM(".proc pr\nnop\nnop\n.endproc\n.byte .sizeof(::pr)", "12 12 02");

    CHECK_ASM("lb: .byte .sizeof(lb)", "error: the size of 'lb' isn't known until the end of its "
                                       "line");
    CHECK_ASM(".byte .sizeof(fw)\nfw: nop",
              "error: there is no symbol or scope 'fw' to take the size of");
    CHECK_ASM("lda fw\n.byte .sizeof(fw)\nfw: nop",
              "error: 'fw' isn't defined at this point, so its size isn't known");
    CHECK_ASM(".import im\n.byte .sizeof(im)", "error: 'im' has no size");
}

static void test_variables(void)
{
    AsmOptions r;
    asm_default_options(&r);

    /* Each use has the value at that point; one before the first .set has
       the first (as in ca65). */
    CHECK_ASM("v .set 1\nlda #v\nv .set v + 1\nlda #v\nV .SET 9", "86 01 86 02");
    CHECK_ASM("lda #v\nv .set 3\nv .set 4\nlda #v", "86 03 86 04");
    CHECK_ASM("lda v\nv .set $1234\nv .set 5", "b6 12 34");
    CHECK_ASM(".macro count\ncnt .set cnt + 1\n.endmacro\ncnt .set 0\ncount\ncount\n.byte cnt",
              "02");
    CHECK_ASM("v .set 1\n.byte .defined(v)\n.ifdef v\nnop\n.endif", "01 12");
    /* Cheap locals and names with scopes. */
    CHECK_ASM("g: nop\n@v .set 1\n.byte @v\n@v .set 2\n.byte @v", "12 01 02");
    CHECK_ASM(".scope sc\n.endscope\nsc::v .set 4\n.byte sc::v\nsc::v .set 5\n.byte sc::v",
              "04 05");
    CHECK_ASM("cnt .set 0\n.proc pr\n::cnt .set ::cnt + 1\n.byte ::cnt\n.endproc\n.byte cnt",
              "01 01");
    /* A use from a scope inside has the value .set gave last. */
    CHECK_ASM("v .set 1\n.proc pr\nlda #v\n::v .set 2\nlda #v\n.endproc", "86 01 86 02");
    /* A new value starts a cheap-local scope, as any definition does. */
    CHECK_ASM("v .set 1\n@l: nop\nv .set 2\nbra @l", "error: undefined symbol '@l'");

    CHECK_ASM("v = 1\nv .set 2", "error: 'v' is defined, and not with .set, so .set can't "
                                 "change it");
    CHECK_ASM("v .set 1\nv = 2", "error: 'v' was defined with .set, so only .set can change it");
    CHECK_ASM("v .set 1\nv: nop", "error: 'v' was defined with .set, so only .set can change it");
    CHECK_ASM(".export v\nv .set 1", "error: 'v' is exported, so it can't be defined with .set");
    CHECK_ASM("v .set 1\n.export v", "error: 'v' was defined with .set, so it can't be exported");
    CHECK_ASM("v .set 1\n.global v",
              "error: 'v' was defined with .set, so it can't be declared global");
    CHECK_ASM(".import v\nv .set 1", "error: 'v' is imported, so it can't be defined here");
    CHECK_ASM_OPT("v .set lbl\nlbl: nop", &r,
                  "error: the value must be a constant known at this point");
    CHECK_ASM("v .set fwd\nfwd = 1", "error: the value must be a constant known at this point");
    /* As for any name (task 2's rule; ca65 would make a new pr::v here). */
    CHECK_ASM("v .set 1\n.proc pr\n.byte v\nv .set 2\n.endproc",
              "error: 'v' can't be defined in this scope after a use of '::v'");
    CHECK_ASM(".set 1", "error: unknown or unsupported directive '.set'");
}

static void test_referenced(void)
{
    /* Used in an expression, or exported (not .global or .import), so far. */
    CHECK_ASM(".byte .referenced(fn), .ref(nope)\n.export fn\n.byte .referenced(fn)\n"
              ".byte .referenced(f2)\n.global f2\n.import f3\n"
              ".byte .referenced(f2), .referenced(f3)\nfn: nop\nf2: nop",
              "00 00 01 00 00 00 12 12");
    CHECK_ASM(".byte .referenced(x1)\nlda x1\n.byte .referenced(x1)\nx1 = 1",
              "00 96 01 01");
    CHECK_ASM(".ifref x1\nnop\n.endif\n.ifnref x1\nswi\n.endif\nlda #x1\n"
              ".ifref x1\nnop\n.endif\n.ifnref x1\nswi\n.endif\nx1 = 1",
              "3f 86 01 12");
    /* Not by .defined, .ifdef, .sizeof, or a line not assembled. */
    CHECK_ASM("l1: nop\n.byte .defined(l1), .sizeof(l1)\n.ifdef l1\n.endif\n.if 0\nlda l1\n"
              ".endif\n.byte .referenced(l1)",
              "12 01 01 00");
    /* In .assert, and in its own line. */
    CHECK_ASM("l1: nop\n.assert l1 = 0, error\n.byte .referenced(l1)", "12 01");
    CHECK_ASM("g: nop\n@lc: .byte @lc, .referenced(@lc)", "12 01 01");
    CHECK_ASM(".scope sc\nin = 1\n.endscope\n.byte .referenced(sc::in), sc::in, "
              ".referenced(sc::in)",
              "00 01 01");
    /* A variable stays referenced when .set changes it. */
    CHECK_ASM("v .set 1\n.byte v\nv .set 2\n.byte .referenced(v)", "01 01");
    /* A use in a scope of a name defined around it references that one
       (task 2's lookup; ca65 references an undefined pr::outer instead). */
    CHECK_ASM("outer = 1\n.proc pr\nlda #outer\n.endproc\n.byte .referenced(outer)",
              "86 01 01");
    /* Not yet defined: the use is pr::later's until the end, as in ca65. */
    CHECK_ASM(".proc pr\nlda #later\n.endproc\n.byte .referenced(later)\nlater = 1",
              "86 01 00");

    /* .referto (.refto) counts as a use. */
    CHECK_ASM(".referto later\n.ifref later\nnop\n.endif\n.refto ::l2\n"
              ".byte .referenced(l2)\nlater = 1\nl2 = 2",
              "12 01");
    CHECK_ASM(".referto never", "error: undefined symbol 'never'");
    CHECK_ASM(".referto :+\n:", "error: expected symbol name, found ':'");
    CHECK_ASM(".ifref 1\n.endif", "error: expected symbol name, found integer 1");
}

static void test_segment_stacks(void)
{
    AsmOptions r;
    asm_default_options(&r);

    /* Shortcuts for .segment. */
    CHECK_ASM_OPT(".rodata\n.byte 1\n.data\n.byte 2\n.bss\n.res 1\n.code\nnop", &r,
                  "12 | RODATA: 01 | DATA: 02 | BSS: --");
    CHECK_ASM_OPT(".segment \"BSS\": direct\nv: .res 1\n.code\nlda v\n.bss\nw: .res 1", &r,
                  "96 .. | BSS: -- --");
    CHECK_ASM_OPT(".segment \"BSS\": direct\n.code\n.segment \"BSS\": absolute", &r,
                  "error: segment 'BSS' is direct, so it can't be absolute");

    /* .pushseg and .popseg, each segment keeping its .org region. */
    CHECK_ASM_OPT("nop\n.pushseg\n.data\n.byte 1\n.pushseg\n.rodata\n.byte 2\n.popseg\n"
                  ".byte 3\n.popseg\nswi",
                  &r, "12 3f | DATA: 01 03 | RODATA: 02");
    CHECK_ASM_OPT(".data\n.org $2000\n.pushseg\n.code\nnop\n.popseg\nl1: lda #.hibyte(l1)",
                  &r, "12 | DATA: 86 20");
    CHECK_ASM(".popseg", "error: '.popseg' without '.pushseg'");
    CHECK_ASM(".pushseg\n.pushseg\n.pushseg\n.pushseg\n.pushseg\n.pushseg\n.pushseg\n.pushseg\n"
              ".pushseg\n.pushseg\n.pushseg\n.pushseg\n.pushseg\n.pushseg\n.pushseg\n.pushseg\n"
              ".pushseg",
              "error: '.pushseg' can save at most 16 segments");
    CHECK_ASM(".pushseg\nnop\n.pushseg", "12");
    CHECK_INT_EQ(warnings, 1);
    CHECK_STR_EQ(first_warning, "this '.pushseg' has no '.popseg'");

    /* .pushcpu and .popcpu. */
    CHECK_ASM(".pushcpu\n.setcpu \"6309\"\nldq #1\n.popcpu\nnop",
              "cd 00 00 00 01 12");
    CHECK_ASM(".pushcpu\n.setcpu \"6309\"\n.popcpu\nldq #1",
              "error: 'ldq' is a 6309 instruction");
    CHECK_ASM(".setcpu \"6309\"\n.pushcpu\n.setcpu \"6809\"\n.popcpu\nldq #1",
              "cd 00 00 00 01");
    CHECK_ASM(".popcpu", "error: '.popcpu' without '.pushcpu'");
    CHECK_ASM(".pushcpu\n.pushcpu\n.pushcpu\n.pushcpu\n.pushcpu\n.pushcpu\n.pushcpu\n.pushcpu\n"
              ".pushcpu",
              "error: '.pushcpu' can save at most 8 CPUs");
    CHECK_ASM(".pushcpu\nnop", "12");
    CHECK_INT_EQ(warnings, 1);
    CHECK_STR_EQ(first_warning, "this '.pushcpu' has no '.popcpu'");
}

static void test_scoped_symbols(void)
{
    AsmOptions r;
    asm_default_options(&r);

    /* Exports are by name alone; an export in a scope of a name it doesn't
       define exports the one around it (as ca65). */
    CHECK_ASM_OPT(".proc pr\n.export e\ne: nop\n.endproc", &r, "12");
    CHECK_ASM_OPT(".scope sc\n.export e\n.endscope\ne: nop", &r, "12");
    CHECK_ASM_OPT("e: nop\n.scope sc\n.export e\n.endscope", &r, "12");
    CHECK_ASM_OPT(".export e\n.proc pr\ne: nop\n.endproc", &r,
                  "error: exported symbol 'e' is never defined");
    CHECK_ASM_OPT(".scope s1\n.export e\ne: nop\n.endscope\n.scope s2\n.export e\ne: nop\n"
                  ".endscope",
                  &r, "error: 's2::e' can't be exported: 's1::e' is exported under the same "
                      "name, 'e'");
    CHECK_ASM_OPT(".export e\ne: nop\n.scope sc\n.import e\njsr e\n.endscope", &r,
                  "error: 'sc::e' can't be imported: 'e' is exported under the same name, 'e'");
    CHECK_ASM_OPT(".import f\n.scope sc\n.export f\n.endscope", &r,
                  "error: 'f' is imported, so it can't be exported");

    /* Imports are in the scope; the same name in two is one import. */
    CHECK_ASM_OPT(".proc pr\n.import f\njsr f\n.endproc\n.scope sc\n.import f\njsr f\n.endscope",
                  &r, "bd .. .. bd .. ..");
    CHECK_ASM_OPT(".proc pr\n.import f\n.endproc\njsr f", &r, "error: undefined symbol 'f'");
    CHECK_ASM_OPT(".import f\n.proc pr\njsr f\n.import f\n.endproc", &r,
                  "error: 'f' can't be imported in this scope after a use of '::f'");
    CHECK_ASM_OPT(".import f\n.proc pr\njsr f\n.endproc", &r, "bd .. ..");

    /* A direct symbol from a scope is used with direct addressing. */
    CHECK_ASM_OPT(".importdp zp\n.proc pr\nlda zp\n.endproc", &r, "96 ..");
    CHECK_ASM(".scope dpv\nv = $12\n.endscope\nlda dpv::v", "96 12");
}

static void test_text_directives(void)
{
    /* The character map. */
    CHECK_ASM(".charmap 'a', 'A'\n.byte \"ab\", 'a', .strat(\"ba\", 1)\n.literal \"ab\", 'a'",
              "41 62 41 41 61 62 41");
    CHECK_ASM(".charmap $61, 1\n.asciiz \"a\"\n.dbyt 'a'\nlda #'a'\n.if 'a' = 1\nnop\n.endif",
              "01 00 00 01 86 01 12");
    CHECK_ASM(".charmap 256, 1", "error: the character 256 isn't from 0 to 255");
    CHECK_ASM(".charmap 1, -1", "error: the code -1 isn't from 0 to 255");
    CHECK_ASM(".charmap 1", "error: expected ',', found end of line");
    CHECK_ASM(".charmap n, 1", "error: the character must be a constant");
    CHECK_ASM(".pushcharmap\n.charmap 'a', 1\n.pushcharmap\n.charmap $61, 2\n.byte 'a'\n"
              ".popcharmap\n.byte 'a'\n.popcharmap\n.byte 'a'",
              "02 01 61");
    CHECK_ASM(".popcharmap", "error: '.popcharmap' without '.pushcharmap'");
    CHECK_ASM(".repeat 17\n.pushcharmap\n.endrep", "error: '.pushcharmap' can save at most 16 maps");
    CHECK_ASM(".pushcharmap\nnop", "12");
    CHECK_INT_EQ(warnings, 1);
    CHECK_STR_EQ(first_warning, "this '.pushcharmap' has no '.popcharmap'");

    /* How text is read changes from the next line. */
    CHECK_ASM(".localchar '?'\nl:\n?x: bra ?x\n.localchar '@'\n@y: bra @y", "20 fe 20 fe");
    CHECK_ASM(".localchar '!'", "error: cheap locals can start only with '@' or '?'");
    CHECK_ASM(".localchar \"@\"", "error: expected character constant ('@' or '?')");
    CHECK_ASM(".case -\nLda #Lo\nlo = 1\n.case on\nLo = 2\nlda #Lo", "86 01 86 02");
    CHECK_ASM(".case\nLo = 2\nlda #lo", "error: undefined symbol 'lo'");
    CHECK_ASM(".case maybe", "error: expected '+', '-', 'on' or 'off', found identifier 'maybe'");
    CHECK_ASM(".linecont\n.byte 1, \\\n 2\n.linecont off\n.byte 3", "01 02 03");
    /* In .byte, a string is a string first, as in ca65. */
    CHECK_ASM(".feature loose_char_term\nlda #\"a\"\n.byte \"bc\"\n.dbyt \"d\" + 1",
              "86 61 62 63 00 65");
    CHECK_ASM("lda #\"a\"", "error: a string can't be used as a number here");
    CHECK_ASM(".feature c_comments, string_escapes, underline_in_numbers\n"
              ".byte /* \"\\x */ \"\\x41\", 1_0", "41 0a");
    CHECK_ASM(".feature addrsize\nnop", "12");
    CHECK_STR_EQ(first_warning, "the feature addrsize does nothing: '.addrsize' always works");
    CHECK_ASM(".feature org_per_seg -", "error: org_per_seg can't be turned off");

    /* -i (--ignore-case), and .ident with it and with .localchar. */
    AsmOptions o = defaults();
    o.scan.ignore_case = true;
    CHECK_ASM_OPT("lo = 1\n.byte LO, .ident(\"lo\"), .strlen(.string(lo)), .strat(.string(lo), 0)",
                  &o, "01 01 02 4c");
    CHECK_ASM(".localchar '?'\nl:\n.ident(\"?b\") = 2\n.byte ?b", "02");
    CHECK_ASM("l:\n.localchar '?'\n.ident(\"@b\") = 2",
              "error: \"@b\" isn't a name, so '.ident' can't make one of it");
}

static void test_small_directives(void)
{
    /* .fatal: an error, after which nothing is read or checked. */
    CHECK_ASM("nop\n.fatal \"stop here\"\n.byte 1\n.error \"no\"\n.proc p", "error: stop here");
    CHECK_INT_EQ(errors, 1);
    CHECK_ASM(".fatal 1\nnop", "error: expected message (a string), found integer 1");
    CHECK_ASM(".if 0\n.fatal \"no\"\n.endif\nnop", "12");

    /* .end: nothing after it is read, in a macro or `.repeat` it is in too. */
    CHECK_ASM(".byte 1\n.end\n.byte 2\nnot an instruction", "01");
    CHECK_ASM(".byte 1\n.end start, 2 /* (\n(", "01");
    CHECK_ASM(".macro m\n.byte 7\n.end\n.byte 8\n.endmacro\n.repeat 3, i\n.byte i\nm\n"
              ".endrep\n.byte 9", "00 07");
    CHECK_ASM(".if 1\n.end\n.endif", "error: '.if' has no '.endif' in this file");
    CHECK_ASM(".proc p\n.end\n.endproc", "error: '.proc p' has no '.endproc'");
    CHECK_ASM("lab: .end\nlab: nop", "");

    /* .version is ca69's (major * $100 + minor), and .time the time. */
    char version[16];
    snprintf(version, sizeof version, "%02x %02x", CA69_VERSION_MAJOR, CA69_VERSION_MINOR);
    CHECK_ASM(".dbyt .version", version);
    CHECK_ASM(".byte .time > 1700000000, .time - .time", "01 00");
    CHECK_ASM(".word .version()", "error: expected end of line, found '('");

    /* .addrsize: 1 for direct, 2 for absolute, 0 (and a warning) if not known yet. */
    AsmOptions r;
    asm_default_options(&r);
    CHECK_ASM_OPT(".importdp v\n.import w, z: direct\n.segment \"DP\": direct\nd: .res 1\n"
                  ".code\nl: nop\nk = v + 1\n.byte .addrsize(v), .addrsize(w), .addrsize(z), "
                  ".addrsize(d), .addrsize(l), .addrsize(k)", &r,
                  "12 01 02 01 01 02 01 | DP: --");
    CHECK_ASM("lab: .byte .addrsize(lab), k1, .addrsize(k1)\nk3 = k4\n.byte .addrsize(k3)\n"
              "k1 = $ff\nk4 = 1",
              "01 ff 00 00");
    CHECK_INT_EQ(warnings, 2);
    CHECK_STR_EQ(first_warning, "the address size of 'k1' isn't known at this point, so it is 0");
    CHECK_ASM(".org $1000\nlab: .byte .addrsize(lab)\n.proc p\nq = 1\n.endproc\n"
              ".byte .addrsize(p::q), .addrsize(::p)", "02 01 02");
    CHECK_ASM(".byte .addrsize(nope)", "error: there is no symbol 'nope' to take the address size of");
    CHECK_ASM(".byte .addrsize(s::nope)", "error: there is no scope 's'");
    CHECK_ASM(".byte .addrsize(1)", "error: expected");
    CHECK_INT_EQ(errors, 1);

    /* .debuginfo (the object: test_objout) and .pagelength (the listing). */
    CHECK_ASM(".debuginfo\n.debuginfo +\n.debuginfo off\nnop", "12");
    CHECK_ASM(".debuginfo maybe", "error: expected '+', '-', 'on' or 'off', found identifier 'maybe'");
    CHECK_ASM(".pagelength 32\n.pagelen 127\n.pagelength unlimited\nnop", "12");
    CHECK_ASM(".pagelength 31", "error: the page length must be from 32 to 127 (or 'unlimited'), not 31");
    CHECK_ASM(".pagelength n", "error: the page length must be a constant known at this point");
}

static void test_listing_lines(void)
{
    /* Every line, with its text as written, whatever ends it. */
    char *s = listed_lines("\tnop\r\n\r\nlbl:\rfoo = 1\n\tclra", false);
    CHECK_STR_EQ(s, "1=\tnop@0 2=@1 3=lbl:@1 4=foo = 1@1 5=\tclra@1 | 0 4");
    free(s);
    /* An expansion's lines: in the call's line, or each listed with its own bytes. */
    const char *m = ".macro m\n\tnop\n\tclra\n.endmacro\n\tm\n\tnop\n";
    s = listed_lines(m, false);
    CHECK_STR_EQ(s, "1=.macro m@0 2=\tnop@0 3=\tclra@0 4=.endmacro@0 5=\tm@0 6=\tnop@2 | 4 4 5");
    free(s);
    s = listed_lines(m, true);
    CHECK_STR_EQ(s, "1=.macro m@0 2=\tnop@0 3=\tclra@0 4=.endmacro@0 5=\tm@0 2+=\tnop@0 "
                    "3+=\tclra@1 6=\tnop@2 | 5 6 7");
    free(s);
    /* .list: the line that turns the listing off is shown, and so is the one that turns it on. */
    s = listed_lines("\t.list off\n\tnop\n\t.list on\n\tnop\n", false);
    CHECK_STR_EQ(s, "1=\t.list off@0 2=\tnop@0(off) 3=\t.list on@1 4=\tnop@1 | 1 3");
    free(s);
    /* A `.repeat`'s bytes are listed on its line, as a macro call's. */
    s = listed_lines(".repeat 2\n\tnop\n.endrep\n\tclra\n", false);
    CHECK_STR_EQ(s, "1=.repeat 2@0 2=\tnop@0 3=.endrep@0 4=\tclra@2 | 0 0 3");
    free(s);
    /* Lines a comment or continuation takes are listed, with the statement on its first. */
    s = listed_lines(".feature c_comments\n.linecont\nnop /* a\nb\n*/\nnop \\\n\nclra", false);
    CHECK_STR_EQ(s, "1=.feature c_comments@0 2=.linecont@0 3=nop /* a@0 4=b@0 5=*/@0 6=nop \\@1 "
                    "7=@1 8=clra@2 | 2 5 7");
    free(s);
    s = listed_lines(".repeat 2\n\tnop\n.endrep\n\tclra\n", true);
    CHECK_STR_EQ(s, "1=.repeat 2@0 2=\tnop@0 3=.endrep@0 2+=\tnop@0 2+=\tnop@1 4=\tclra@2 | 3 4 5");
    free(s);
    /* ... and in a macro body, the call's line (as in ca65). */
    s = listed_lines(".macro m\n.list on\n.endmacro\n.list off\n\tm\n", false);
    CHECK_STR_EQ(s, "1=.macro m@0 2=.list on@0 3=.endmacro@0 4=.list off@0 5=\tm@0 |");
    free(s);
}

int main(void)
{
    diag_set_program("test_asm");
    RUN_TEST(test_inherent);
    RUN_TEST(test_immediate);
    RUN_TEST(test_direct_and_extended);
    RUN_TEST(test_size_prefixes);
    RUN_TEST(test_setdp);
    RUN_TEST(test_setdp_directive);
    RUN_TEST(test_byte_mode);
    RUN_TEST(test_labels_and_constants);
    RUN_TEST(test_forward_references);
    RUN_TEST(test_statements);
    RUN_TEST(test_indexed_forms);
    RUN_TEST(test_indexed_offset_sizes);
    RUN_TEST(test_pc_relative);
    RUN_TEST(test_indexed_errors);
    RUN_TEST(test_branches);
    RUN_TEST(test_register_lists);
    RUN_TEST(test_register_pairs);
    RUN_TEST(test_6309_instructions);
    RUN_TEST(test_6309_registers);
    RUN_TEST(test_6309_memory_and_bits);
    RUN_TEST(test_positions);
    RUN_TEST(test_statement_records);
    RUN_TEST(test_relaxation);
    RUN_TEST(test_address_overflow);
    RUN_TEST(test_operand_sizes);
    RUN_TEST(test_relocatable);
    RUN_TEST(test_segments);
    RUN_TEST(test_imports_and_exports);
    RUN_TEST(test_direct_symbols);
    RUN_TEST(test_data);
    RUN_TEST(test_reserve);
    RUN_TEST(test_align);
    RUN_TEST(test_org);
    RUN_TEST(test_cheap_locals);
    RUN_TEST(test_unnamed_labels);
    RUN_TEST(test_modes);
    RUN_TEST(test_conditionals);
    RUN_TEST(test_messages);
    RUN_TEST(test_assert);
    RUN_TEST(test_defines);
    RUN_TEST(test_macros);
    RUN_TEST(test_repeat);
    RUN_TEST(test_define);
    RUN_TEST(test_macro_names);
    RUN_TEST(test_token_functions);
    RUN_TEST(test_token_tests);
    RUN_TEST(test_text_directives);
    RUN_TEST(test_small_directives);
    RUN_TEST(test_listing_lines);
    RUN_TEST(test_scopes);
    RUN_TEST(test_sizeof);
    RUN_TEST(test_structs);
    RUN_TEST(test_label_sizes);
    RUN_TEST(test_variables);
    RUN_TEST(test_referenced);
    RUN_TEST(test_segment_stacks);
    RUN_TEST(test_scoped_symbols);
    free(first_error);
    free(first_warning);
    return test_finish();
}
