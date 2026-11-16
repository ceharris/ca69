/*
 * Tests for the assembler (asm, insn): statements, symbols, and the
 * encoding rules that golden files can't cover (ca69-only syntax, error
 * cases where lwasm is more lenient, forward references).
 */

#include <stdlib.h>
#include <string.h>

#include "ca69/asm.h"
#include "common/diag.h"
#include "common/mem.h"
#include "common/strbuf.h"
#include "test.h"

static unsigned errors;
static char *first_error;
static SrcPos first_error_pos;

static void capture_sink(const Diag *d, void *ctx)
{
    (void)ctx;
    if (d->severity < DIAG_ERROR)
        return;
    if (errors++ == 0) {
        first_error = xstrdup(d->message);
        first_error_pos = d->pos;
    }
}

/* Assemble `text` and return the code as "86 12 ...", or "error: <first message>". */
static char *assemble_opt(const char *text, const AsmOptions *opt)
{
    errors = 0;
    free(first_error);
    first_error = NULL;

    Asm a;
    asm_init(&a, opt);
    diag_set_sink(capture_sink, NULL);
    bool ok = asm_assemble(&a, "<test>", text, strlen(text));
    diag_set_sink(NULL, NULL);

    StrBuf sb = STRBUF_INIT;
    if (!ok || errors) {
        sb_printf(&sb, "error: %s", first_error ? first_error : "(no message)");
    } else {
        for (size_t i = 0; i < a.ncode; i++)
            sb_printf(&sb, i ? " %02x" : "%02x", a.code[i]);
    }
    asm_free(&a);
    return sb_detach(&sb);
}

static AsmOptions defaults(void)
{
    AsmOptions opt;
    asm_default_options(&opt);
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
    CHECK_ASM("lda dp::x", "error: scoped symbol names are not supported yet");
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
    /* An unforced forward reference uses extended addressing. */
    CHECK_ASM("lda later\nlater = $12", "b6 00 12");
    CHECK_ASM("lda <later\nlater = $12", "96 12");
    CHECK_ASM("lda #later\nlater = $12", "86 12");
    CHECK_ASM("lda #later\nlater = $123", "error: value 291 doesn't fit in 8 bits");
    CHECK_ASM_OPT("ldx #end\nnop\nend:", &opt, "8e 10 04 12");
    CHECK_ASM_OPT("ldx #size\nsize = end - start\nstart: nop\nnop\nend:", &opt,
                  "8e 00 02 12 12");
    CHECK_ASM("lda a\na = b + 1\nb = 2", "b6 00 03");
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
    CHECK_ASM(".byte 1", "error: directives are not supported yet ('.byte')");
    CHECK_ASM("@local: nop", "error: cheap local labels are not supported yet");
    CHECK_ASM(": nop", "error: unnamed labels are not supported yet");
    CHECK_ASM("lda #@x", "error: cheap local labels are not supported yet");
    CHECK_ASM("123", "error: expected instruction, found integer 123");
    /* Not yet supported operand kinds. */
    CHECK_ASM("lda ,x", "error: indexed addressing is not supported yet");
    CHECK_ASM("lda 1,x", "error: indexed addressing is not supported yet");
    CHECK_ASM("lda [$1234]", "error: indexed addressing is not supported yet");
    CHECK_ASM("bra *", "error: relative branching is not supported yet");
    CHECK_ASM("tfr a,b", "error: a register operand is not supported yet");
    /* Errors are reported once per line, and assembly continues. */
    CHECK_ASM("lda #1 2 3\nfoo", "error: expected end of line");
    CHECK_INT_EQ(errors, 2);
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
    a.pc = pc;
    asm_emit_opcode(&a, first);
    SrcPos pos = { 1, 1, 1 };
    diag_set_sink(capture_sink, NULL);
    asm_emit_operand(&a, size, expr_const(pos, value), &pos);
    diag_set_sink(NULL, NULL);
    StrBuf sb = STRBUF_INIT;
    if (errors) {
        sb_printf(&sb, "error: %s", first_error);
    } else {
        for (size_t i = 0; i < a.ncode; i++)
            sb_printf(&sb, i ? " %02x" : "%02x", a.code[i]);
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

static void test_address_overflow(void)
{
    AsmOptions opt = defaults();
    opt.org = 0xFFFE;
    CHECK_ASM_OPT("nop\nnop", &opt, "12 12");
    CHECK_ASM_OPT("nop\nnop\nnop", &opt, "error: code extends past address $FFFF");
}

int main(void)
{
    diag_set_program("test_asm");
    RUN_TEST(test_inherent);
    RUN_TEST(test_immediate);
    RUN_TEST(test_direct_and_extended);
    RUN_TEST(test_size_prefixes);
    RUN_TEST(test_setdp);
    RUN_TEST(test_byte_mode);
    RUN_TEST(test_labels_and_constants);
    RUN_TEST(test_forward_references);
    RUN_TEST(test_statements);
    RUN_TEST(test_positions);
    RUN_TEST(test_statement_records);
    RUN_TEST(test_address_overflow);
    RUN_TEST(test_operand_sizes);
    free(first_error);
    return test_finish();
}
