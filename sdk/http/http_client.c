// Blocking HTTP client (task 14.3b): moved out of fetch.c. See http_client.h.
#include "http_client.h"

#include <ace/tls.h>
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "net_util.h"
#include "url.h"

#define CONNECT_MS 10000   // a dead host fails after this long
#define MAX_HEADERS 64
#define HEAD_MAX   8192

typedef struct {
    const http_req *rq;
    char *err;
    size_t err_size;
    int fail_errno;                 // set with fail(): the errno to return
    const char *send_headers[MAX_HEADERS];   // still sent: a redirect to another origin drops some
    int nheaders;
    char final_url[URL_HOST_MAX + URL_TARGET_MAX + 32];
    // what the last response said
    int redirect;                   // a redirect to follow: location below
    int status;
    char location[HTTP_LOCATION_MAX];
    int aborted;                    // a callback said -1
    char setcookie[4200];           // a Set-Cookie value being handed to the jar
    char cookie_hdr[4200];          // "Cookie: ..." of the current hop
} run_t;

// Records the failure (the message goes to the caller's err) and returns -1.
static int fail(run_t *c, int e, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

static int fail(run_t *c, int e, const char *fmt, ...)
{
    c->fail_errno = e;
    if (c->err != NULL && c->err_size > 0) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(c->err, c->err_size, fmt, ap);
        va_end(ap);
    }
    return -1;
}

static void trace(const run_t *c, const char *prefix, const char *text, size_t len)
{
    if (c->rq->on_trace != NULL)
        c->rq->on_trace(c->rq->user, prefix, text, len);
}

static void tracef(const run_t *c, const char *prefix, const char *fmt, ...) __attribute__((format(printf, 3, 4)));

static void tracef(const run_t *c, const char *prefix, const char *fmt, ...)
{
    if (c->rq->on_trace == NULL)
        return;
    char text[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    trace(c, prefix, text, strlen(text));
}

// --- connection (the only place that touches the socket)

static int conn_send(int fd, const char *buf, size_t n)
{
    while (n > 0) {
        ssize_t w = send(fd, buf, n, 0);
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

// Waits until fd can be read; with a cancel fd, also for it. 0, or -1 with errno
// (ECANCELED when the cancel fd became readable).
static int wait_readable(int fd, int cancel_fd)
{
    struct pollfd p[2] = { { .fd = fd, .events = POLLIN }, { .fd = cancel_fd, .events = POLLIN } };
    int r;
    do
        r = poll(p, 2, -1);
    while (r < 0 && errno == EINTR);
    if (r < 0)
        return -1;
    if (p[1].revents & POLLIN) {
        errno = ECANCELED;
        return -1;
    }
    return 0;
}

static ssize_t conn_recv(int fd, int cancel_fd, char *buf, size_t n)
{
    if (cancel_fd >= 0 && wait_readable(fd, cancel_fd) != 0)
        return -1;
    ssize_t r;
    do
        r = recv(fd, buf, n, 0);
    while (r < 0 && errno == EINTR);
    return r;
}

// "* TLS: ..." notes for a verbose client.
static void trace_tls(const run_t *c, int fd)
{
    ace_tls_info_t info;
    if (ace_tls_info(fd, &info) != 0)
        return;
    time_t when = (time_t)info.not_after;
    struct tm tm;
    gmtime_r(&when, &tm);
    tracef(c, "* ", "TLS: %s, %s", info.version, info.cipher);
    tracef(c, "* ", "Certificate: %s, issued by %s, expires %04d-%02d-%02d", info.subject, info.issuer,
           tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    if (!info.verified)
        tracef(c, "* ", "Certificate not verified (-k)");
}

// Upgrades the connection to TLS. A failure is not worth trying the next address for:
// the server answered.
static int tls_start(run_t *c, int fd, const url_t *u)
{
    ace_tls_opts_t opts = { .hostname = u->host, .ca_file = c->rq->cacert,
                            .flags = c->rq->insecure ? ACE_TLS_NO_VERIFY : 0 };
    char why[128] = "";
    if (ace_tls_start(fd, &opts, why, sizeof why) != 0)
        return fail(c, errno == ETIMEDOUT ? ETIMEDOUT : EPROTO, "%s: TLS: %s", u->host,
                    why[0] != '\0' ? why : strerror(errno));
    if (c->rq->on_trace != NULL)
        trace_tls(c, fd);
    return 0;
}

// Looks the host up and connects to the first address that answers: the fd, or -1 (fail() called).
static int conn_open(run_t *c, const url_t *u)
{
    char service[8];
    snprintf(service, sizeof service, "%d", u->port);
    struct addrinfo hints, *list;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_NUMERICSERV;
    int g = getaddrinfo(u->host, service, &hints, &list);
    if (g != 0)
        return fail(c, EHOSTUNREACH, "%s: %s", u->host, gai_strerror(g));
    int fd = -1, e = 0;
    const struct addrinfo *ai;
    for (ai = list; ai != NULL; ai = ai->ai_next) {
        fd = net_connect_to(ai, CONNECT_MS, c->rq->cancel_fd);
        if (fd >= 0)
            break;
        e = errno;
        if (e == ECANCELED)
            break;
    }
    if (fd < 0) {
        freeaddrinfo(list);
        if (e == ECANCELED)
            return fail(c, ECANCELED, "cancelled");
        return fail(c, e, "connect to %s port %d failed: %s", u->host, u->port, strerror(e));
    }
    if (c->rq->on_trace != NULL) {
        char addr[INET6_ADDRSTRLEN] = "?";
        const void *raw = ai->ai_family == AF_INET6 ? (const void *)&((const struct sockaddr_in6 *)ai->ai_addr)->sin6_addr
                                                    : (const void *)&((const struct sockaddr_in *)ai->ai_addr)->sin_addr;
        inet_ntop(ai->ai_family, raw, addr, sizeof addr);
        tracef(c, "* ", "Connected to %s (%s) port %d", u->host, addr, u->port);
    }
    freeaddrinfo(list);
    if (strcmp(u->scheme, "https") == 0 && tls_start(c, fd, u) != 0) {
        close(fd);
        return -1;
    }
    return fd;
}

// --- parser callbacks

static int is_redirect(int status)
{
    return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

static void on_line(void *ctx, const http_resp_t *r, const char *line, size_t len)
{
    run_t *c = ctx;
    trace(c, "< ", line, len);
    static const char sc[] = "Set-Cookie:";
    if (c->rq->jar != NULL && len > sizeof sc - 1 && strncasecmp(line, sc, sizeof sc - 1) == 0 &&
        len - (sizeof sc - 1) < sizeof c->setcookie) {      // a longer one is refused anyway
        memcpy(c->setcookie, line + sizeof sc - 1, len - (sizeof sc - 1));
        c->setcookie[len - (sizeof sc - 1)] = '\0';
        http_jar_set(c->rq->jar, c->final_url, c->setcookie, time(NULL));
    }
    if (c->rq->on_line != NULL)
        c->rq->on_line(c->rq->user, r, line, len);
}

static int on_headers(void *ctx, const http_resp_t *r)
{
    run_t *c = ctx;
    trace(c, "< ", "", 0);
    c->status = r->status;
    c->redirect = c->rq->max_redirects > 0 && is_redirect(r->status) && r->location[0] != '\0';
    if (c->redirect)
        snprintf(c->location, sizeof c->location, "%s", r->location);
    int rc = 0;
    if (c->rq->on_headers != NULL)
        rc = c->rq->on_headers(c->rq->user, r, c->final_url, c->redirect != 0);
    if (rc < 0) {
        c->aborted = 1;
        return -1;
    }
    return c->redirect ? 1 : rc;
}

static int on_body(void *ctx, const char *buf, size_t n)
{
    run_t *c = ctx;
    if (c->rq->on_body != NULL && c->rq->on_body(c->rq->user, buf, n) != 0) {
        c->aborted = 1;
        return -1;
    }
    return 0;
}

// --- one request

enum { HOP_OK, HOP_FAIL, HOP_REDIRECT };

typedef struct {
    const char *method;
    const char *content_type;
    const char *data;           // the body, or NULL
    size_t data_len;
} request_t;

static void trace_request(const run_t *c, const char *req)
{
    for (const char *l = req; *l != '\0';) {
        size_t n = strcspn(l, "\r\n");
        trace(c, "> ", l, n);
        l += n;
        while (*l == '\r' || *l == '\n')
            l++;
    }
    trace(c, "> ", "", 0);      // the blank line that ended the head
}

// Headers that carry credentials or name the old origin; they must not follow
// a redirect to another host, port or scheme (as curl does).
static int origin_bound(const char *h)
{
    static const char *const names[] = { "Authorization", "Cookie", "Host", "Proxy-Authorization" };
    for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
        size_t n = strlen(names[i]);
        if (strncasecmp(h, names[i], n) == 0 && h[n] == ':')
            return 1;
    }
    return 0;
}

static void drop_origin_headers(run_t *c)
{
    int k = 0;
    for (int i = 0; i < c->nheaders; i++)
        if (!origin_bound(c->send_headers[i]))
            c->send_headers[k++] = c->send_headers[i];
    c->nheaders = k;
}

static int hop(run_t *c, const url_t *u, const request_t *rq, http_resp_t *r)
{
    char *head = malloc(HEAD_MAX);
    if (head == NULL) {
        fail(c, ENOMEM, "out of memory");
        return HOP_FAIL;
    }
    // The jar's cookies for this URL, unless the caller sent a Cookie header of their own.
    const char *hdrs[MAX_HEADERS + 1];
    int nh = c->nheaders;
    memcpy(hdrs, c->send_headers, sizeof(const char *) * (size_t)nh);
    if (c->rq->jar != NULL) {
        int has_cookie = 0;
        for (int i = 0; i < nh; i++)
            if (strncasecmp(hdrs[i], "Cookie:", 7) == 0)
                has_cookie = 1;
        int n = has_cookie ? 0 : http_jar_header(c->rq->jar, c->final_url, time(NULL),
                                                 c->cookie_hdr + 8, sizeof c->cookie_hdr - 8);
        if (n > 0) {
            memcpy(c->cookie_hdr, "Cookie: ", 8);
            hdrs[nh++] = c->cookie_hdr;
        }
    }
    int hl = http_request_build(head, HEAD_MAX, rq->method, u, rq->data != NULL ? (long long)rq->data_len : -1,
                                rq->content_type, hdrs, nh);
    if (hl < 0) {
        fail(c, EMSGSIZE, "request too long");
        free(head);
        return HOP_FAIL;
    }
    c->redirect = 0;
    int fd = conn_open(c, u);
    if (fd < 0) {
        free(head);
        return HOP_FAIL;
    }
    if (c->rq->on_trace != NULL) {
        head[hl - 2] = '\0';        // trace the head without its blank line
        trace_request(c, head);
        head[hl - 2] = '\r';
    }
    int rc = HOP_FAIL;
    if (conn_send(fd, head, (size_t)hl) != 0 ||
        (rq->data != NULL && conn_send(fd, rq->data, rq->data_len) != 0)) {
        fail(c, errno, "send: %s", strerror(errno));
        goto out;
    }
    http_cb_t cb = { on_line, on_headers, on_body };
    http_resp_init(r, &cb, c, strcmp(rq->method, "HEAD") == 0);
    char buf[2048];
    for (;;) {
        ssize_t n = conn_recv(fd, c->rq->cancel_fd, buf, sizeof buf);
        if (n < 0) {
            if (errno == ECANCELED)
                fail(c, ECANCELED, "cancelled");
            else
                fail(c, errno, "recv: %s", strerror(errno));
            goto out;
        }
        int st = n == 0 ? http_resp_eof(r) : http_resp_feed(r, buf, (size_t)n);
        if (st == HTTP_DONE)
            break;
        if (st == HTTP_ERROR) {
            if (r->error == HTTP_E_BAD)
                fail(c, EPROTO, "bad response from %s: %s", u->host, r->error_msg);
            else if (r->error == HTTP_E_TRUNCATED)
                fail(c, ECONNRESET, "%s", r->error_msg);
            else
                fail(c, ECANCELED, "%s", "");     // HTTP_E_ABORTED: the callback said why
            goto out;
        }
    }
    rc = c->redirect ? HOP_REDIRECT : HOP_OK;
out:
    close(fd);
    free(head);
    return rc;
}

static int url_problem(run_t *c, int code, const char *text, const url_t *u)
{
    switch (code) {
    case URL_SCHEME: return fail(c, EINVAL, "%s: unsupported scheme", u->scheme);
    case URL_CREDS: return fail(c, EINVAL, "%s: credentials in URLs are not supported", text);
    default: return fail(c, EINVAL, "%s: bad URL", text);
    }
}

int http_run(const http_req *rq, char *err, size_t err_size)
{
    if (err != NULL && err_size > 0)
        err[0] = '\0';
    run_t *c = calloc(1, sizeof *c);
    http_resp_t *resp = malloc(sizeof *resp);
    int result = -1;
    if (c == NULL || resp == NULL) {
        errno = ENOMEM;
        if (err != NULL && err_size > 0)
            snprintf(err, err_size, "out of memory");
        free(c);
        free(resp);
        return -1;
    }
    c->rq = rq;
    c->err = err;
    c->err_size = err_size;
    c->nheaders = rq->nheaders < MAX_HEADERS ? rq->nheaders : MAX_HEADERS;
    if (c->nheaders > 0)
        memcpy(c->send_headers, rq->headers, sizeof(const char *) * (size_t)c->nheaders);

    url_t url;
    int rc = url_parse(rq->url, &url);
    if (rc != URL_OK) {
        url_problem(c, rc, rq->url, &url);
        goto done;
    }
    request_t req = { rq->method, rq->content_type, rq->body, rq->body_len };
    for (int redirects = 0;; redirects++) {
        url_format(&url, c->final_url, sizeof c->final_url);
        int h = hop(c, &url, &req, resp);
        if (h == HOP_REDIRECT) {
            if (redirects == rq->max_redirects) {
                fail(c, ELOOP, "too many redirects");
                break;
            }
            url_t next;
            rc = url_resolve(&url, c->location, &next);
            if (rc != URL_OK) {
                url_problem(c, rc, c->location, &next);
                break;
            }
            if (strcmp(url.scheme, "https") == 0 && strcmp(next.scheme, "http") == 0) {
                fail(c, EPERM, "refusing a redirect from https to http (%s)", c->location);
                break;
            }
            if (strcmp(url.scheme, next.scheme) != 0 || strcmp(url.host, next.host) != 0 ||
                url.port != next.port)
                drop_origin_headers(c);
            if (c->status != 307 && c->status != 308 && strcmp(req.method, "HEAD") != 0) {
                req.method = "GET";
                req.data = NULL;
                req.content_type = NULL;
            }
            if (rq->on_trace != NULL) {
                char text[URL_HOST_MAX + URL_TARGET_MAX + 32];
                url_format(&next, text, sizeof text);
                tracef(c, "* ", "Following redirect to %s", text);
            }
            url = next;
            continue;
        }
        if (h == HOP_OK)
            result = 0;
        break;
    }
done:;
    int e = c->fail_errno != 0 ? c->fail_errno : EIO;
    free(resp);
    free(c);
    if (result != 0)
        errno = e;
    return result;
}
