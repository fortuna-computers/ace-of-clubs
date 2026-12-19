// gemini: lookup, connect with timeout, TLS, request, header, body.
#include "gemini_net.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include <net_util.h>

#define CONNECT_MS 10000
#define SILENCE_MS 30000
#define SLICE_MS 100
#define REQUEST_MAX 1024
#define HEADER_MAX (2 + 1 + GEMINI_META_MAX + 2)

#define E_CANCELLED (-2)

// Drop what is waiting on fd, without waiting.
static void drain(int fd)
{
    char junk[64];
    struct pollfd p = { .fd = fd, .events = POLLIN };
    while (poll(&p, 1, 0) > 0 && (p.revents & POLLIN) && read(fd, junk, sizeof junk) > 0)
        ;
}

static void fail(char *err, size_t size, const char *host, const char *why)
{
    snprintf(err, size, "%s: %s", host, why);
}

// Send all of buf on the (nonblocking) TLS fd, waiting for room. 0, -1 (errno) or E_CANCELLED.
static int send_all(int fd, const char *buf, size_t n, int cancel_fd)
{
    uint32_t start = net_now_ms();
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
        struct pollfd p[2] = { { .fd = fd, .events = POLLOUT }, { .fd = cancel_fd, .events = POLLIN } };
        if (poll(p, cancel_fd >= 0 ? 2 : 1, SLICE_MS) > 0 && cancel_fd >= 0 && (p[1].revents & POLLIN)) {
            drain(cancel_fd);
            return E_CANCELLED;
        }
        if ((int32_t)(net_now_ms() - start) > SILENCE_MS) {
            errno = ETIMEDOUT;
            return -1;
        }
    }
    return 0;
}

// One read: waits in slices, since a TLS record may hold more than the socket shows.
// Returns the bytes read, 0 at the end, -1 (errno, ETIMEDOUT after the silence) or E_CANCELLED.
static ssize_t recv_some(int fd, char *buf, size_t n, int cancel_fd)
{
    uint32_t start = net_now_ms();
    for (;;) {
        ssize_t got = recv(fd, buf, n, 0);
        if (got >= 0)
            return got;
        if (errno == EINTR)
            continue;
        if (errno != EAGAIN && errno != EWOULDBLOCK)
            return -1;
        struct pollfd p[2] = { { .fd = fd, .events = POLLIN }, { .fd = cancel_fd, .events = POLLIN } };
        if (poll(p, cancel_fd >= 0 ? 2 : 1, SLICE_MS) > 0 && cancel_fd >= 0 && (p[1].revents & POLLIN)) {
            drain(cancel_fd);
            return E_CANCELLED;
        }
        if ((int32_t)(net_now_ms() - start) > SILENCE_MS) {
            errno = ETIMEDOUT;
            return -1;
        }
    }
}

// Connect to the first address of u that answers: the fd, E_CANCELLED, or -1 (errno).
static int connect_host(const gemini_url_t *u, int cancel_fd, char *err, size_t err_size)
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
        fd = net_connect_to(ai, CONNECT_MS, cancel_fd);
        saved = errno;
        if (fd < 0 && saved == ECANCELED) {
            drain(cancel_fd);
            fd = E_CANCELLED;
        }
    }
    freeaddrinfo(list);
    if (fd < 0) {
        fail(err, err_size, u->host, saved == ETIMEDOUT ? "timed out" : strerror(saved));
        return -1;
    }
    return fd;
}

int gemini_fetch(const gemini_url_t *u, int cancel_fd, gemini_trust_t trust, void *tctx,
                 gemini_sink_t sink, void *ctx, gemini_resp_t *r, char *err, size_t err_size)
{
    memset(r, 0, sizeof *r);
    char request[REQUEST_MAX + 64];
    size_t need = gemini_url_format(u, request, sizeof request - 2);
    if (need > REQUEST_MAX) {
        fail(err, err_size, u->host, "URL too long");
        return -1;
    }
    request[need++] = '\r';
    request[need++] = '\n';
    char hostport[270];
    snprintf(hostport, sizeof hostport, "%s:%d", u->host, u->port);

    int fd = connect_host(u, cancel_fd, err, err_size);
    if (fd == E_CANCELLED)
        return GEMINI_CANCELLED;
    if (fd < 0)
        return -1;

    // The handshake blocks (Ctrl-C and kill reach it); the receive timeout bounds it.
    struct timeval tv = { .tv_sec = CONNECT_MS / 1000 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    ace_tls_opts_t opts = { .hostname = u->host, .flags = ACE_TLS_NO_VERIFY };
    char why[128] = "";
    if (ace_tls_start(fd, &opts, why, sizeof why) != 0) {
        char msg[192];
        snprintf(msg, sizeof msg, "TLS: %s", why[0] != '\0' ? why : errno == ETIMEDOUT ? "timed out" : strerror(errno));
        fail(err, err_size, u->host, msg);
        close(fd);
        return -1;
    }
    net_set_blocking(fd, false);
    ace_tls_info(fd, &r->tls);

    int status = GEMINI_OK;
    if (trust != NULL && trust(tctx, hostport, &r->tls) != 0) {
        close(fd);
        return GEMINI_UNTRUSTED;
    }
    int w = send_all(fd, request, need, cancel_fd);
    if (w == E_CANCELLED) {
        close(fd);
        return GEMINI_CANCELLED;
    }
    if (w < 0) {
        fail(err, err_size, u->host, errno == ETIMEDOUT ? "timed out" : strerror(errno));
        close(fd);
        return -1;
    }

    // The header: up to its CRLF, within HEADER_MAX bytes. What follows in the same read is body.
    char head[HEADER_MAX + 4096];
    size_t have = 0;
    char *crlf = NULL;
    while (crlf == NULL) {
        size_t room = sizeof head - have;
        if (have >= HEADER_MAX || room == 0)
            break;
        ssize_t got = recv_some(fd, head + have, room, cancel_fd);
        if (got == E_CANCELLED) {
            close(fd);
            return GEMINI_CANCELLED;
        }
        if (got < 0) {
            fail(err, err_size, u->host, errno == ETIMEDOUT ? "timed out" : strerror(errno));
            close(fd);
            return -1;
        }
        if (got == 0)
            break;
        size_t from = have > 0 ? have - 1 : 0;
        have += (size_t)got;
        for (size_t i = from; i + 1 < have; i++)
            if (head[i] == '\r' && head[i + 1] == '\n') {
                crlf = head + i;
                break;
            }
    }
    int st;
    if (crlf == NULL || (size_t)(crlf - head) + 2 > HEADER_MAX ||
        gemini_header_parse(head, (size_t)(crlf - head), &st, r->meta, sizeof r->meta) != 0) {
        fail(err, err_size, u->host, "bad response header");
        close(fd);
        return -1;
    }
    r->status = st;
    if (st < 20 || st > 29 || sink == NULL) {
        close(fd);
        return GEMINI_OK;
    }

    const char *body = crlf + 2;
    size_t n = (size_t)(head + have - body);
    for (;;) {
        if (n > 0) {
            int s = sink(ctx, body, n);
            if (s < 0) {
                fail(err, err_size, u->host, strerror(errno));
                status = -1;
                break;
            }
            if (s > 0)
                break;
        }
        ssize_t got = recv_some(fd, head, sizeof head, cancel_fd);
        if (got == E_CANCELLED) {
            status = GEMINI_CANCELLED;
            break;
        }
        if (got < 0) {
            // A server that closes without a TLS close_notify is common in Gemini: whatever
            // came is the page. Anything else is an error.
            if (errno == ETIMEDOUT) {
                fail(err, err_size, u->host, "timed out");
                status = -1;
            }
            break;
        }
        if (got == 0)
            break;
        body = head;
        n = (size_t)got;
    }
    close(fd);
    return status;
}

int gemini_mem_sink(void *ctx, const char *data, size_t n)
{
    gemini_mem_t *m = ctx;
    size_t room = GEMINI_BODY_MAX - m->len;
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
