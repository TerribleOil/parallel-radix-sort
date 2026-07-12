#define _POSIX_C_SOURCE 200809L

#include "wire/wire.h"

#include <arpa/inet.h> /* htonl, ntohl */
#include <errno.h>
#include <stdlib.h>
#include <sys/types.h>
#include <unistd.h>

/* Write exactly n bytes, retrying partial writes and EINTR. */
static int write_full(int fd, const void *buf, size_t n) {
    const unsigned char *p = (const unsigned char *)buf;
    while (n > 0) {
        ssize_t w = write(fd, p, n);
        if (w < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (w == 0) { errno = EPIPE; return -1; }
        p += (size_t)w;
        n -= (size_t)w;
    }
    return 0;
}

/* Read exactly n bytes, treating a premature EOF as EPIPE. */
static int read_full(int fd, void *buf, size_t n) {
    unsigned char *p = (unsigned char *)buf;
    while (n > 0) {
        ssize_t r = read(fd, p, n);
        if (r < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (r == 0) { errno = EPIPE; return -1; }
        p += (size_t)r;
        n -= (size_t)r;
    }
    return 0;
}

int wire_write_u32(int fd, uint32_t value) {
    uint32_t net = htonl(value);
    return write_full(fd, &net, sizeof(net));
}

int wire_read_u32(int fd, uint32_t *value) {
    uint32_t net;
    if (read_full(fd, &net, sizeof(net)) != 0) return -1;
    *value = ntohl(net);
    return 0;
}

int wire_send_array(int fd, const int *a, size_t n) {
    if (n > 0xFFFFFFFFu) { errno = EOVERFLOW; return -1; }
    if (wire_write_u32(fd, (uint32_t)n) != 0) return -1;
    if (n == 0) return 0;
    /* Host-endian payload; full portability would convert element-wise here. */
    return write_full(fd, a, n * sizeof(int));
}

int wire_recv_array(int fd, int **out, size_t *out_n) {
    uint32_t count;
    if (wire_read_u32(fd, &count) != 0) return -1;
    if (count == 0) { *out = NULL; *out_n = 0; return 0; }

    int *buf = malloc((size_t)count * sizeof(int));
    if (!buf) { errno = ENOMEM; return -1; }
    if (read_full(fd, buf, (size_t)count * sizeof(int)) != 0) {
        int saved = errno;
        free(buf);
        errno = saved;
        return -1;
    }
    *out   = buf;
    *out_n = count;
    return 0;
}
