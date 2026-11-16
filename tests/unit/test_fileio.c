/* Tests for reading and writing whole files (common/fileio). */

#include <stdio.h>
#include <string.h>

#include "common/diag.h"
#include "common/fileio.h"
#include "common/strbuf.h"
#include "test.h"

static unsigned errors;

static void count_sink(const Diag *d, void *ctx)
{
    (void)ctx;
    if (d->severity >= DIAG_ERROR)
        errors++;
}

static void test_write_and_read(void)
{
    static const unsigned char data[] = { 'a', '\0', '\n', '\r', 0xFF };
    CHECK(write_file("test_fileio.tmp", data, sizeof data));
    StrBuf in = STRBUF_INIT;
    CHECK(read_file("test_fileio.tmp", &in));
    CHECK_INT_EQ(in.len, sizeof data);
    CHECK(memcmp(sb_cstr(&in), data, sizeof data) == 0);

    /* Writing replaces the contents; an empty file is fine. */
    CHECK(write_file("test_fileio.tmp", NULL, 0));
    sb_clear(&in);
    CHECK(read_file("test_fileio.tmp", &in));
    CHECK_INT_EQ(in.len, 0);
    sb_free(&in);
    remove("test_fileio.tmp");
}

static void test_errors(void)
{
    errors = 0;
    diag_set_sink(count_sink, NULL);
    StrBuf in = STRBUF_INIT;
    CHECK(!read_file("no-such-dir/no-such-file", &in));
    CHECK(!write_file("no-such-dir/no-such-file", "x", 1));
    diag_set_sink(NULL, NULL);
    CHECK_INT_EQ(errors, 2);
    sb_free(&in);
}

int main(void)
{
    RUN_TEST(test_write_and_read);
    RUN_TEST(test_errors);
    return test_finish();
}
