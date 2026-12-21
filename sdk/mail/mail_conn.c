// Connection layer for the mail clients: see mail_conn.h.
#include "mail_conn.h"

#include <ace/tls.h>
#include <errno.h>
#include <netdb.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "net_util.h"

int mbuf_append(mbuf_t *b, const char *data, size_t n)
{
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap != 0 ? b->cap : 256;
        while (cap < b->len + n + 1)
            cap *= 2;
        char *p = realloc(b->p, cap);
        if (p == NULL) {
            errno = ENOMEM;
            return -1;
        }
        b->p = p;
        b->cap = cap;
    }
    memcpy(b->p + b->len, data, n);
    b->len += n;
    b->p[b->len] = '\0';
    return 0;
}

void mbuf_free(mbuf_t *b)
{
    free(b->p);
    memset(b, 0, sizeof *b);
}

bool mconn_implicit_tls(const mail_server_t *s)
{
    return s->port == 993 || s->port == 465 || s->port == 563;
}

static void why_set(char *why, size_t len, const char *fmt, const char *a, const char *b)
{
    if (why != NULL && len > 0)
        snprintf(why, len, fmt, a, b);
}

static int tls_up(mconn_t *c, const mail_server_t *s, char *why, size_t whylen)
{
    ace_tls_opts_t opts = { .hostname = s->host, .ca_file = NULL, .flags = 0 };
    char reason[128] = "";
    if (ace_tls_start(c->fd, &opts, reason, sizeof reason) != 0) {
        int e = errno == ETIMEDOUT ? ETIMEDOUT : EPROTO;
        why_set(why, whylen, "%s: TLS: %s", s->host, reason[0] != '\0' ? reason : strerror(errno));
        errno = e;
        return -1;
    }
    c->tls = true;
    return 0;
}

int mconn_open(mconn_t *c, const mail_server_t *s, char *why, size_t whylen)
{
    memset(c, 0, sizeof *c);
    c->fd = -1;
    c->timeout_ms = s->timeout_ms;
    c->cancel_fd = s->cancel_fd;
    char service[8];
    snprintf(service, sizeof service, "%d", s->port);
    struct addrinfo hints = { .ai_family = AF_INET, .ai_socktype = SOCK_STREAM, .ai_flags = AI_NUMERICSERV };
    struct addrinfo *list = NULL;
    if (getaddrinfo(s->host, service, &hints, &list) != 0 || list == NULL) {
        why_set(why, whylen, "%s: cannot resolve the host name%s", s->host, "");
        errno = EHOSTUNREACH;
        return -1;
    }
    int saved = ECONNREFUSED;
    for (struct addrinfo *ai = list; ai != NULL && c->fd < 0; ai = ai->ai_next) {
        c->fd = net_connect_to(ai, s->timeout_ms > 0 ? s->timeout_ms : -1, s->cancel_fd);
        if (c->fd < 0) {
            saved = errno;
            if (saved == ECANCELED)
                break;
        }
    }
    freeaddrinfo(list);
    if (c->fd < 0) {
        why_set(why, whylen, "%s: %s", s->host, strerror(saved));
        errno = saved;
        return -1;
    }
    if (mconn_implicit_tls(s) && tls_up(c, s, why, whylen) != 0) {
        int e = errno;
        mconn_close(c);
        errno = e;
        return -1;
    }
    return 0;
}

int mconn_starttls(mconn_t *c, const mail_server_t *s, char *why, size_t whylen)
{
    if (c->in_pos != c->in_len) {
        why_set(why, whylen, "%s: data after the STARTTLS reply%s", s->host, "");
        errno = EPROTO;
        return -1;
    }
    return tls_up(c, s, why, whylen);
}

// Waits until the descriptor is readable: 0, or -1 with ETIMEDOUT / ECANCELED.
static int wait_readable(mconn_t *c)
{
    struct pollfd p[2] = { { .fd = c->fd, .events = POLLIN }, { .fd = c->cancel_fd, .events = POLLIN } };
    int r;
    do
        r = poll(p, 2, c->timeout_ms > 0 ? c->timeout_ms : -1);
    while (r < 0 && errno == EINTR);
    if (r < 0)
        return -1;
    if (r == 0) {
        errno = ETIMEDOUT;
        return -1;
    }
    if (p[1].revents & POLLIN) {
        errno = ECANCELED;
        return -1;
    }
    return 0;
}

// Fills the read-ahead with at least one byte.
static int fill(mconn_t *c)
{
    for (;;) {
        if (wait_readable(c) != 0)
            return -1;
        // MSG_DONTWAIT: with TLS poll can say readable while only part of a record has come
        ssize_t r = recv(c->fd, c->in, sizeof c->in, MSG_DONTWAIT);
        if (r > 0) {
            c->in_pos = 0;
            c->in_len = (size_t)r;
            return 0;
        }
        if (r == 0) {
            errno = EIO;
            return -1;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
            continue;
        if (errno == ECONNRESET || errno == ENOTCONN || errno == EPIPE)
            errno = EIO;
        return -1;
    }
}

int mconn_getline(mconn_t *c, mbuf_t *b, size_t max)
{
    for (;;) {
        if (c->in_pos == c->in_len && fill(c) != 0)
            return -1;
        char *start = c->in + c->in_pos;
        size_t avail = c->in_len - c->in_pos;
        char *nl = memchr(start, '\n', avail);
        size_t n = nl != NULL ? (size_t)(nl - start) + 1 : avail;
        if (b->len + n > max) {
            errno = EMSGSIZE;
            return -1;
        }
        if (mbuf_append(b, start, n) != 0)
            return -1;
        c->in_pos += n;
        if (nl != NULL)
            return 0;
    }
}

int mconn_read(mconn_t *c, mbuf_t *b, size_t n)
{
    while (n > 0) {
        if (c->in_pos == c->in_len && fill(c) != 0)
            return -1;
        size_t take = c->in_len - c->in_pos;
        if (take > n)
            take = n;
        if (b != NULL && mbuf_append(b, c->in + c->in_pos, take) != 0)
            return -1;
        c->in_pos += take;
        n -= take;
    }
    return 0;
}

int mconn_read_raw(mconn_t *c, char *out, size_t n)
{
    while (n > 0) {
        if (c->in_pos == c->in_len && fill(c) != 0)
            return -1;
        size_t take = c->in_len - c->in_pos;
        if (take > n)
            take = n;
        memcpy(out, c->in + c->in_pos, take);
        c->in_pos += take;
        out += take;
        n -= take;
    }
    return 0;
}

int mconn_send(mconn_t *c, const char *data, size_t n)
{
    while (n > 0) {
        ssize_t w = send(c->fd, data, n, MSG_NOSIGNAL);
        if (w < 0) {
            if (errno == EINTR)
                continue;
            if (errno == ECONNRESET || errno == EPIPE || errno == ENOTCONN)
                errno = EIO;
            return -1;
        }
        data += w;
        n -= (size_t)w;
    }
    return 0;
}

void mconn_close(mconn_t *c)
{
    if (c->fd >= 0)
        close(c->fd);
    c->fd = -1;
}
