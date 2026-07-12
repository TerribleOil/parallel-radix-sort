#ifndef RADIXSORT_BACKEND_H
#define RADIXSORT_BACKEND_H

#include <stddef.h>

/*
 * A backend is one strategy for running the radix sort: sequentially, across
 * processes over shared memory, across threads, or across processes talking
 * over pipes or TCP sockets. They are interchangeable behind a single
 * interface, so the runner and benchmark treat them uniformly.
 */

/*
 * Parameters passed to every backend. One struct serves all of them; each
 * backend reads the fields it needs and ignores the rest.
 */
typedef struct {
    int max_depth;   /* fork-tree backends (shared-memory, pipes, sockets):
                        recursion depth at which workers stop spawning        */
    int max_threads; /* threads backend: budget of concurrent live workers    */
} radix_config_t;

/* Baseline configuration; applications override fields from CLI flags. */
radix_config_t radix_config_default(void);

/*
 * A sorting strategy. sort() orders data[0..n) ascending in place, correct for
 * the full signed range, and returns 0 on success or -1 on failure with errno
 * set. Backends never call exit(); a process-based backend reports a failed
 * child through this return value.
 */
typedef struct sort_backend {
    const char *name;    /* stable identifier, e.g. "threads" */
    const char *summary; /* one-line human description        */
    int (*sort)(int *data, size_t n, const radix_config_t *cfg);
} sort_backend_t;

/* Look up a backend by name; returns NULL when none matches. */
const sort_backend_t *backend_lookup(const char *name);

/*
 * Return the registry as a NULL-terminated array of backend pointers. When
 * count is non-NULL it receives the number of backends (excluding the
 * terminator).
 */
const sort_backend_t *const *backend_list(size_t *count);

#endif /* RADIXSORT_BACKEND_H */
