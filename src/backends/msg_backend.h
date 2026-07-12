#ifndef RADIXSORT_BACKENDS_MSG_BACKEND_H
#define RADIXSORT_BACKENDS_MSG_BACKEND_H

#include <stddef.h>

#include "radixsort/backend.h"

/*
 * A bidirectional byte channel to a peer process, expressed as two fds. The
 * two may be equal (a connected socket) or distinct (a pair of pipe ends).
 */
typedef struct {
    int read_fd;
    int write_fd;
} channel_t;

/*
 * A transport establishes such a channel across a fork(). The message-passing
 * engine drives the whole algorithm; a transport supplies only the steps that
 * differ between pipes and sockets, so both backends share one engine.
 *
 * Lifecycle per spawned worker (in the spawning process except where noted):
 *   prepare(cfg, &ep)       before fork: allocate the per-worker endpoint
 *   fork()
 *   child_channel(ep, &ch)  in the child:  form its channel to the parent
 *   parent_channel(ep, &ch) in the parent: form its channel to the child
 *   endpoint_free(ep)       release endpoint bookkeeping
 *
 * Each *_channel returns the channel fds and closes every endpoint fd that is
 * not part of the channel; the engine closes the channel fds after use, and
 * endpoint_free closes any fd still held (e.g. after a fork failure), so no fd
 * is closed twice. All functions return 0 on success or -1 with errno set;
 * none call exit().
 */
typedef struct transport {
    const char *name;
    int  (*prepare)(const radix_config_t *cfg, void **ep);
    int  (*child_channel)(void *ep, channel_t *out);
    int  (*parent_channel)(void *ep, channel_t *out);
    void (*endpoint_free)(void *ep);
} transport_t;

/*
 * Sort data[0..n) ascending in place (signed-correct) using process workers
 * connected by the given transport. Returns 0, or -1 if a worker failed.
 */
int msg_backend_sort(int *data, size_t n, const radix_config_t *cfg,
                     const transport_t *t);

#endif /* RADIXSORT_BACKENDS_MSG_BACKEND_H */
