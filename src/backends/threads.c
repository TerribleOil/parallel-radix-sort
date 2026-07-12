#define _POSIX_C_SOURCE 200809L

#include "radixsort/backend.h"
#include "core/radix_internal.h"

#include <pthread.h>

/*
 * Threads backend: the array is shared in-process, so threads sort disjoint
 * ranges in place with no copying. Signed bias is applied once at entry and
 * undone once at exit; the threads operate on biased keys.
 *
 * Concurrency is capped by a per-sort worker budget rather than by recursion
 * depth. The budget lives in a heap-free thread_pool_t threaded through the
 * recursion (no file-static state), so the backend is reentrant. At most
 * cfg->max_threads threads are alive at once, counting the calling thread:
 * the backend spawns up to max_threads - 1 workers. A slot is reserved before
 * pthread_create and released only after pthread_join, so the live-worker
 * count never exceeds the budget.
 */

typedef struct {
    pthread_mutex_t lock;
    int active; /* worker threads currently alive (excludes the caller) */
    int budget; /* maximum workers allowed alive at once                */
} thread_pool_t;

typedef struct {
    int          *a;
    size_t        n;
    unsigned      mask;
    thread_pool_t *pool;
} thread_arg_t;

static void threads_recurse(int *a, size_t n, unsigned mask, thread_pool_t *pool);

static void *thread_entry(void *p) {
    thread_arg_t *arg = (thread_arg_t *)p;
    threads_recurse(arg->a, arg->n, arg->mask, arg->pool);
    return NULL;
}

static void threads_recurse(int *a, size_t n, unsigned mask, thread_pool_t *pool) {
    if (n < 2 || mask == 0u) return;

    size_t mid = radix_partition(a, n, mask);
    unsigned next = mask >> 1;

    /* Trivial split: recurse in place without consuming a worker slot. */
    if (mid == 0 || mid == n) {
        threads_recurse(a, n, next, pool);
        return;
    }

    /* Try to reserve a worker slot for the left part. */
    int reserved = 0;
    pthread_mutex_lock(&pool->lock);
    if (pool->active < pool->budget) { pool->active++; reserved = 1; }
    pthread_mutex_unlock(&pool->lock);

    if (reserved) {
        pthread_t tid;
        thread_arg_t arg = { a, mid, next, pool }; /* joined before it goes out of scope */
        if (pthread_create(&tid, NULL, thread_entry, &arg) == 0) {
            threads_recurse(a + mid, n - mid, next, pool); /* right part, this thread */
            pthread_join(tid, NULL);
            pthread_mutex_lock(&pool->lock);
            pool->active--; /* release the slot only after join */
            pthread_mutex_unlock(&pool->lock);
            return;
        }
        /* create failed: return the slot and degrade to sequential */
        pthread_mutex_lock(&pool->lock);
        pool->active--;
        pthread_mutex_unlock(&pool->lock);
    }

    /* No slot available (or create failed): sort both parts in this thread.
       Deeper real splits may still reserve slots as workers finish. */
    threads_recurse(a, mid, next, pool);
    threads_recurse(a + mid, n - mid, next, pool);
}

static int threads_sort(int *data, size_t n, const radix_config_t *cfg) {
    if (n < 2) return 0;

    thread_pool_t pool;
    if (pthread_mutex_init(&pool.lock, NULL) != 0) return -1;
    pool.active = 0;
    pool.budget = (cfg->max_threads > 1) ? cfg->max_threads - 1 : 0;

    radix_bias(data, n);
    int top = radix_top_bit(data, n);
    if (top >= 0)
        threads_recurse(data, n, 1u << top, &pool);
    radix_unbias(data, n);

    pthread_mutex_destroy(&pool.lock);
    return 0;
}

const sort_backend_t radix_backend_threads = {
    .name    = "threads",
    .summary = "POSIX threads with a reentrant, mutex-guarded worker budget",
    .sort    = threads_sort,
};
