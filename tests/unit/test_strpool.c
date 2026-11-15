#include <stdio.h>
#include <string.h>

#include "common/strpool.h"
#include "test.h"

static void test_empty_is_zero(void)
{
    StrPool pool;
    strpool_init(&pool);
    CHECK_INT_EQ(strpool_intern(&pool, ""), 0);
    CHECK_STR_EQ(strpool_str(&pool, 0), "");
    CHECK_INT_EQ(strpool_count(&pool), 1);
    strpool_free(&pool);
}

static void test_dedup(void)
{
    StrPool pool;
    strpool_init(&pool);
    StrId a = strpool_intern(&pool, "DPVARS");
    StrId b = strpool_intern(&pool, "CODE");
    StrId c = strpool_intern(&pool, "DPVARS");
    CHECK(a != b);
    CHECK_INT_EQ(a, c);
    CHECK_STR_EQ(strpool_str(&pool, b), "CODE");
    CHECK_INT_EQ(strpool_len(&pool, a), 6);
    strpool_free(&pool);
}

static void test_embedded_nul(void)
{
    StrPool pool;
    strpool_init(&pool);
    StrId a = strpool_intern_n(&pool, "ab\0cd", 5);
    StrId b = strpool_intern_n(&pool, "ab\0ce", 5);
    StrId c = strpool_intern(&pool, "ab");
    CHECK(a != b && a != c && b != c);
    CHECK_INT_EQ(strpool_len(&pool, a), 5);
    CHECK(memcmp(strpool_str(&pool, a), "ab\0cd", 6) == 0);
    strpool_free(&pool);
}

static void test_many(void)
{
    StrPool pool;
    strpool_init(&pool);
    char name[32];
    for (int i = 0; i < 5000; i++) {
        snprintf(name, sizeof name, "sym%d", i);
        CHECK_INT_EQ(strpool_intern(&pool, name), i + 1);
    }
    for (int i = 0; i < 5000; i++) {
        snprintf(name, sizeof name, "sym%d", i);
        CHECK_INT_EQ(strpool_intern(&pool, name), i + 1);
        CHECK_STR_EQ(strpool_str(&pool, (StrId)(i + 1)), name);
    }
    CHECK_INT_EQ(strpool_count(&pool), 5001);
    strpool_free(&pool);
}

int main(void)
{
    RUN_TEST(test_empty_is_zero);
    RUN_TEST(test_dedup);
    RUN_TEST(test_embedded_nul);
    RUN_TEST(test_many);
    return test_finish();
}
