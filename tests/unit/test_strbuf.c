#include <stdlib.h>

#include "common/strbuf.h"
#include "test.h"

static void test_empty(void)
{
    StrBuf sb = STRBUF_INIT;
    CHECK_STR_EQ(sb_cstr(&sb), "");
    CHECK_INT_EQ(sb.len, 0);
    sb_free(&sb);
}

static void test_append(void)
{
    StrBuf sb = STRBUF_INIT;
    sb_append(&sb, "lda");
    sb_appendc(&sb, ' ');
    sb_appendn(&sb, "#$12xyz", 4);
    CHECK_STR_EQ(sb_cstr(&sb), "lda #$12");
    CHECK_INT_EQ(sb.len, 8);
    sb_clear(&sb);
    CHECK_STR_EQ(sb_cstr(&sb), "");
    sb_free(&sb);
}

static void test_printf_grows(void)
{
    StrBuf sb = STRBUF_INIT;
    for (int i = 0; i < 500; i++)
        sb_printf(&sb, "%04X", i);
    CHECK_INT_EQ(sb.len, 2000);
    CHECK(sb.data[0] == '0' && sb.data[1999] == '3');
    sb_free(&sb);
}

static void test_detach(void)
{
    StrBuf sb = STRBUF_INIT;
    sb_printf(&sb, "%s:%d", "file", 7);
    char *s = sb_detach(&sb);
    CHECK_STR_EQ(s, "file:7");
    CHECK_STR_EQ(sb_cstr(&sb), "");
    free(s);

    s = sb_detach(&sb);
    CHECK_STR_EQ(s, "");
    free(s);
}

int main(void)
{
    RUN_TEST(test_empty);
    RUN_TEST(test_append);
    RUN_TEST(test_printf_grows);
    RUN_TEST(test_detach);
    return test_finish();
}
