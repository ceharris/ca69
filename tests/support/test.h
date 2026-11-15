#ifndef CA69_TEST_H
#define CA69_TEST_H

/*
 * Minimal unit-test support. Each test program is a separate executable
 * registered with ctest:
 *
 *     static void test_something(void) { CHECK(1 + 1 == 2); }
 *
 *     int main(void)
 *     {
 *         RUN_TEST(test_something);
 *         return test_finish();
 *     }
 */

#include <string.h>

#include "common/compiler.h"

void test_fail_(const char *file, int line, const char *fmt, ...) CA69_PRINTF(3, 4);
void test_run_(const char *name, void (*fn)(void));

/* Prints a summary; returns the process exit status. */
int test_finish(void);

#define RUN_TEST(fn) test_run_(#fn, fn)

#define CHECK(cond)                                               \
    do {                                                          \
        if (!(cond))                                              \
            test_fail_(__FILE__, __LINE__, "CHECK(%s)", #cond);   \
    } while (0)

#define CHECK_INT_EQ(actual, expected)                                         \
    do {                                                                       \
        long long a__ = (long long)(actual);                                   \
        long long e__ = (long long)(expected);                                 \
        if (a__ != e__)                                                        \
            test_fail_(__FILE__, __LINE__, "%s == %s: got %lld, expected %lld", \
                       #actual, #expected, a__, e__);                          \
    } while (0)

#define CHECK_STR_EQ(actual, expected)                                          \
    do {                                                                        \
        const char *a__ = (actual);                                             \
        const char *e__ = (expected);                                           \
        if (!a__ || !e__ || strcmp(a__, e__) != 0)                              \
            test_fail_(__FILE__, __LINE__, "%s == %s: got \"%s\", expected \"%s\"", \
                       #actual, #expected, a__ ? a__ : "(null)",                \
                       e__ ? e__ : "(null)");                                   \
    } while (0)

#endif
