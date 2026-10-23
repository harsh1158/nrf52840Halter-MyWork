/*
 * Minimal host test harness: no external dependency.
 *
 * Usage: write `static void test_x(void)` functions using CHECK/CHECK_EQ,
 * list them with RUN(test_x) in main, and return TEST_RESULT().
 */
#ifndef HALTER_TEST_HARNESS_H
#define HALTER_TEST_HARNESS_H

#include <stdio.h>

static int g_checks;
static int g_failures;

#define CHECK(cond)                                                          \
    do {                                                                     \
        g_checks++;                                                          \
        if (!(cond)) {                                                       \
            g_failures++;                                                    \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, \
                    #cond);                                                  \
        }                                                                    \
    } while (0)

#define CHECK_EQ(a, b)                                                       \
    do {                                                                     \
        unsigned long long va_ = (unsigned long long)(a);                    \
        unsigned long long vb_ = (unsigned long long)(b);                    \
        g_checks++;                                                          \
        if (va_ != vb_) {                                                    \
            g_failures++;                                                    \
            fprintf(stderr, "%s:%d: CHECK_EQ failed: %s (0x%llx) != %s (0x%llx)\n", \
                    __FILE__, __LINE__, #a, va_, #b, vb_);                   \
        }                                                                    \
    } while (0)

#define RUN(fn)                                  \
    do {                                         \
        int before_ = g_failures;                \
        fn();                                    \
        printf("%-40s %s\n", #fn,                \
               g_failures == before_ ? "PASS" : "FAIL"); \
    } while (0)

#define TEST_RESULT()                                                    \
    (printf("%d checks, %d failures\n", g_checks, g_failures),           \
     g_failures == 0 ? 0 : 1)

#endif /* HALTER_TEST_HARNESS_H */
