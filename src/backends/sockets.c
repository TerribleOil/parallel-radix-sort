#define _POSIX_C_SOURCE 200809L
#define _DEFAULT_SOURCE

#include "radixsort/backend.h"
#include "backends/msg_backend.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

/*
 * Socket transport. Each worker gets its own TCP connection over the loopback
 * interface. The parent binds a listening socket to an ephemeral port (port 0,
 * chosen by the kernel) before fork(); the child inherits the endpoint, reads
 * the discovered port, and connect()s back, while the parent accept()s. An
 * ephemeral port per worker removes any chance of a port clash between nested
 * levels or between concurrent runs, so no base port needs configuring.
 */

typedef struct {
    int      listen_fd;
    uint16_t port; /* host byte order */
} sock_ep_t;

static void set_nodelay(int fd) {
    int one = 1;
    (void)setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
}

static void loopback_addr(struct sockaddr_in *addr, uint16_t port) {
    memset(addr, 0, sizeof(*addr));
    addr->sin_family      = AF_INET;
    addr->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr->sin_port        = htons(port);
}

static int sockets_prepare(const radix_config_t *cfg, void **ep_out) {
    (void)cfg;
    sock_ep_t *ep = malloc(sizeof(*ep));
    if (!ep) return -1;
    ep->listen_fd = -1;
    ep->port = 0;

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { free(ep); return -1; }

    struct sockaddr_in addr;
    loopback_addr(&addr, 0); /* ephemeral port */
    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) != 0 ||
        listen(fd, 8) != 0) {
        close(fd);
        free(ep);
        return -1;
    }

    socklen_t alen = sizeof(addr);
    if (getsockname(fd, (struct sockaddr *)&addr, &alen) != 0) {
        close(fd);
        free(ep);
        return -1;
    }

    ep->listen_fd = fd;
    ep->port      = ntohs(addr.sin_port);
    *ep_out = ep;
    return 0;
}

static int sockets_child_channel(void *ep_v, channel_t *out) {
    sock_ep_t *ep = (sock_ep_t *)ep_v;
    if (ep->listen_fd >= 0) { close(ep->listen_fd); ep->listen_fd = -1; }

    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;

    struct sockaddr_in addr;
    loopback_addr(&addr, ep->port);
    for (;;) {
        if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0) break;
        if (errno == EINTR) continue;
        close(fd);
        return -1;
    }
    set_nodelay(fd);
    out->read_fd = out->write_fd = fd;
    return 0;
}

static int sockets_parent_channel(void *ep_v, channel_t *out) {
    sock_ep_t *ep = (sock_ep_t *)ep_v;

    int fd;
    for (;;) {
        fd = accept(ep->listen_fd, NULL, NULL);
        if (fd >= 0) break;
        if (errno == EINTR) continue;
        break;
    }
    /* The single child is accepted; the listener is no longer needed. */
    close(ep->listen_fd);
    ep->listen_fd = -1;

    if (fd < 0) return -1;
    set_nodelay(fd);
    out->read_fd = out->write_fd = fd;
    return 0;
}

static void sockets_endpoint_free(void *ep_v) {
    sock_ep_t *ep = (sock_ep_t *)ep_v;
    if (ep->listen_fd >= 0) close(ep->listen_fd);
    free(ep);
}

static const transport_t sockets_transport = {
    .name           = "sockets",
    .prepare        = sockets_prepare,
    .child_channel  = sockets_child_channel,
    .parent_channel = sockets_parent_channel,
    .endpoint_free  = sockets_endpoint_free,
};

static int sockets_sort(int *data, size_t n, const radix_config_t *cfg) {
    return msg_backend_sort(data, n, cfg, &sockets_transport);
}

const sort_backend_t radix_backend_sockets = {
    .name    = "sockets",
    .summary = "processes over TCP loopback sockets on ephemeral ports",
    .sort    = sockets_sort,
};
