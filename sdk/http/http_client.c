// Blocking HTTP client: moved out of fetch.c. See http_client.h.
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
#include <zlib.h>

#include "http_pool.h"
#include "net_util.h"
#include "url.h"

#define CONNECT_MS 10000   // a dead host fails after this long
#define MAX_HEADERS 64
#define HEAD_MAX   8192
#define INFLATE_CHUNK 4096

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
    // keep-alive (only with rq->pool)
    bool pooling;                   // we asked for keep-alive: Connection is ours
    bool http11;                    // the last response was HTTP/1.1
    bool server_close;              // ... and said Connection: close
    bool body_skipped;              // a callback stopped the parser before the body's end
    char setcookie[4200];           // a Set-Cookie value being handed to the jar
    char cookie_hdr[4200];          // "Cookie: ..." of the current hop
    // gzip (only with rq->gzip)
    http_resp_t *resp;              // the response of the current hop
    bool encoded;                   // Content-Encoding: gzip or deflate on the current response
    z_stream *z;                    // inflate state while a body is inflating
    unsigned char *zout;            // INFLATE_CHUNK bytes
    bool zend;                      // Z_STREAM_END seen
    bool zbad;                      // the compressed data is corrupt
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
    if (strncmp(line, "HTTP/", 5) == 0) {
        c->http11 = len >= 8 && strncmp(line, "HTTP/1.1", 8) == 0;
        c->encoded = false;
    } else if (c->rq->gzip && len > 17 && strncasecmp(line, "Content-Encoding:", 17) == 0) {
        const char *v = line + 17;
        size_t n = len - 17;
        while (n > 0 && (*v == ' ' || *v == '\t')) {
            v++;
            n--;
        }
        c->encoded = (n == 4 && strncasecmp(v, "gzip", 4) == 0) ||
                     (n == 6 && strncasecmp(v, "x-gzip", 6) == 0) ||
                     (n == 7 && strncasecmp(v, "deflate", 7) == 0);
    } else if (len > 11 && strncasecmp(line, "Connection:", 11) == 0) {
        for (size_t i = 11; i + 5 <= len; i++)
            if (strncasecmp(line + i, "close", 5) == 0)
                c->server_close = true;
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
    // Inflate the final response's body (a redirect's is dropped as it is).
    c->resp->inflated = false;
    if (c->encoded && !c->redirect && !c->resp->is_head && r->status != 204 && r->status != 304) {
        c->z = calloc(1, sizeof *c->z);
        c->zout = malloc(INFLATE_CHUNK);
        if (c->z == NULL || c->zout == NULL || inflateInit2(c->z, 32 + MAX_WBITS) != Z_OK) {
            free(c->z);
            free(c->zout);
            c->z = NULL;
            c->zout = NULL;
            fail(c, ENOMEM, "out of memory");
            c->aborted = 1;
            return -1;
        }
        c->resp->inflated = true;
    }
    int rc = 0;
    if (c->rq->on_headers != NULL)
        rc = c->rq->on_headers(c->rq->user, r, c->final_url, c->redirect != 0);
    if (rc < 0) {
        c->aborted = 1;
        return -1;
    }
    if (rc == 1)
        c->body_skipped = true;
    if (c->redirect) {
        // With a pool the redirect's body is read and dropped, so the connection can be kept.
        c->body_skipped = !c->rq->pool;
        return c->body_skipped ? 1 : 0;
    }
    return rc;
}

// Inflates one chunk of the body and hands the result on in pieces. A corrupt stream sets
// zbad; whatever follows the end of the stream is ignored.
static int inflate_body(run_t *c, const char *buf, size_t n)
{
    if (c->zend)
        return 0;
    c->z->next_in = (Bytef *)buf;
    c->z->avail_in = (uInt)n;
    while (c->z->avail_in > 0) {
        c->z->next_out = c->zout;
        c->z->avail_out = INFLATE_CHUNK;
        int zr = inflate(c->z, Z_NO_FLUSH);
        size_t got = INFLATE_CHUNK - c->z->avail_out;
        if (zr != Z_OK && zr != Z_STREAM_END && zr != Z_BUF_ERROR) {
            c->zbad = true;
            c->aborted = 1;
            return -1;
        }
        if (got > 0 && c->rq->on_body != NULL && c->rq->on_body(c->rq->user, (const char *)c->zout, got) != 0) {
            c->aborted = 1;
            return -1;
        }
        if (zr == Z_STREAM_END) {
            c->zend = true;
            break;
        }
        if (zr == Z_BUF_ERROR && got == 0)
            break;
    }
    return 0;
}

static int on_body(void *ctx, const char *buf, size_t n)
{
    run_t *c = ctx;
    if (c->redirect)
        return 0;
    if (c->z != NULL)
        return inflate_body(c, buf, n);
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

// One attempt at a request. reuse: may take an idle connection from the pool. *stale is set
// when a pooled connection was already closed by the server before any response byte (the
// caller may retry on a fresh one).
static int hop_once(run_t *c, const url_t *u, const request_t *rq, http_resp_t *r, bool reuse, bool *stale)
{
    *stale = false;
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
        bool has_cookie = false;
        for (int i = 0; i < nh; i++)
            if (strncasecmp(hdrs[i], "Cookie:", 7) == 0)
                has_cookie = true;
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
    c->http11 = c->server_close = c->body_skipped = false;
    c->encoded = c->zend = c->zbad = false;
    http_pool *pool = c->pooling ? c->rq->pool : NULL;
    bool insecure = c->rq->insecure;
    int fd = pool != NULL && reuse ? http_pool_take(pool, u->scheme, u->host, u->port, insecure) : -1;
    bool pooled = fd >= 0;
    if (pooled)
        tracef(c, "* ", "reusing connection to %s", u->host);
    else
        fd = conn_open(c, u);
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
    bool keep = false;
    if (conn_send(fd, head, (size_t)hl) != 0 ||
        (rq->data != NULL && conn_send(fd, rq->data, rq->data_len) != 0)) {
        *stale = pooled;
        fail(c, errno, "send: %s", strerror(errno));
        goto out;
    }
    http_cb_t cb = { on_line, on_headers, on_body };
    http_resp_init(r, &cb, c, strcmp(rq->method, "HEAD") == 0);
    c->resp = r;
    char buf[2048];
    bool got_any = false;
    for (;;) {
        ssize_t n = conn_recv(fd, c->rq->cancel_fd, buf, sizeof buf);
        if (n < 0) {
            if (errno == ECANCELED)
                fail(c, ECANCELED, "cancelled");
            else {
                *stale = pooled && !got_any && errno == ECONNRESET;
                fail(c, errno, "recv: %s", strerror(errno));
            }
            goto out;
        }
        if (n == 0 && pooled && !got_any) {
            *stale = true;
            fail(c, ECONNRESET, "%s: connection closed before the response", u->host);
            goto out;
        }
        got_any = true;
        int st = n == 0 ? http_resp_eof(r) : http_resp_feed(r, buf, (size_t)n);
        if (st == HTTP_DONE) {
            if (c->z != NULL && !c->zend && r->body_bytes > 0) {
                fail(c, EPROTO, "bad compressed data from %s: the body ended inside the stream", u->host);
                goto out;
            }
            // Kept only when the end was known (it came from the parser, not from EOF), the
            // server speaks 1.1 without "close", the body was read and nothing came after it.
            keep = pool != NULL && n > 0 && c->http11 && !c->server_close && !c->body_skipped && r->extra == 0;
            break;
        }
        if (st == HTTP_ERROR) {
            if (c->zbad)
                fail(c, EPROTO, "bad compressed data from %s", u->host);
            else if (r->error == HTTP_E_BAD)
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
    if (c->z != NULL) {
        inflateEnd(c->z);
        free(c->z);
        free(c->zout);
        c->z = NULL;
        c->zout = NULL;
    }
    if (keep) {
        tracef(c, "* ", "connection kept");
        http_pool_give(pool, u->scheme, u->host, u->port, insecure, fd);
    } else
        close(fd);
    free(head);
    return rc;
}

// A request on a pooled connection the server had already closed is sent again on a new one,
// but only for GET and HEAD: a POST is never sent twice.
static int hop(run_t *c, const url_t *u, const request_t *rq, http_resp_t *r)
{
    bool stale;
    int h = hop_once(c, u, rq, r, true, &stale);
    if (h == HOP_FAIL && stale && (strcmp(rq->method, "GET") == 0 || strcmp(rq->method, "HEAD") == 0)) {
        tracef(c, "* ", "pooled connection to %s was closed, retrying", u->host);
        if (c->err != NULL && c->err_size > 0)
            c->err[0] = '\0';
        c->fail_errno = 0;
        h = hop_once(c, u, rq, r, false, &stale);
    }
    return h;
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
    // With a pool, ask for keep-alive unless the caller set its own Connection header.
    static const char keep_alive[] = "Connection: keep-alive";
    c->pooling = rq->pool != NULL && c->nheaders < MAX_HEADERS;
    for (int i = 0; i < c->nheaders && c->pooling; i++)
        if (strncasecmp(c->send_headers[i], "Connection:", 11) == 0)
            c->pooling = false;
    if (c->pooling)
        c->send_headers[c->nheaders++] = keep_alive;
    static const char accept_enc[] = "Accept-Encoding: gzip, deflate";
    bool has_enc = false;
    for (int i = 0; i < c->nheaders; i++)
        if (strncasecmp(c->send_headers[i], "Accept-Encoding:", 16) == 0)
            has_enc = true;
    if (rq->gzip && !has_enc && c->nheaders < MAX_HEADERS)
        c->send_headers[c->nheaders++] = accept_enc;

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
