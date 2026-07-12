#define _POSIX_C_SOURCE 200809L

#include "backends/msg_backend.h"
#include "core/radix_internal.h"
#include "wire/wire.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int msg_recurse(int *a, size_t n, int depth, unsigned mask,
                       const radix_config_t *cfg, const transport_t *t);

/*
 * Worker (child) side: receive one {depth, sub-array} request, sort the array
 * with the same engine, and send it back. The data arrives already biased by
 * the root, so the worker neither biases nor unbiases; it recomputes its own
 * start bit, which is never higher than the parent's next bit.
 */
static int msg_worker(channel_t ch, const radix_config_t *cfg,
                      const transport_t *t) {
    uint32_t depth;
    if (wire_read_u32(ch.read_fd, &depth) != 0)
        return -1;

    int *buf = NULL;
    size_t n = 0;
    if (wire_recv_array(ch.read_fd, &buf, &n) != 0)
        return -1;

    int rc = 0;
    if (n > 1) {
        int top = radix_top_bit(buf, n);
        if (top >= 0)
            rc = msg_recurse(buf, n, (int)depth, 1u << top, cfg, t);
    }
    if (rc == 0)
        rc = wire_send_array(ch.write_fd, buf, n);

    free(buf);
    return rc;
}

static void run_sequential(int *a, size_t mid, size_t n, unsigned next) {
    radix_sort_biased(a, mid, next);
    radix_sort_biased(a + mid, n - mid, next);
}

static void channel_close(channel_t *ch) {
    if (ch->read_fd >= 0) close(ch->read_fd);
    if (ch->write_fd >= 0 && ch->write_fd != ch->read_fd) close(ch->write_fd);
    ch->read_fd = ch->write_fd = -1;
}

/* Sort biased a[0..n) in place, farming the left part of each real split to a
   worker and sorting the right part concurrently in the current process. */
static int msg_recurse(int *a, size_t n, int depth, unsigned mask,
                       const radix_config_t *cfg, const transport_t *t) {
    if (n < 2 || mask == 0u) return 0;

    size_t mid = radix_partition(a, n, mask);
    unsigned next = mask >> 1;

    if (mid == 0 || mid == n)
        return msg_recurse(a, n, depth, next, cfg, t);

    if (depth >= cfg->max_depth) {
        run_sequential(a, mid, n, next);
        return 0;
    }

    /* Real split within budget: set up a worker for the left part. Any setup
       failure degrades to a correct sequential sort of both parts. */
    void *ep = NULL;
    if (t->prepare(cfg, &ep) != 0) {
        run_sequential(a, mid, n, next);
        return 0;
    }

    pid_t pid = fork();
    if (pid < 0) {
        t->endpoint_free(ep);
        run_sequential(a, mid, n, next);
        return 0;
    }

    if (pid == 0) {
        channel_t ch = { -1, -1 };
        int rc = t->child_channel(ep, &ch);
        if (rc == 0)
            rc = msg_worker(ch, cfg, t);
        channel_close(&ch);
        t->endpoint_free(ep);
        _exit(rc == 0 ? 0 : 1);
    }

    /* Parent: connect, send the request, sort the right part, collect the
       reply. The framed reply has an explicit count, so the read completes
       without relying on EOF. */
    channel_t ch = { -1, -1 };
    int rc = t->parent_channel(ep, &ch);

    int self_rc = 0;
    int reply_rc = 0;
    if (rc == 0) {
        if (wire_write_u32(ch.write_fd, (uint32_t)(depth + 1)) != 0 ||
            wire_send_array(ch.write_fd, a, mid) != 0)
            rc = -1;
    }
    if (rc == 0) {
        self_rc = msg_recurse(a + mid, n - mid, depth + 1, next, cfg, t);

        int *sorted = NULL;
        size_t sn = 0;
        reply_rc = wire_recv_array(ch.read_fd, &sorted, &sn);
        if (reply_rc == 0) {
            if (sn == mid && sorted)
                memcpy(a, sorted, mid * sizeof(int));
            else
                reply_rc = -1; /* count mismatch: protocol desync */
            free(sorted);
        }
    }

    channel_close(&ch);
    t->endpoint_free(ep);

    int status = 0;
    if (waitpid(pid, &status, 0) < 0)
        rc = -1;
    int child_ok = (WIFEXITED(status) && WEXITSTATUS(status) == 0);

    return (rc == 0 && self_rc == 0 && reply_rc == 0 && child_ok) ? 0 : -1;
}

int msg_backend_sort(int *data, size_t n, const radix_config_t *cfg,
                     const transport_t *t) {
    if (n < 2) return 0;

    radix_bias(data, n);

    int rc = 0;
    int top = radix_top_bit(data, n);
    if (top >= 0)
        rc = msg_recurse(data, n, 0, 1u << top, cfg, t);

    radix_unbias(data, n);
    return rc;
}
