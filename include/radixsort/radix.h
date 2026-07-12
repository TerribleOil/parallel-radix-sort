#ifndef RADIXSORT_RADIX_H
#define RADIXSORT_RADIX_H

#include <stddef.h>

/*
 * Public core API of the MSD binary radix sort (partition-by-bit).
 *
 * The algorithm is unsigned at its heart: at each level it partitions the
 * range by one bit, from the most significant differing bit down to bit 0.
 * Signed correctness is provided by biasing every key into an order-
 * preserving unsigned domain before sorting and mapping it back afterwards
 * (see src/core/radix_internal.h for the bias definition). Callers of this
 * public API pass ordinary signed int arrays and get ascending signed order.
 *
 * Library contract: functions here never call exit() and never write to
 * stdout/stderr. They are the reference / building blocks; policy such as
 * process termination or logging belongs to the applications in apps/.
 */

/*
 * Sort a[0..n) into ascending order in place using the sequential MSD binary
 * radix sort. Correct for the full signed range, including negative values.
 * n < 2 is a no-op. This is the reference implementation against which the
 * parallel backends are verified.
 */
void radix_sort_serial(int *a, size_t n);

/*
 * Return 1 if a[0..n) is in non-decreasing order, 0 otherwise.
 * n < 2 is treated as sorted.
 */
int radix_is_sorted(const int *a, size_t n);

#endif /* RADIXSORT_RADIX_H */
