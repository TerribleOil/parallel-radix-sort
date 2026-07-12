/*
 * Correctness suite for the parallel radix sort.
 *
 * For every backend in the registry the suite asserts that sorting produces
 * output identical to an independent qsort oracle (see oracle.h) and that the
 * output is non-decreasing. It covers:
 *   - degenerate sizes: empty (valid buffer and NULL), single element;
 *   - the signed edge: INT_MIN / INT_MAX, all-negative, mixed-sign, and a
 *     hand-built "sign trap" that an unsigned-only comparison sorts wrongly;
 *   - structural patterns: constant (duplicates), already sorted, reverse
 *     sorted, over a range of sizes;
 *   - randomized inputs with fixed seeds, across several value ranges;
 *   - a per-backend sweep of the parallelism knob (threads count for the
 *     threads backend, recursion depth for the fork-tree backends), which
 *     exercises both the worker-spawning path and the degrade-to-sequential
 *     path;
 *   - generator reproducibility and cross-backend agreement.
 *
 * The process exits nonzero if any check fails, so `make test` fails loudly.
 */

#include "radixsort/backend.h"
#include "radixsort/radix.h"
#include "radixsort/util.h"

#include "oracle.h"
#include "test_harness.h"

#include <limits.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Largest size exercised by the pattern/random blocks. */
#define MAX_N 65537u

/* ---------------------------------------------------------------------- */
/* Helpers                                                                 */
/* ---------------------------------------------------------------------- */

static int *dup_array(const int *src, size_t n) {
    int *p = malloc(n ? n * sizeof(int) : 1);
    if (p && n) memcpy(p, src, n * sizeof(int));
    return p;
}

static void gen_constant(int *a, size_t n, int v) {
    for (size_t i = 0; i < n; i++) a[i] = v;
}

/* Ascending run starting at `start`; used as the already-sorted input. */
static void gen_iota(int *a, size_t n, long start) {
    for (size_t i = 0; i < n; i++) a[i] = (int)(start + (long)i);
}

/* Descending run; used as the reverse-sorted input. */
static void gen_reverse(int *a, size_t n, long start) {
    for (size_t i = 0; i < n; i++) a[i] = (int)(start + (long)(n - 1 - i));
}

/* ---------------------------------------------------------------------- */
/* Per-backend configuration sweep                                         */
/* ---------------------------------------------------------------------- */

typedef enum { KNOB_NONE, KNOB_THREADS, KNOB_DEPTH } knob_t;

static knob_t backend_knob(const char *name) {
    if (strcmp(name, "serial") == 0)  return KNOB_NONE;
    if (strcmp(name, "threads") == 0) return KNOB_THREADS;
    return KNOB_DEPTH; /* shared-memory, pipes, sockets */
}

/*
 * Fill cfgs[0..cap) with the configurations to exercise for this backend and
 * return the count. Serial ignores both knobs, so a single run suffices. The
 * threads backend is swept across worker budgets; the fork-tree backends are
 * swept across recursion depths. Depth 0 / one worker forces the sequential
 * path; the larger values force real splits and concurrent workers.
 */
static size_t configs_for(const char *name, radix_config_t *cfgs, size_t cap) {
    static const int threads_vals[] = {1, 2, 4, 8};
    static const int depth_vals[]   = {0, 1, 3, 5};

    radix_config_t base = radix_config_default();
    size_t k = 0;

    switch (backend_knob(name)) {
    case KNOB_NONE:
        if (k < cap) cfgs[k++] = base;
        break;
    case KNOB_THREADS:
        for (size_t i = 0; i < sizeof threads_vals / sizeof *threads_vals && k < cap; i++) {
            cfgs[k] = base;
            cfgs[k].max_threads = threads_vals[i];
            k++;
        }
        break;
    case KNOB_DEPTH:
        for (size_t i = 0; i < sizeof depth_vals / sizeof *depth_vals && k < cap; i++) {
            cfgs[k] = base;
            cfgs[k].max_depth = depth_vals[i];
            k++;
        }
        break;
    }
    return k;
}

/* ---------------------------------------------------------------------- */
/* Core check: one backend, one config, one input                          */
/* ---------------------------------------------------------------------- */

/*
 * Sort a copy of src with the backend and assert the result equals the qsort
 * oracle and is non-decreasing. src is left unmodified so the same input can be
 * reused across backends and configs.
 */
static void run_case(const sort_backend_t *b, const radix_config_t *cfg,
                     const char *case_name, const int *src, size_t n) {
    char label[192];
    snprintf(label, sizeof label,
             "backend=%s case=%s n=%zu depth=%d threads=%d",
             b->name, case_name, n, cfg->max_depth, cfg->max_threads);
    test_set_context(label);

    int *work = dup_array(src, n);
    int *ref  = dup_array(src, n);
    if (n > 0 && (work == NULL || ref == NULL)) {
        CHECK_MSG(0, "allocation failed");
        free(work);
        free(ref);
        return;
    }

    oracle_sort(ref, n);

    int rc = b->sort(work, n, cfg);
    CHECK_MSG(rc == 0, "sort returned %d", rc);
    CHECK(radix_is_sorted(work, n));

    size_t d = array_first_diff(work, ref, n);
    CHECK_MSG(d == (size_t)-1,
              "first mismatch at index %zu: got %d, want %d", d, work[d], ref[d]);

    free(work);
    free(ref);
}

/* ---------------------------------------------------------------------- */
/* Fixed fixtures (literal contents, tested at their natural size)         */
/* ---------------------------------------------------------------------- */

static const int fix_single[]      = {42};
static const int fix_single_min[]  = {INT_MIN};
static const int fix_single_max[]  = {INT_MAX};
static const int fix_two_sorted[]  = {1, 2};
static const int fix_two_reverse[] = {2, 1};
/* Sign trap: an unsigned-only MSD radix (no sign bias) places INT_MIN and -1
   after the positives. Correct signed order is {INT_MIN,-1,0,1,INT_MAX}. */
static const int fix_sign_trap[]   = {INT_MAX, INT_MIN, -1, 0, 1};
static const int fix_extremes[]    = {INT_MIN, INT_MAX, INT_MIN, INT_MAX, 0};
static const int fix_around_zero[] = {-1, 0, 1, -2, 2, INT_MIN, INT_MAX, -100, 100};

struct fixture {
    const char *name;
    const int  *data;
    size_t      n;
};

#define FIX(arr) { #arr, (arr), sizeof(arr) / sizeof(*(arr)) }

static const struct fixture k_fixtures[] = {
    FIX(fix_single),      FIX(fix_single_min),  FIX(fix_single_max),
    FIX(fix_two_sorted),  FIX(fix_two_reverse), FIX(fix_sign_trap),
    FIX(fix_extremes),    FIX(fix_around_zero),
};

static const size_t k_sizes[] = {0, 1, 2, 3, 17, 257, 4096, 65537};

/* ---------------------------------------------------------------------- */
/* Standalone checks (independent of the backend matrix)                   */
/* ---------------------------------------------------------------------- */

/* The seeded generator must be reproducible: same seed -> same stream. */
static void test_generator_determinism(void) {
    test_set_context("generator determinism");

    size_t n = 10000;
    int *a = malloc(n * sizeof(int));
    int *b = malloc(n * sizeof(int));
    CHECK(a != NULL && b != NULL);
    if (!a || !b) { free(a); free(b); return; }

    CHECK(radix_gen(a, n, INT_MIN, INT_MAX, 12345) == 0);
    CHECK(radix_gen(b, n, INT_MIN, INT_MAX, 12345) == 0);
    CHECK_MSG(array_first_diff(a, b, n) == (size_t)-1,
              "same seed produced different streams");

    /* A different seed must produce a different stream. Over 10000 full-range
       draws the probability of coincidental equality is negligible. */
    CHECK(radix_gen(b, n, INT_MIN, INT_MAX, 12346) == 0);
    CHECK_MSG(array_first_diff(a, b, n) != (size_t)-1,
              "distinct seeds produced identical streams");

    /* lo > hi is rejected. */
    CHECK(radix_gen(a, n, 5, -5, 1) == -1);

    free(a);
    free(b);
}

/* Every backend must agree with every other on the same input. This follows
   from each backend equalling the oracle, but an explicit cross-check documents
   the invariant and localizes any disagreement. */
static void test_cross_backend_agreement(void) {
    test_set_context("cross-backend agreement");

    size_t n = 50000;
    int *input = malloc(n * sizeof(int));
    int *first = malloc(n * sizeof(int));
    int *work  = malloc(n * sizeof(int));
    CHECK(input && first && work);
    if (!input || !first || !work) { free(input); free(first); free(work); return; }

    CHECK(radix_gen(input, n, INT_MIN, INT_MAX, 777) == 0);

    size_t nbackends = 0;
    const sort_backend_t *const *bs = backend_list(&nbackends);
    radix_config_t cfg = radix_config_default();

    for (size_t i = 0; i < nbackends; i++) {
        memcpy(work, input, n * sizeof(int));
        int rc = bs[i]->sort(work, n, &cfg);
        CHECK_MSG(rc == 0, "backend=%s rc=%d", bs[i]->name, rc);
        if (i == 0) {
            memcpy(first, work, n * sizeof(int));
        } else {
            size_t d = array_first_diff(first, work, n);
            CHECK_MSG(d == (size_t)-1,
                      "backend=%s disagrees at index %zu (%d vs %d)",
                      bs[i]->name, d,
                      d == (size_t)-1 ? 0 : first[d],
                      d == (size_t)-1 ? 0 : work[d]);
        }
    }

    free(input);
    free(first);
    free(work);
}

/* Empty input must be handled with a valid buffer and with a NULL pointer. */
static void test_empty(const sort_backend_t *b) {
    radix_config_t cfg = radix_config_default();

    test_set_context("empty n=0 valid buffer");
    int sentinel = 0x5A5A5A;
    int rc = b->sort(&sentinel, 0, &cfg);
    CHECK_MSG(rc == 0, "backend=%s n=0 rc=%d", b->name, rc);
    CHECK_MSG(sentinel == 0x5A5A5A, "backend=%s wrote past n=0", b->name);

    test_set_context("empty n=0 NULL buffer");
    rc = b->sort(NULL, 0, &cfg);
    CHECK_MSG(rc == 0, "backend=%s n=0 NULL rc=%d", b->name, rc);
}

/* ---------------------------------------------------------------------- */
/* Driver                                                                  */
/* ---------------------------------------------------------------------- */

static void run_patterns(const sort_backend_t *b, const radix_config_t *cfg,
                         int *buf) {
    for (size_t si = 0; si < sizeof k_sizes / sizeof *k_sizes; si++) {
        size_t n = k_sizes[si];
        long   half = -(long)(n / 2); /* straddle zero to exercise both signs */

        gen_constant(buf, n, 7);        run_case(b, cfg, "const_7",    buf, n);
        gen_constant(buf, n, INT_MIN);  run_case(b, cfg, "const_min",  buf, n);
        gen_constant(buf, n, INT_MAX);  run_case(b, cfg, "const_max",  buf, n);
        gen_iota(buf, n, half);         run_case(b, cfg, "sorted",     buf, n);
        gen_reverse(buf, n, half);      run_case(b, cfg, "reverse",    buf, n);

        radix_gen(buf, n, INT_MIN, INT_MAX, 1); run_case(b, cfg, "rand_full_s1", buf, n);
        radix_gen(buf, n, INT_MIN, INT_MAX, 2); run_case(b, cfg, "rand_full_s2", buf, n);
        radix_gen(buf, n, -3, 3, 1);            run_case(b, cfg, "rand_narrow",  buf, n);
        radix_gen(buf, n, INT_MIN, -1, 1);      run_case(b, cfg, "rand_neg",     buf, n);
        radix_gen(buf, n, -1000, 1000, 1);      run_case(b, cfg, "rand_mixed",   buf, n);
    }
}

int main(void) {
    test_generator_determinism();

    int *buf = malloc(MAX_N * sizeof(int));
    if (!buf) {
        fprintf(stderr, "out of memory\n");
        return 2;
    }

    size_t nbackends = 0;
    const sort_backend_t *const *bs = backend_list(&nbackends);

    for (size_t bi = 0; bi < nbackends; bi++) {
        const sort_backend_t *b = bs[bi];

        test_empty(b);

        radix_config_t cfgs[8];
        size_t ncfg = configs_for(b->name, cfgs, sizeof cfgs / sizeof *cfgs);

        for (size_t ci = 0; ci < ncfg; ci++) {
            const radix_config_t *cfg = &cfgs[ci];

            for (size_t fi = 0; fi < sizeof k_fixtures / sizeof *k_fixtures; fi++)
                run_case(b, cfg, k_fixtures[fi].name,
                         k_fixtures[fi].data, k_fixtures[fi].n);

            run_patterns(b, cfg, buf);
        }
    }

    test_cross_backend_agreement();

    free(buf);
    return test_report();
}
