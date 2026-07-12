#ifndef RADIXSORT_UTIL_H
#define RADIXSORT_UTIL_H

#include <stddef.h>
#include <stdint.h>

/*
 * Data and timing helpers for the applications. Nothing here calls exit();
 * functions that can fail return -1 with errno set.
 */

/*
 * Deterministic PRNG (splitmix64). A given seed always yields the same stream,
 * so generated inputs are reproducible across runs and across backends, which
 * keeps benchmark comparisons meaningful. Not cryptographic.
 */
typedef struct { uint64_t state; } radix_rng_t;

void     radix_rng_seed(radix_rng_t *rng, uint64_t seed);
uint64_t radix_rng_u64 (radix_rng_t *rng);

/*
 * Fill a[0..n) with pseudo-random ints uniformly in the inclusive range
 * [lo, hi], deterministically from seed. lo may be negative, which exercises
 * the signed edge case. Returns 0, or -1 with errno=EINVAL when lo > hi.
 */
int radix_gen(int *a, size_t n, int lo, int hi, uint64_t seed);

/*
 * Read whitespace-separated integers from path into a freshly malloc'd buffer.
 * On success returns 0 and sets *out (caller frees) and *out_n. Returns -1 with
 * errno set on I/O or parse error. path NULL or "-" reads standard input.
 */
int radix_read_file(const char *path, int **out, size_t *out_n);

/*
 * Write a[0..n) to path, one integer per line. path NULL or "-" writes to
 * standard output. Returns 0, or -1 with errno set.
 */
int radix_write_file(const char *path, const int *a, size_t n);

/* Monotonic clock reading in seconds (CLOCK_MONOTONIC). */
double radix_now_sec(void);

#endif /* RADIXSORT_UTIL_H */
