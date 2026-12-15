// net_util: the socket helpers the network programs share (16.26a).
#ifndef NET_UTIL_H
#define NET_UTIL_H

#include <stdbool.h>
#include <stdint.h>
#include <netdb.h>

// A blocking socket connected to ai, or -1 with errno set. Waits at most timeout_ms
// (-1: as long as the stack takes) -> ETIMEDOUT; gives up when cancel_fd (-1: none)
// becomes readable -> ECANCELED (the byte stays unread: the caller drains it). A reset
// answering the SYN is reported as ECONNREFUSED.
int net_connect_to(const struct addrinfo *ai, int timeout_ms, int cancel_fd);

// A nonblocking IPv4 TCP socket listening on port of every address (SO_REUSEADDR), or -1
// with errno set.
int net_listen_tcp(int port, int backlog);

// The next connection on listener as a nonblocking socket, the peer's address as text in
// ip ("?" if unknown) and in host order in *addr; -1 with errno (EAGAIN: none waiting).
int net_accept(int listener, char ip[16], uint32_t *addr);

// Set or clear O_NONBLOCK: 0, or -1 with errno.
int net_set_blocking(int fd, bool blocking);

// A monotonic clock in milliseconds (wraps after ~49 days; compare with (int32_t)(a - b)).
uint32_t net_now_ms(void);

#endif
