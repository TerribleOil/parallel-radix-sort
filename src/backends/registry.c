#include "radixsort/backend.h"

#include <string.h>

/*
 * Every backend defines one sort_backend_t with external linkage; the registry
 * lists them explicitly here. Add a line per backend as it is implemented.
 */
extern const sort_backend_t radix_backend_serial;
extern const sort_backend_t radix_backend_shared_memory;
extern const sort_backend_t radix_backend_threads;
extern const sort_backend_t radix_backend_pipes;
extern const sort_backend_t radix_backend_sockets;

static const sort_backend_t *const k_registry[] = {
    &radix_backend_serial,
    &radix_backend_shared_memory,
    &radix_backend_threads,
    &radix_backend_pipes,
    &radix_backend_sockets,
    NULL,
};

radix_config_t radix_config_default(void) {
    radix_config_t cfg;
    cfg.max_depth   = 3;     /* two children per real split, up to 8 leaf workers */
    cfg.max_threads = 4;
    return cfg;
}

const sort_backend_t *backend_lookup(const char *name) {
    if (!name) return NULL;
    for (const sort_backend_t *const *b = k_registry; *b; b++)
        if (strcmp((*b)->name, name) == 0)
            return *b;
    return NULL;
}

const sort_backend_t *const *backend_list(size_t *count) {
    if (count) {
        size_t n = 0;
        while (k_registry[n]) n++;
        *count = n;
    }
    return k_registry;
}
