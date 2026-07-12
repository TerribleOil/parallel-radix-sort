#ifndef RADIXSORT_TEST_ORACLE_H
#define RADIXSORT_TEST_ORACLE_H

#include <stddef.h>

/*
 * Independent reference oracle for the correctness suite. The oracle sorts with
 * libc qsort and a plain signed-int comparator, so it shares no code with the
 * radix sort's sign-bias mapping (radix_bias / radix_top_bit / radix_unbias).
 * A sign-handling bug in the sort therefore cannot be masked by the oracle, as
 * it would be if the serial radix sort were used as the reference.
 */

/* Ascending comparator for qsort. Overflow-safe: uses comparisons, not a
   subtraction of the two ints. */
int oracle_cmp_int(const void *pa, const void *pb);

/* Sort a[0..n) ascending with qsort. n == 0 is a no-op (a may be NULL). */
void oracle_sort(int *a, size_t n);

/* Index of the first position where a and b differ, or (size_t)-1 if a[0..n)
   equals b[0..n) elementwise. n == 0 compares equal. */
size_t array_first_diff(const int *a, const int *b, size_t n);

#endif /* RADIXSORT_TEST_ORACLE_H */
