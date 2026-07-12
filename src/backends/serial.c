#include "radixsort/backend.h"
#include "radixsort/radix.h"

/* The reference sort takes no parallelism parameters. */
static int serial_sort(int *data, size_t n, const radix_config_t *cfg) {
    (void)cfg;
    radix_sort_serial(data, n);
    return 0;
}

const sort_backend_t radix_backend_serial = {
    .name    = "serial",
    .summary = "sequential MSD radix sort (reference implementation)",
    .sort    = serial_sort,
};
