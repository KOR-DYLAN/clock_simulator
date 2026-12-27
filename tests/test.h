/* SPDX-License-Identifier: BSD-3-Clause */
/* Checks for the regression tests. A failed check is printed and the test goes on. */

#ifndef TEST_H
#define TEST_H

#include <stdint.h>
#include <stdio.h>

static int test_failures;

#define CHECK_EQ(actual, expected) \
    test_check_eq(__FILE__, __LINE__, #actual, (int64_t)(actual), (int64_t)(expected))

static inline void test_check_eq(const char *file, int line, const char *expr, int64_t actual,
                                 int64_t expected)
{
    if (actual != expected) {
        printf("%s:%d: %s is %lld, expected %lld\n", file, line, expr, (long long)actual,
               (long long)expected);
        test_failures++;
    }
}

/* Exit code of the test program */
static inline int test_result(void)
{
    printf("%s: %d failed checks\n", test_failures ? "FAIL" : "PASS", test_failures);

    return test_failures ? 1 : 0;
}

#endif /* TEST_H */
