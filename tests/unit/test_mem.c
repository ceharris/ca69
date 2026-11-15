#include <stdlib.h>

#include "common/mem.h"
#include "test.h"

static void test_xstrndup(void)
{
    char *s = xstrndup("abcdef", 3);
    CHECK_STR_EQ(s, "abc");
    free(s);

    s = xstrndup("ab", 10);
    CHECK_STR_EQ(s, "ab");
    free(s);
}

static void test_xgrow(void)
{
    int *arr = NULL;
    size_t cap = 0;
    size_t count = 0;
    for (int i = 0; i < 1000; i++) {
        arr = xgrow(arr, &cap, count + 1, sizeof *arr);
        arr[count++] = i;
    }
    CHECK(cap >= 1000);
    long long sum = 0;
    for (size_t i = 0; i < count; i++)
        sum += arr[i];
    CHECK_INT_EQ(sum, 999LL * 1000 / 2);
    free(arr);
}

int main(void)
{
    RUN_TEST(test_xstrndup);
    RUN_TEST(test_xgrow);
    return test_finish();
}
