#include <stdlib.h>

#include "common/diag.h"
#include "common/mem.h"
#include "common/srcpos.h"
#include "test.h"

/* Captures the formatted text of the most recent diagnostic. */
typedef struct Capture {
    int calls;
    char *last;
} Capture;

static void capture_sink(const Diag *d, void *ctx)
{
    Capture *cap = ctx;
    StrBuf sb = STRBUF_INIT;
    diag_format(&sb, d);
    free(cap->last);
    cap->last = sb_detach(&sb);
    cap->calls++;
}

static Capture cap;

static void setup(void)
{
    free(cap.last);
    cap.last = NULL;
    cap.calls = 0;
    srcfile_reset();
    diag_reset();
    diag_set_program("ca69");
    diag_set_sink(capture_sink, &cap);
}

static void test_srcfile_table(void)
{
    setup();
    uint32_t a = srcfile_add("main.s");
    uint32_t b = srcfile_add("zp.inc");
    CHECK_INT_EQ(a, 1);
    CHECK_INT_EQ(b, 2);
    CHECK_INT_EQ(srcfile_add("main.s"), a);
    CHECK_STR_EQ(srcfile_name(b), "zp.inc");
    CHECK(srcfile_name(0) == NULL);
    CHECK(srcfile_name(3) == NULL);
    CHECK_INT_EQ(srcfile_count(), 2);
}

static void test_format_full_position(void)
{
    setup();
    SrcPos pos = { srcfile_add("main.s"), 12, 5 };
    diag_error(&pos, "undefined symbol '%s'", "foo");
    CHECK_STR_EQ(cap.last, "main.s:12:5: error: undefined symbol 'foo'");
}

static void test_format_partial_positions(void)
{
    setup();
    uint32_t f = srcfile_add("main.s");

    SrcPos no_col = { f, 7, 0 };
    diag_warning(&no_col, "w");
    CHECK_STR_EQ(cap.last, "main.s:7: warning: w");

    SrcPos no_line = { f, 0, 0 };
    diag_note(&no_line, "n");
    CHECK_STR_EQ(cap.last, "main.s: note: n");

    diag_error(NULL, "no input file");
    CHECK_STR_EQ(cap.last, "ca69: error: no input file");

    diag_set_program("ld69");
    SrcPos none = SRCPOS_NONE;
    diag_error(&none, "x");
    CHECK_STR_EQ(cap.last, "ld69: error: x");
}

static void test_counts(void)
{
    setup();
    diag_note(NULL, "n");
    diag_warning(NULL, "w1");
    diag_warning(NULL, "w2");
    diag_error(NULL, "e");
    CHECK_INT_EQ(cap.calls, 4);
    CHECK_INT_EQ(diag_warning_count(), 2);
    CHECK_INT_EQ(diag_error_count(), 1);
    diag_reset();
    CHECK_INT_EQ(diag_warning_count(), 0);
    CHECK_INT_EQ(diag_error_count(), 0);
}

int main(void)
{
    RUN_TEST(test_srcfile_table);
    RUN_TEST(test_format_full_position);
    RUN_TEST(test_format_partial_positions);
    RUN_TEST(test_counts);
    diag_set_sink(NULL, NULL);
    free(cap.last);
    return test_finish();
}
