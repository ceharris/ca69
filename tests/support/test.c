#include "test.h"

#include <stdarg.h>
#include <stdio.h>

static int tests_run;
static int tests_failed;
static int current_failed;

void test_fail_(const char *file, int line, const char *fmt, ...)
{
    va_list ap;
    fprintf(stderr, "%s:%d: ", file, line);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    current_failed = 1;
}

void test_run_(const char *name, void (*fn)(void))
{
    current_failed = 0;
    fn();
    tests_run++;
    if (current_failed)
        tests_failed++;
    printf("%s %s\n", current_failed ? "FAIL" : "ok  ", name);
}

int test_finish(void)
{
    printf("%d test(s), %d failed\n", tests_run, tests_failed);
    return tests_failed ? 1 : 0;
}
