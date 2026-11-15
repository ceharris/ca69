/*
 * Tests for the golden-file reader, then validation of every golden file
 * passed on the command line: each must parse cleanly and have an
 * expectation recorded for every test line.
 */

#include <stdio.h>
#include <stdlib.h>

#include "common/diag.h"
#include "golden.h"
#include "test.h"

static unsigned quiet_errors;

static void quiet_sink(const Diag *d, void *ctx)
{
    (void)ctx;
    if (d->severity >= DIAG_ERROR)
        quiet_errors++;
}

/* Parse text expecting it to be rejected, without printing diagnostics. */
static bool parse_fails(const char *text)
{
    GoldenFile gf;
    golden_init(&gf);
    quiet_errors = 0;
    diag_set_sink(quiet_sink, NULL);
    bool ok = golden_parse(&gf, "<inline>", text);
    diag_set_sink(NULL, NULL);
    golden_free(&gf);
    return !ok && quiet_errors > 0;
}

static void test_basic_entries(void)
{
    GoldenFile gf;
    golden_init(&gf);
    bool ok = golden_parse(&gf, "<inline>",
                           "# comment\n"
                           "\n"
                           "lda #$12    => 86 12\n"
                           "  lda [,x+] => error\n"
                           "bra *\n"
                           "ldd [$10,y] =! a6 b8 10  # reason here\n");
    CHECK(ok);
    CHECK_INT_EQ(gf.count, 4);

    GoldenEntry *e = &gf.entries[0];
    CHECK_STR_EQ(e->insn, "lda #$12");
    CHECK_INT_EQ(e->kind, GOLDEN_EXPECT);
    CHECK_INT_EQ(e->nbytes, 2);
    CHECK_INT_EQ(e->bytes[0], 0x86);
    CHECK_INT_EQ(e->bytes[1], 0x12);
    CHECK_INT_EQ(e->pos.line, 3);
    CHECK_INT_EQ(e->cpu, GOLDEN_CPU_6809);
    CHECK_INT_EQ(e->org, 0x1000);
    CHECK_INT_EQ(e->setdp, -1);
    CHECK(e->comment == NULL);

    e = &gf.entries[1];
    CHECK_STR_EQ(e->insn, "lda [,x+]");
    CHECK(e->error);
    CHECK_INT_EQ(e->nbytes, 0);

    e = &gf.entries[2];
    CHECK_STR_EQ(e->insn, "bra *");
    CHECK_INT_EQ(e->kind, GOLDEN_PENDING);

    e = &gf.entries[3];
    CHECK_INT_EQ(e->kind, GOLDEN_OVERRIDE);
    CHECK_INT_EQ(e->nbytes, 3);
    CHECK_STR_EQ(e->comment, "reason here");

    golden_free(&gf);
}

static void test_directives(void)
{
    GoldenFile gf;
    golden_init(&gf);
    bool ok = golden_parse(&gf, "<inline>",
                           "@cpu 6309\n"
                           "@org $2000\n"
                           "@setdp $20\n"
                           "@equ dpvar $2012\n"
                           "lda dpvar => 96 12\n"
                           "@setdp none\n"
                           "@equ other 16\n"
                           "lda other => 96 10\n");
    CHECK(ok);
    CHECK_INT_EQ(gf.count, 2);
    CHECK_INT_EQ(gf.nequs, 2);
    CHECK_STR_EQ(gf.equs[0].name, "dpvar");
    CHECK_STR_EQ(gf.equs[0].value, "$2012");

    GoldenEntry *e = &gf.entries[0];
    CHECK_INT_EQ(e->cpu, GOLDEN_CPU_6309);
    CHECK_INT_EQ(e->org, 0x2000);
    CHECK_INT_EQ(e->setdp, 0x20);
    CHECK_INT_EQ(e->nequ, 1);

    e = &gf.entries[1];
    CHECK_INT_EQ(e->setdp, -1);
    CHECK_INT_EQ(e->nequ, 2);

    golden_free(&gf);
}

static void test_rejects_malformed(void)
{
    CHECK(parse_fails("lda #1 => 8\n"));
    CHECK(parse_fails("lda #1 => 86 zz\n"));
    CHECK(parse_fails("lda #1 =>\n"));
    CHECK(parse_fails("=> 86 01\n"));
    CHECK(parse_fails("lda #1 =! 86 01\n"));
    CHECK(parse_fails("@cpu 6502\n"));
    CHECK(parse_fails("@org $10000\n"));
    CHECK(parse_fails("@setdp $100\n"));
    CHECK(parse_fails("@bogus 1\n"));
    CHECK(parse_fails("@equ name\n"));
}

static int check_golden_files(int nfiles, char **paths)
{
    int bad = 0;
    for (int i = 0; i < nfiles; i++) {
        GoldenFile gf;
        golden_init(&gf);
        unsigned before = diag_error_count();
        golden_load(&gf, paths[i]);
        for (size_t j = 0; j < gf.count; j++) {
            if (gf.entries[j].kind == GOLDEN_PENDING)
                diag_error(&gf.entries[j].pos,
                           "no expectation recorded (run tools/golden.py update)");
        }
        if (gf.count == 0)
            diag_error(NULL, "'%s' contains no test lines", paths[i]);
        bool ok = diag_error_count() == before;
        printf("%s golden file %s (%zu entries)\n", ok ? "ok  " : "FAIL", paths[i], gf.count);
        if (!ok)
            bad++;
        golden_free(&gf);
    }
    return bad;
}

int main(int argc, char **argv)
{
    diag_set_program("test_golden");
    RUN_TEST(test_basic_entries);
    RUN_TEST(test_directives);
    RUN_TEST(test_rejects_malformed);
    int status = test_finish();

    if (argc < 2) {
        fprintf(stderr, "no golden files given\n");
        return 1;
    }
    if (check_golden_files(argc - 1, argv + 1) > 0)
        status = 1;
    return status;
}
