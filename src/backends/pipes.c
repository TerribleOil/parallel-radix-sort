#define _POSIX_C_SOURCE 200809L

#include "radixsort/backend.h"
#include "backends/msg_backend.h"

#include <stdlib.h>
#include <unistd.h>

/*
 * Pipe transport. Two unnamed pipes per worker carry the two directions:
 * p2c (parent -> child) and c2p (child -> parent). The pipes are created
 * before fork(), so the child inherits the fds; establishing a channel is then
 * just selecting the two relevant ends and closing the other two.
 */

enum { P2C_R, P2C_W, C2P_R, C2P_W }; /* indices into pipe_ep.fd */

typedef struct {
    int fd[4];
} pipe_ep_t;

static void fd_close(int *fd) {
    if (*fd >= 0) { close(*fd); *fd = -1; }
}

static int pipes_prepare(const radix_config_t *cfg, void **ep_out) {
    (void)cfg;
    pipe_ep_t *ep = malloc(sizeof(*ep));
    if (!ep) return -1;
    for (int i = 0; i < 4; i++) ep->fd[i] = -1;

    int p2c[2], c2p[2];
    if (pipe(p2c) != 0) { free(ep); return -1; }
    if (pipe(c2p) != 0) {
        close(p2c[0]); close(p2c[1]);
        free(ep);
        return -1;
    }
    ep->fd[P2C_R] = p2c[0]; ep->fd[P2C_W] = p2c[1];
    ep->fd[C2P_R] = c2p[0]; ep->fd[C2P_W] = c2p[1];
    *ep_out = ep;
    return 0;
}

static int pipes_child_channel(void *ep_v, channel_t *out) {
    pipe_ep_t *ep = (pipe_ep_t *)ep_v;
    fd_close(&ep->fd[P2C_W]); /* parent's write end */
    fd_close(&ep->fd[C2P_R]); /* parent's read end  */
    out->read_fd  = ep->fd[P2C_R]; ep->fd[P2C_R] = -1;
    out->write_fd = ep->fd[C2P_W]; ep->fd[C2P_W] = -1;
    return 0;
}

static int pipes_parent_channel(void *ep_v, channel_t *out) {
    pipe_ep_t *ep = (pipe_ep_t *)ep_v;
    fd_close(&ep->fd[P2C_R]); /* child's read end  */
    fd_close(&ep->fd[C2P_W]); /* child's write end */
    out->read_fd  = ep->fd[C2P_R]; ep->fd[C2P_R] = -1;
    out->write_fd = ep->fd[P2C_W]; ep->fd[P2C_W] = -1;
    return 0;
}

static void pipes_endpoint_free(void *ep_v) {
    pipe_ep_t *ep = (pipe_ep_t *)ep_v;
    for (int i = 0; i < 4; i++) fd_close(&ep->fd[i]);
    free(ep);
}

static const transport_t pipes_transport = {
    .name           = "pipes",
    .prepare        = pipes_prepare,
    .child_channel  = pipes_child_channel,
    .parent_channel = pipes_parent_channel,
    .endpoint_free  = pipes_endpoint_free,
};

static int pipes_sort(int *data, size_t n, const radix_config_t *cfg) {
    return msg_backend_sort(data, n, cfg, &pipes_transport);
}

const sort_backend_t radix_backend_pipes = {
    .name    = "pipes",
    .summary = "processes over unnamed pipes with length-framed binary messages",
    .sort    = pipes_sort,
};
