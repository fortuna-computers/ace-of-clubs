// gopher: lookup, connect with timeout, request, read.
#include "gopher_net.h"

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

#define CONNECT_MS 10000
#define SILENCE_MS 30000

#define E_CANCELLED (-2)

static void set_blocking(int fd, int blocking)
{
    int fl = fcntl(fd, F_GETFL, 0);
    fcntl(fd, F_SETFL, blocking ? (fl & ~O_NONBLOCK) : (fl | O_NONBLOCK));
}

// Drop what is waiting on fd, without waiting.
static void drain(int fd)
{
    char junk[64];
    struct pollfd p = { .fd = fd, .events = POLLIN };
    while (poll(&p, 1, 0) > 0 && (p.revents & POLLIN) && read(fd, junk, sizeof junk) > 0)
        ;
}

// Wait for events on sock for up to ms, also for a key on cancel_fd. 1 ready,
// 0 timed out, E_CANCELLED, or -1 (errno).
static int wait_for(int sock, short events, int cancel_fd, int ms)
{
    struct pollfd p[2] = { { .fd = sock, .events = events }, { .fd = cancel_fd, .events = POLLIN } };
    int r;
    do {
        r = poll(p, cancel_fd >= 0 ? 2 : 1, ms);
    } while (r < 0 && errno == EINTR);
    if (r <= 0)
        return r;
    if (cancel_fd >= 0 && (p[1].revents & POLLIN)) {
        drain(cancel_fd);
        return E_CANCELLED;
    }
    return 1;
}

// A connected socket, or -1 with errno set (ETIMEDOUT), or E_CANCELLED.
static int connect_to(const struct addrinfo *ai, int cancel_fd)
{
    int fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
    if (fd < 0)
        return -1;
    set_blocking(fd, 0);
    int err = 0;
    if (connect(fd, ai->ai_addr, ai->ai_addrlen) != 0) {
        err = errno;
        if (err == EINPROGRESS) {
            int r = wait_for(fd, POLLOUT, cancel_fd, CONNECT_MS);
            if (r == E_CANCELLED) {
                close(fd);
                return E_CANCELLED;
            }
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
    return fd;
}

static void fail(char *err, size_t size, const char *host, const char *why)
{
    snprintf(err, size, "%s: %s", host, why);
}

// Send all of buf on fd (non-blocking), waiting for room.
static int send_all(int fd, const char *buf, size_t n, int cancel_fd)
{
    while (n > 0) {
        ssize_t w = send(fd, buf, n, 0);
        if (w >= 0) {
            buf += w;
            n -= (size_t)w;
            continue;
        }
        if (errno == EINTR)
            continue;
        if (errno != EAGAIN && errno != EWOULDBLOCK)
            return -1;
        int r = wait_for(fd, POLLOUT, cancel_fd, SILENCE_MS);
        if (r == E_CANCELLED)
            return E_CANCELLED;
        if (r == 0)
            errno = ETIMEDOUT;
        if (r <= 0)
            return -1;
    }
    return 0;
}

int gopher_fetch(const gopher_url_t *u, int cancel_fd, gopher_sink_t sink, void *ctx, char *err, size_t err_size)
{
    char service[8];
    snprintf(service, sizeof service, "%d", u->port);
    struct addrinfo hints, *list;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICSERV;
    int g = getaddrinfo(u->host, service, &hints, &list);
    if (g != 0) {
        fail(err, err_size, u->host, gai_strerror(g));
        return -1;
    }
    int fd = -1, saved = 0;
    for (const struct addrinfo *ai = list; ai != NULL && fd < 0; ai = ai->ai_next) {
        fd = connect_to(ai, cancel_fd);
        saved = errno;
        if (fd == E_CANCELLED) {
            freeaddrinfo(list);
            return 1;
        }
    }
    freeaddrinfo(list);
    if (fd < 0) {
        fail(err, err_size, u->host, saved == ETIMEDOUT ? "timed out" : strerror(saved));
        return -1;
    }

    // selector [TAB query] CR LF
    char request[GOPHER_SEL_MAX + GOPHER_QUERY_MAX + 4];
    int n = snprintf(request, sizeof request, "%s%s%s\r\n", u->selector, u->has_query ? "\t" : "", u->has_query ? u->query : "");
    int status = 0;
    int r = send_all(fd, request, (size_t)n, cancel_fd);
    if (r == E_CANCELLED) {
        status = 1;
    } else if (r < 0) {
        fail(err, err_size, u->host, errno == ETIMEDOUT ? "timed out" : strerror(errno));
        status = -1;
    }
    char chunk[1024];
    while (status == 0) {
        r = wait_for(fd, POLLIN, cancel_fd, SILENCE_MS);
        if (r == E_CANCELLED) {
            status = 1;
        } else if (r == 0) {
            fail(err, err_size, u->host, "timed out");
            status = -1;
        } else if (r < 0) {
            fail(err, err_size, u->host, strerror(errno));
            status = -1;
        } else {
            ssize_t got = recv(fd, chunk, sizeof chunk, 0);
            if (got < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR))
                continue;
            if (got < 0) {
                fail(err, err_size, u->host, strerror(errno));
                status = -1;
            } else if (got == 0) {
                break;
            } else {
                int s = sink(ctx, chunk, (size_t)got);
                if (s < 0) {
                    fail(err, err_size, u->host, strerror(errno));
                    status = -1;
                } else if (s > 0) {
                    break;
                }
            }
        }
    }
    close(fd);
    return status;
}

int gopher_mem_sink(void *ctx, const char *data, size_t n)
{
    gopher_mem_t *m = ctx;
    size_t room = GOPHER_ITEM_MAX - m->len;
    int stop = 0;
    if (n > room) {
        n = room;
        m->truncated = 1;
        stop = 1;
    }
    if (m->len + n > m->cap) {
        size_t cap = m->cap ? m->cap : 4096;
        while (cap < m->len + n)
            cap *= 2;
        char *p = realloc(m->p, cap);
        if (p == NULL) {
            errno = ENOMEM;
            return -1;
        }
        m->p = p;
        m->cap = cap;
    }
    memcpy(m->p + m->len, data, n);
    m->len += n;
    if (m->progress != NULL)
        m->progress(m->progress_ctx, m->len);
    return stop;
}
