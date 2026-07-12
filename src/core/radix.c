#include "radixsort/radix.h"
#include "core/radix_internal.h"

#define SIGN_BIT 0x80000000u

/* Count leading zeros of a non-zero 32-bit word. */
static inline int clz32(uint32_t x) {
#if defined(__GNUC__) || defined(__clang__)
    return __builtin_clz(x); /* x != 0 is guaranteed by the only caller */
#else
    int n = 0;
    while ((x & SIGN_BIT) == 0u) { x <<= 1; n++; }
    return n;
#endif
}

static void flip_sign_bits(int *a, size_t n) {
    for (size_t i = 0; i < n; i++)
        a[i] = (int)((uint32_t)a[i] ^ SIGN_BIT);
}

void radix_bias(int *a, size_t n)   { flip_sign_bits(a, n); }
void radix_unbias(int *a, size_t n) { flip_sign_bits(a, n); }

int radix_top_bit(const int *a, size_t n) {
    if (n < 2) return -1;

    uint32_t lo = (uint32_t)a[0];
    uint32_t hi = lo;
    for (size_t i = 1; i < n; i++) {
        uint32_t u = (uint32_t)a[i];
        if (u < lo) lo = u;
        if (u > hi) hi = u;
    }

    uint32_t diff = hi ^ lo;
    if (diff == 0u) return -1;
    return 31 - clz32(diff);
}

size_t radix_partition(int *a, size_t n, unsigned mask) {
    /* Invariant: a[0..i) bit clear, a[j..n) bit set. Half-open ends avoid
       any size_t underflow. */
    size_t i = 0, j = n;
    for (;;) {
        while (i < j && ((uint32_t)a[i] & mask) == 0u) i++;
        while (i < j && ((uint32_t)a[j - 1] & mask) != 0u) j--;
        if (i >= j) break;
        int tmp = a[i]; a[i] = a[j - 1]; a[j - 1] = tmp;
        i++; j--;
    }
    return i;
}

void radix_sort_biased(int *a, size_t n, unsigned start_mask) {
    if (n < 2 || start_mask == 0u) return;
    size_t mid = radix_partition(a, n, start_mask);
    unsigned next = start_mask >> 1;
    radix_sort_biased(a, mid, next);           /* recursion depth <= 32 */
    radix_sort_biased(a + mid, n - mid, next);
}

/* ------------------------------------------------------------------ */
/* Public API                                                          */
/* ------------------------------------------------------------------ */
void radix_sort_serial(int *a, size_t n) {
    if (n < 2) return;
    radix_bias(a, n);
    int top = radix_top_bit(a, n);
    if (top >= 0)
        radix_sort_biased(a, n, 1u << top);
    radix_unbias(a, n);
}

int radix_is_sorted(const int *a, size_t n) {
    for (size_t i = 1; i < n; i++)
        if (a[i - 1] > a[i]) return 0;
    return 1;
}
