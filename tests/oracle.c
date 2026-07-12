#include "oracle.h"

#include <stdlib.h>

int oracle_cmp_int(const void *pa, const void *pb) {
    int a = *(const int *)pa;
    int b = *(const int *)pb;
    return (a > b) - (a < b);
}

void oracle_sort(int *a, size_t n) {
    if (n < 2) return; /* qsort of 0 or 1 element is a no-op; keep a==NULL safe */
    qsort(a, n, sizeof(int), oracle_cmp_int);
}

size_t array_first_diff(const int *a, const int *b, size_t n) {
    for (size_t i = 0; i < n; i++)
        if (a[i] != b[i]) return i;
    return (size_t)-1;
}
