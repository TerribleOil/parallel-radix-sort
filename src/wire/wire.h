#ifndef RADIXSORT_WIRE_WIRE_H
#define RADIXSORT_WIRE_WIRE_H

#include <stddef.h>
#include <stdint.h>

/*
 * Reliable framed I/O shared by the message-passing backends (pipes, sockets).
 * Every function works on a single byte-stream file descriptor -- an anonymous
 * pipe end or a connected TCP socket, both ordinary fds -- so one implementation
 * serves both transports.
 *
 * Wire format:
 *   scalar : one uint32 in network byte order
 *   array  : [uint32 count, network order] [count * int32 payload, host order]
 *
 * The count header is portable; the payload is host-endian. That is sound for
 * same-architecture peers, which is the contract here (localhost). The single
 * place to add full endianness portability is the payload transfer in
 * wire_send_array / wire_recv_array; it is marked in the source.
 *
 * Contract: these functions never call exit() and never print. They return 0
 * on success and -1 on failure with errno set; a premature peer close reports
 * EPIPE. Short reads/writes are handled internally and EINTR is retried.
 */

/* Transfer one 32-bit scalar in network byte order. */
int wire_write_u32(int fd, uint32_t value);
int wire_read_u32 (int fd, uint32_t *value);

/* Send count as a u32 header, then count ints of payload. n must fit in u32. */
int wire_send_array(int fd, const int *a, size_t n);

/*
 * Receive a framed array. On success *out points to a freshly malloc'd buffer
 * (NULL when count is 0) that the caller frees, and *out_n holds the count.
 */
int wire_recv_array(int fd, int **out, size_t *out_n);

#endif /* RADIXSORT_WIRE_WIRE_H */
