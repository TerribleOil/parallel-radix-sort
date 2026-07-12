#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE

#include "radixsort/backend.h"
#include "core/radix_internal.h"

#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

/*
 * Shared-memory backend: the array lives in one anonymous MAP_SHARED region.
 * fork() children inherit the mapping, so parent and children mutate the same
 * physical pages -- no data is copied across the process boundary, only the
 * work is divided. An anonymous mapping (rather than named shm_open) needs no
 * name, no shm_unlink, and no -lrt, and is released with the address space.
 *
 * The array is biased once at entry and unbiased once at exit; the recursion
 * and every child operate purely on biased keys.
 */

static int *shm_alloc(size_t n) {
    void *p = mmap(NULL, n * sizeof(int),
                   PROT_READ | PROT_WRITE,
                   MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    return (p == MAP_FAILED) ? NULL : (int *)p;
}

/* Sort biased a[0..n) in place across processes. Returns 0, or -1 if a child
   failed (as opposed to fork() being unavailable, which degrades to serial). */
static int shm_recurse(int *a, size_t n, int depth, unsigned mask, int max_depth) {
    if (n < 2 || mask == 0u) return 0;

    size_t mid = radix_partition(a, n, mask);
    unsigned next = mask >> 1;

    /* Trivial split (one side empty): no worker, recurse in place, depth kept. */
    if (mid == 0 || mid == n)
        return shm_recurse(a, n, depth, next, max_depth);

    /* Depth budget reached: finish both parts sequentially. */
    if (depth >= max_depth) {
        radix_sort_biased(a, mid, next);
        radix_sort_biased(a + mid, n - mid, next);
        return 0;
    }

    /* Real split within budget: one child takes the left part, the current
       process takes the right part concurrently, then joins. */
    pid_t pid = fork();
    if (pid < 0) {
        /* Out of processes: degrade to sequential. Result stays correct. */
        radix_sort_biased(a, mid, next);
        radix_sort_biased(a + mid, n - mid, next);
        return 0;
    }
    if (pid == 0) {
        int rc = shm_recurse(a, mid, depth + 1, next, max_depth);
        _exit(rc == 0 ? 0 : 1);
    }

    int rc_self = shm_recurse(a + mid, n - mid, depth + 1, next, max_depth);

    int status = 0;
    if (waitpid(pid, &status, 0) < 0)
        return -1;
    int child_ok = (WIFEXITED(status) && WEXITSTATUS(status) == 0);
    return (rc_self == 0 && child_ok) ? 0 : -1;
}

static int shm_sort(int *data, size_t n, const radix_config_t *cfg) {
    if (n < 2) return 0;

    int *shared = shm_alloc(n);
    if (!shared) return -1; /* errno set by mmap */

    memcpy(shared, data, n * sizeof(int));
    radix_bias(shared, n);

    int rc = 0;
    int top = radix_top_bit(shared, n);
    if (top >= 0)
        rc = shm_recurse(shared, n, 0, 1u << top, cfg->max_depth);

    radix_unbias(shared, n);
    memcpy(data, shared, n * sizeof(int));

    if (munmap(shared, n * sizeof(int)) != 0 && rc == 0)
        rc = -1;
    return rc;
}

const sort_backend_t radix_backend_shared_memory = {
    .name    = "shared-memory",
    .summary = "processes over anonymous shared memory (mmap), joined with waitpid",
    .sort    = shm_sort,
};
