// nc: a byte pipe between stdin/stdout and a TCP or UDP socket (task 8.4).
// See nc_args.h for the usage. At EOF on stdin a TCP connection is
// half-closed and nc keeps printing what the peer sends until it closes.
// The command line is parsed in nc_args.c.
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "nc_args.h"

#define CHUNK 1024

static nc_args_t args;

static const char *proto_name(void)
{
    return args.udp ? "udp" : "tcp";
}

static const char *addr_text(const struct sockaddr *sa, char *buf, size_t size)
{
    const void *a = sa->sa_family == AF_INET6 ? (const void *)&((const struct sockaddr_in6 *)sa)->sin6_addr
                                              : (const void *)&((const struct sockaddr_in *)sa)->sin_addr;
    if (inet_ntop(sa->sa_family, a, buf, (socklen_t)size) == NULL)
        snprintf(buf, size, "?");
    return buf;
}

static int addr_port(const struct sockaddr *sa)
{
    return ntohs(sa->sa_family == AF_INET6 ? ((const struct sockaddr_in6 *)sa)->sin6_port
                                           : ((const struct sockaddr_in *)sa)->sin_port);
}

static void set_blocking(int fd, int blocking)
{
    int fl = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, blocking ? (fl & ~O_NONBLOCK) : (fl | O_NONBLOCK));
}

// Write all of buf to fd; 0 or -1 (errno set).
static int write_all(int fd, const char *buf, size_t n, int is_socket)
{
    while (n > 0) {
        ssize_t w = is_socket ? send(fd, buf, n, 0) : write(fd, buf, n);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        buf += w;
        n -= (size_t)w;
    }
    return 0;
}

// --- connecting

// A socket connected to ai, or -1 with errno set. Gives up after timeout_s
// seconds (0: waits for the stack's own answer).
static int connect_to(const struct addrinfo *ai, int timeout_s)
{
    int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (fd < 0)
        return -1;
    set_blocking(fd, 0);
    int err = 0;
    if (connect(fd, ai->ai_addr, ai->ai_addrlen) != 0) {
        err = errno;
        if (err == EINPROGRESS) {
            struct pollfd p = { .fd = fd, .events = POLLOUT };
            int r = poll(&p, 1, timeout_s > 0 ? timeout_s * 1000 : -1);
            if (r == 0) {
                err = ETIMEDOUT;
            } else if (r < 0) {
                err = errno;
            } else {
                socklen_t len = sizeof err;
                if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) != 0)
                    err = errno;
                else if (err == ECONNRESET)
                    err = ECONNREFUSED;   // lwIP: a reset answering the SYN; Unix: refused
            }
        }
    }
    if (err != 0) {
        close(fd);
        errno = err;
        return -1;
    }
    set_blocking(fd, 1);
    return fd;
}

static int lookup(const char *host, const char *port, int socktype, struct addrinfo **list)
{
    struct addrinfo hints;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = args.family == 4 ? AF_INET : args.family == 6 ? AF_INET6 : AF_UNSPEC;
    hints.ai_socktype = socktype;
    hints.ai_flags = AI_NUMERICSERV;
    int g = getaddrinfo(host, port, &hints, list);
    if (g != 0)
        fprintf(stderr, "nc: %s: %s\n", host, gai_strerror(g));
    return g;
}

// TCP connect, trying each address in turn: the fd, or -1 after printing why.
static int tcp_connect(const char *host, int port)
{
    char service[8];
    snprintf(service, sizeof service, "%d", port);
    struct addrinfo *list;
    if (lookup(host, service, SOCK_STREAM, &list) != 0)
        return -1;
    int fd = -1, err = 0;
    for (const struct addrinfo *ai = list; ai != NULL && fd < 0; ai = ai->ai_next) {
        fd = connect_to(ai, args.timeout);
        err = errno;
    }
    freeaddrinfo(list);
    if (fd < 0) {
        if (args.verbose || !args.scan)
            fprintf(stderr, "nc: connect to %s port %d (tcp) failed: %s\n", host, port, strerror(err));
    } else if (args.verbose) {
        fprintf(stderr, "Connection to %s port %d [tcp] succeeded!\n", host, port);
    }
    return fd;
}

static int udp_connect(const char *host, int port)
{
    char service[8];
    snprintf(service, sizeof service, "%d", port);
    struct addrinfo *list;
    if (lookup(host, service, SOCK_DGRAM, &list) != 0)
        return -1;
    int fd = socket(list->ai_family, SOCK_DGRAM, 0);
    if (fd >= 0 && connect(fd, list->ai_addr, list->ai_addrlen) != 0) {
        close(fd);
        fd = -1;
    }
    if (fd < 0)
        fprintf(stderr, "nc: connect to %s port %d (udp) failed: %s\n", host, port, strerror(errno));
    freeaddrinfo(list);
    return fd;
}

// --- listening

// One TCP connection (or the first UDP datagram, written to stdout and the
// socket connected to its sender). The fd, or -1 after printing why.
static int listen_for(int port)
{
    int family = args.family == 6 ? AF_INET6 : AF_INET;
    struct sockaddr_storage ss;
    memset(&ss, 0, sizeof ss);
    socklen_t len;
    if (family == AF_INET6) {
        struct sockaddr_in6 *s = (struct sockaddr_in6 *)&ss;
        s->sin6_len = sizeof *s;
        s->sin6_family = AF_INET6;
        s->sin6_port = htons((uint16_t)port);
        len = sizeof *s;
    } else {
        struct sockaddr_in *s = (struct sockaddr_in *)&ss;
        s->sin_len = sizeof *s;
        s->sin_family = AF_INET;
        s->sin_port = htons((uint16_t)port);
        s->sin_addr.s_addr = htonl(INADDR_ANY);
        len = sizeof *s;
    }
    int fd = socket(family, args.udp ? SOCK_DGRAM : SOCK_STREAM, 0);
    int one = 1;
    if (fd >= 0)
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (fd < 0 || bind(fd, (struct sockaddr *)&ss, len) != 0 || (!args.udp && listen(fd, 1) != 0)) {
        fprintf(stderr, "nc: bind to port %d failed: %s\n", port, strerror(errno));
        if (fd >= 0)
            close(fd);
        return -1;
    }
    if (args.verbose)
        fprintf(stderr, "Listening on port %d (%s)\n", port, proto_name());

    if (args.timeout > 0) {
        struct pollfd p = { .fd = fd, .events = POLLIN };
        int r = poll(&p, 1, args.timeout * 1000);
        if (r <= 0) {
            if (r == 0)
                fprintf(stderr, "nc: timed out waiting for a connection\n");
            else
                fprintf(stderr, "nc: poll: %s\n", strerror(errno));
            close(fd);
            return -1;
        }
    }
    struct sockaddr_storage peer;
    socklen_t peer_len = sizeof peer;
    char text[INET6_ADDRSTRLEN];
    if (args.udp) {
        char buf[CHUNK + 1];
        ssize_t n = recvfrom(fd, buf, CHUNK, 0, (struct sockaddr *)&peer, &peer_len);
        if (n < 0 || connect(fd, (struct sockaddr *)&peer, peer_len) != 0 ||
            write_all(1, buf, (size_t)n, 0) != 0) {
            fprintf(stderr, "nc: receive: %s\n", strerror(errno));
            close(fd);
            return -1;
        }
    } else {
        int conn = accept(fd, (struct sockaddr *)&peer, &peer_len);
        close(fd);
        if (conn < 0) {
            fprintf(stderr, "nc: accept: %s\n", strerror(errno));
            return -1;
        }
        fd = conn;
    }
    if (args.verbose)
        fprintf(stderr, "Connection received on %s %d\n", addr_text((struct sockaddr *)&peer, text, sizeof text),
                addr_port((struct sockaddr *)&peer));
    return fd;
}

// --- the data loop

// What is waiting on stdin, sent before nc ends: a peer that half-closed
// (it had nothing to send, e.g. an empty stdin) still gets our side.
static void send_pending_stdin(int fd)
{
    char buf[CHUNK];
    struct pollfd p = { .fd = 0, .events = POLLIN };
    while (poll(&p, 1, 0) > 0 && (p.revents & POLLIN)) {
        ssize_t n = read(0, buf, sizeof buf);
        if (n <= 0 || write_all(fd, buf, (size_t)n, 1) != 0)
            return;
    }
}

// Copy stdin to the socket and the socket to stdout. Exit status.
static int pump(int fd)
{
    struct pollfd p[2] = { { .fd = fd, .events = POLLIN }, { .fd = 0, .events = POLLIN } };
    int stdin_open = 1;
    char buf[CHUNK];
    for (;;) {
        int r = poll(p, stdin_open ? 2 : 1, args.timeout > 0 ? args.timeout * 1000 : -1);
        if (r < 0) {
            if (errno == EINTR)
                continue;
            fprintf(stderr, "nc: poll: %s\n", strerror(errno));
            return 1;
        }
        if (r == 0)
            return 0;   // idle for -w seconds
        if (p[0].revents & (POLLIN | POLLHUP | POLLERR)) {
            ssize_t n = recv(fd, buf, sizeof buf, 0);
            if (n < 0) {
                fprintf(stderr, "nc: recv: %s\n", strerror(errno));
                return 1;
            }
            if (n == 0) {
                if (stdin_open)
                    send_pending_stdin(fd);
                return 0;
            }
            if (write_all(1, buf, (size_t)n, 0) != 0) {
                fprintf(stderr, "nc: write: %s\n", strerror(errno));
                return 1;
            }
        }
        if (stdin_open && (p[1].revents & (POLLIN | POLLHUP))) {
            ssize_t n = read(0, buf, sizeof buf);
            if (n < 0) {
                fprintf(stderr, "nc: read: %s\n", strerror(errno));
                return 1;
            }
            if (n == 0) {
                stdin_open = 0;
                if (!args.udp)
                    shutdown(fd, SHUT_WR);
            } else if (write_all(fd, buf, (size_t)n, 1) != 0) {
                fprintf(stderr, "nc: send: %s\n", strerror(errno));
                return 1;
            }
        }
    }
}

int main(int argc, char **argv)
{
    if (nc_parse_args(argc, argv, &args) != 0) {
        fputs(NC_USAGE, stderr);
        return 2;
    }
    if (args.scan) {
        int open_ports = 0;
        for (int port = args.port_lo; port <= args.port_hi; port++) {
            int fd = tcp_connect(args.host, port);
            if (fd >= 0) {
                close(fd);
                open_ports++;
            }
        }
        return open_ports > 0 ? 0 : 1;
    }
    int fd = args.listen ? listen_for(args.port_lo)
                         : args.udp ? udp_connect(args.host, args.port_lo)
                                    : tcp_connect(args.host, args.port_lo);
    if (fd < 0)
        return 1;
    int status = pump(fd);
    close(fd);
    return status;
}
