#ifndef RADIXSORT_TEST_HARNESS_H
#define RADIXSORT_TEST_HARNESS_H

#include <stdio.h>

/*
 * Minimal assertion harness for the radix sort test suite. Single-header, no
 * external dependencies. Include it exactly once, in the main translation unit
 * of a test binary; the counters below are file-local to that unit.
 *
 * Usage:
 *   #include "test_harness.h"
 *   int main(void) {
 *       CHECK(1 + 1 == 2);
 *       CHECK_MSG(x == y, "x=%d y=%d", x, y);
 *       return test_report();   // nonzero exit status iff any check failed
 *   }
 *
 * CHECK/CHECK_MSG evaluate the condition once. The variadic arguments of
 * CHECK_MSG are evaluated only on failure, so a diagnostic may reference state
 * (e.g. work[d]) that is valid only when the check fails.
 */

static unsigned long g_test_checks   = 0;
static unsigned long g_test_failures = 0;
static const char   *g_test_context  = "";

/* Attach a label printed with every subsequent failure (e.g. the case name). */
static inline void test_set_context(const char *ctx) {
    g_test_context = (ctx != NULL) ? ctx : "";
}

static inline void test_fail_header(const char *file, int line, const char *expr) {
    fprintf(stderr, "FAIL %s:%d", file, line);
    if (g_test_context[0] != '\0')
        fprintf(stderr, " [%s]", g_test_context);
    fprintf(stderr, ": %s", expr);
}

#define CHECK(cond)                                                    \
    do {                                                               \
        g_test_checks++;                                               \
        if (!(cond)) {                                                 \
            g_test_failures++;                                         \
            test_fail_header(__FILE__, __LINE__, #cond);               \
            fputc('\n', stderr);                                       \
        }                                                              \
    } while (0)

#define CHECK_MSG(cond, ...)                                           \
    do {                                                               \
        g_test_checks++;                                               \
        if (!(cond)) {                                                 \
            g_test_failures++;                                         \
            test_fail_header(__FILE__, __LINE__, #cond);               \
            fprintf(stderr, " | ");                                    \
            fprintf(stderr, __VA_ARGS__);                              \
            fputc('\n', stderr);                                       \
        }                                                              \
    } while (0)

/* Print a one-line summary and return a process exit code. */
static inline int test_report(void) {
    unsigned long passed = g_test_checks - g_test_failures;
    fprintf(stderr, "\n%lu/%lu checks passed", passed, g_test_checks);
    if (g_test_failures == 0)
        fprintf(stderr, " -- OK\n");
    else
        fprintf(stderr, " -- %lu FAILED\n", g_test_failures);
    return (g_test_failures == 0) ? 0 : 1;
}

#endif /* RADIXSORT_TEST_HARNESS_H */
