#ifndef RADIXSORT_CORE_RADIX_INTERNAL_H
#define RADIXSORT_CORE_RADIX_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

/*
 * Internal primitives shared by every backend. These operate on *biased*
 * keys, i.e. keys already mapped from signed order into unsigned order.
 * A backend biases the whole array once at its top-level entry, threads the
 * biased data (and the current bit mask) through its parallel recursion and
 * across any process boundary, then unbiases once at the very end. Children
 * and leaves never bias or unbias.
 *
 * Bias mapping (per key x, viewed as uint32_t):
 *     bias(x)   = (uint32_t)x ^ 0x80000000u
 *     unbias(u) = (int)(u ^ 0x80000000u)
 * The map is monotone from INT_MIN..INT_MAX onto 0..UINT32_MAX, so an
 * unsigned MSD radix over biased keys yields ascending signed order. The map
 * is an involution, so bias and unbias are the same operation.
 */

/* Flip the sign bit of every element (signed order <-> unsigned order). */
void radix_bias(int *a, size_t n);
void radix_unbias(int *a, size_t n);

/*
 * Index of the highest bit position (0..31) at which the biased keys differ,
 * or -1 when n < 2 or all keys are equal. Bits above this position are common
 * to every key, so partitioning on them is a no-op and can be skipped; this
 * is the start bit of the sort. The returned mask is (1u << radix_top_bit).
 */
int radix_top_bit(const int *a, size_t n);

/*
 * Partition a[0..n) in place by the single bit given in mask. On return the
 * value r satisfies: a[0..r) have the bit clear, a[r..n) have the bit set.
 * Keys are compared as uint32_t (they are biased).
 */
size_t radix_partition(int *a, size_t n, unsigned mask);

/*
 * Sequential MSD radix sort of biased keys a[0..n), partitioning from the bit
 * in start_mask down to bit 0. Used as the leaf case by the parallel backends
 * once they stop spawning workers.
 */
void radix_sort_biased(int *a, size_t n, unsigned start_mask);

#endif /* RADIXSORT_CORE_RADIX_INTERNAL_H */
