// fetch: a curl-like HTTP client (task 8.5), with https (task 8.11). The
// command line is parsed in fetch_args.c, URLs in url.c and HTTP in http.c;
// this file does the I/O: lookup and connect, the request, the receive
// loop, output, redirects and the progress meter. All socket I/O goes
// through conn_*. For https the kernel upgrades the socket to TLS
// (<ace/tls.h>) right after connecting; the same fd then carries the
// decrypted stream.
#include <ace/tls.h>
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "fetch_args.h"
#include "http.h"
#include "url.h"

#define MAX_REDIRECTS    10
#define MAX_HEADER_TEXT  (128 * 1024)   // headers kept for -i
#define METER_MS         250

typedef struct {
    char *p;
    size_t len, cap;
} buf_t;

typedef struct {
    const fetch_args_t *a;
    // -H headers still sent: a redirect to another origin drops some of them
    const char *send_headers[FETCH_MAX_HEADERS];
    int nheaders;
    int show_headers;               // -i or -I
    // output
    FILE *out;
    int out_is_file;
    const char *out_name;           // the file's name, for messages
    buf_t headers;                  // header text for -i, kept until the output opens
    int write_failed;
    // what the response said
    int redirect;                   // a redirect to follow: location below
    char location[HTTP_LOCATION_MAX];
    int status;
    char reason[HTTP_REASON_MAX];
    int http_error;                 // -f and a status of 400 or more
    // progress meter
    int meter;
    long long total;                // -1 when unknown
    long long got;                  // body bytes written
    long long start_ms, last_ms;
} ctx_t;

static int g_silent;

static void err(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static void err(const char *fmt, ...)
{
    if (g_silent)
        return;
    fflush(stdout);
    va_list ap;
    va_start(ap, fmt);
    fputs("fetch: ", stderr);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    va_end(ap);
}

static void trace(const ctx_t *c, const char *prefix, const char *text, size_t len)
{
    if (c->a->verbose) {
        fflush(stdout);
        fprintf(stderr, "%s%.*s\n", prefix, (int)len, text);
    }
}

// --- growable buffer

static int buf_add(buf_t *b, const char *data, size_t n)
{
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap == 0 ? 256 : b->cap;
        while (cap < b->len + n + 1)
            cap *= 2;
        char *p = realloc(b->p, cap);
        if (p == NULL)
            return -1;
        b->p = p;
        b->cap = cap;
    }
    memcpy(b->p + b->len, data, n);
    b->len += n;
    b->p[b->len] = '\0';
    return 0;
}

// --- connection (the only place that touches the socket)

typedef struct {
    int fd;
} conn_t;

static int conn_send(conn_t *c, const char *buf, size_t n)
{
    while (n > 0) {
        ssize_t w = send(c->fd, buf, n, 0);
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

static ssize_t conn_recv(conn_t *c, char *buf, size_t n)
{
    ssize_t r;
    do
        r = recv(c->fd, buf, n, 0);
    while (r < 0 && errno == EINTR);
    return r;
}

static void conn_close(conn_t *c)
{
    close(c->fd);
    c->fd = -1;
}

// "* TLS: ..." lines for -v.
static void trace_tls(int fd)
{
    ace_tls_info_t info;
    if (ace_tls_info(fd, &info) != 0)
        return;
    time_t when = (time_t)info.not_after;
    struct tm tm;
    gmtime_r(&when, &tm);
    fflush(stdout);
    fprintf(stderr, "* TLS: %s, %s\n", info.version, info.cipher);
    fprintf(stderr, "* Certificate: %s, issued by %s, expires %04d-%02d-%02d\n", info.subject,
            info.issuer, tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    if (!info.verified)
        fprintf(stderr, "* Certificate not verified (-k)\n");
}

// Upgrades the connection to TLS. A failure is not worth trying the next
// address for: the server answered.
static int tls_start(const ctx_t *ctx, conn_t *c, const url_t *u)
{
    ace_tls_opts_t opts = { .hostname = u->host, .ca_file = ctx->a->cacert,
                            .flags = ctx->a->insecure ? ACE_TLS_NO_VERIFY : 0 };
    char why[128] = "";
    if (ace_tls_start(c->fd, &opts, why, sizeof why) != 0) {
        err("%s: TLS: %s", u->host, why[0] != '\0' ? why : strerror(errno));
        return -1;
    }
    if (ctx->a->verbose)
        trace_tls(c->fd);
    return 0;
}

// Looks the host up and connects to the first address that answers.
static int conn_open(const ctx_t *ctx, conn_t *c, const url_t *u)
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
        err("%s: %s", u->host, gai_strerror(g));
        return -1;
    }
    int fd = -1, e = 0;
    const struct addrinfo *ai;
    for (ai = list; ai != NULL; ai = ai->ai_next) {
        fd = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (fd < 0) {
            e = errno;
            continue;
        }
        if (connect(fd, ai->ai_addr, ai->ai_addrlen) == 0)
            break;
        e = errno == ECONNRESET ? ECONNREFUSED : errno;    // lwIP: a reset answering the SYN
        close(fd);
        fd = -1;
    }
    if (fd < 0) {
        err("connect to %s port %d failed: %s", u->host, u->port, strerror(e));
    } else if (ctx->a->verbose) {
        char addr[INET6_ADDRSTRLEN] = "?";
        const void *raw = ai->ai_family == AF_INET6 ? (const void *)&((const struct sockaddr_in6 *)ai->ai_addr)->sin6_addr
                                                    : (const void *)&((const struct sockaddr_in *)ai->ai_addr)->sin_addr;
        inet_ntop(ai->ai_family, raw, addr, sizeof addr);
        fflush(stdout);
        fprintf(stderr, "* Connected to %s (%s) port %d\n", u->host, addr, u->port);
    }
    freeaddrinfo(list);
    c->fd = fd;
    if (fd >= 0 && strcmp(u->scheme, "https") == 0 && tls_start(ctx, c, u) != 0) {
        conn_close(c);
        return -1;
    }
    return fd < 0 ? -1 : 0;
}

// --- progress meter

static long long now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

// "45.2K": bytes in B, K or M with one decimal (1K = 1024).
static void fmt_size(char *out, size_t size, long long n)
{
    if (n < 1024)
        snprintf(out, size, "%lldB", n);
    else if (n < 1024 * 1024)
        snprintf(out, size, "%lld.%lldK", n / 1024, n * 10 / 1024 % 10);
    else
        snprintf(out, size, "%lld.%lldM", n / (1024 * 1024), n * 10 / (1024 * 1024) % 10);
}

static void meter_draw(ctx_t *c, long long done, int final)
{
    long long now = now_ms();
    if (!final && now - c->last_ms < METER_MS)
        return;
    c->last_ms = now;
    char got[24], total[24], rate[24], line[96];
    long long ms = now - c->start_ms;
    fmt_size(got, sizeof got, done);
    fmt_size(rate, sizeof rate, ms > 0 ? done * 1000 / ms : 0);
    if (c->total >= 0) {
        fmt_size(total, sizeof total, c->total);
        snprintf(line, sizeof line, "  %s / %s  %lld%%  %s/s", got, total,
                 c->total > 0 ? done * 100 / c->total : 100, rate);
    } else {
        snprintf(line, sizeof line, "  %s  %s/s", got, rate);
    }
    fprintf(stderr, "\r%-50s", line);
}

// --- output

static void write_error(ctx_t *c)
{
    if (!c->write_failed && errno != EPIPE)     // a closed pipe ends quietly
        err("%s: %s", c->out_is_file ? c->out_name : "stdout", strerror(errno));
    c->write_failed = 1;
}

static int out_write(ctx_t *c, const char *buf, size_t n)
{
    if (n > 0 && fwrite(buf, 1, n, c->out) != n) {
        write_error(c);
        return -1;
    }
    return 0;
}

// Creates the output (once the final response's headers are in) and writes
// the header text collected for -i.
static int open_output(ctx_t *c)
{
    if (c->out_name != NULL) {
        c->out = fopen(c->out_name, "wb");
        if (c->out == NULL) {
            err("%s: %s", c->out_name, strerror(errno));
            return -1;
        }
        c->out_is_file = 1;
    } else {
        c->out = stdout;
    }
    if (c->headers.len > 0 && out_write(c, c->headers.p, c->headers.len) != 0)
        return -1;
    return 0;
}

// Closes the output and ends the meter line. 0, or -1 on a write error.
static int finish_output(ctx_t *c)
{
    int rc = 0;
    if (c->meter && c->out_is_file) {
        meter_draw(c, c->got, 1);
        fputc('\n', stderr);
    }
    if (c->out != NULL) {
        if (fflush(c->out) != 0 || ferror(c->out)) {
            write_error(c);
            rc = -1;
        }
        if (c->out_is_file && fclose(c->out) != 0 && rc == 0) {
            write_error(c);
            rc = -1;
        }
    }
    return rc;
}

// --- parser callbacks

static void on_line(void *ctx, const http_resp_t *r, const char *line, size_t len)
{
    ctx_t *c = ctx;
    trace(c, "< ", line, len);
    if (c->show_headers && r->status >= 200 && c->headers.len < MAX_HEADER_TEXT) {
        buf_add(&c->headers, line, len);
        buf_add(&c->headers, "\r\n", 2);
    }
}

static int is_redirect(int status)
{
    return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

static int on_headers(void *ctx, const http_resp_t *r)
{
    ctx_t *c = ctx;
    trace(c, "< ", "", 0);
    c->status = r->status;
    snprintf(c->reason, sizeof c->reason, "%s", r->reason);
    if (c->show_headers && buf_add(&c->headers, "\r\n", 2) != 0) {
        err("out of memory");
        return -1;
    }
    if (c->a->follow && is_redirect(r->status) && r->location[0] != '\0') {
        c->redirect = 1;
        snprintf(c->location, sizeof c->location, "%s", r->location);
        return 1;
    }
    if (c->a->fail && r->status >= 400) {
        c->http_error = 1;
        return 1;
    }
    if (open_output(c) != 0)
        return -1;
    c->total = r->content_length;
    if (c->meter) {
        c->start_ms = now_ms();
        c->last_ms = 0;
    }
    return 0;
}

static int on_body(void *ctx, const char *buf, size_t n)
{
    ctx_t *c = ctx;
    if (out_write(c, buf, n) != 0)
        return -1;
    c->got += (long long)n;
    if (c->meter)
        meter_draw(c, c->got, 0);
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

static void trace_request(const ctx_t *c, const char *req)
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

static void drop_origin_headers(ctx_t *c)
{
    int k = 0;
    for (int i = 0; i < c->nheaders; i++)
        if (!origin_bound(c->send_headers[i]))
            c->send_headers[k++] = c->send_headers[i];
    c->nheaders = k;
}

static int hop(ctx_t *c, const url_t *u, const request_t *rq, http_resp_t *r)
{
    char *head = malloc(8192);
    if (head == NULL) {
        err("out of memory");
        return HOP_FAIL;
    }
    int hl = http_request_build(head, 8192, rq->method, u, rq->data != NULL ? (long long)rq->data_len : -1,
                                rq->content_type, c->send_headers, c->nheaders);
    if (hl < 0) {
        err("request too long");
        free(head);
        return HOP_FAIL;
    }
    c->redirect = 0;
    c->http_error = 0;
    conn_t conn;
    if (conn_open(c, &conn, u) != 0) {
        free(head);
        return HOP_FAIL;
    }
    if (c->a->verbose) {
        head[hl - 2] = '\0';        // trace the head without its blank line
        trace_request(c, head);
        head[hl - 2] = '\r';
    }
    int rc = HOP_FAIL;
    if (conn_send(&conn, head, (size_t)hl) != 0 ||
        (rq->data != NULL && conn_send(&conn, rq->data, rq->data_len) != 0)) {
        err("send: %s", strerror(errno));
        goto out;
    }
    http_cb_t cb = { on_line, on_headers, on_body };
    http_resp_init(r, &cb, c, strcmp(rq->method, "HEAD") == 0);
    char buf[2048];
    for (;;) {
        ssize_t n = conn_recv(&conn, buf, sizeof buf);
        if (n < 0) {
            err("recv: %s", strerror(errno));
            goto out;
        }
        int st = n == 0 ? http_resp_eof(r) : http_resp_feed(r, buf, (size_t)n);
        if (st == HTTP_DONE)
            break;
        if (st == HTTP_ERROR) {
            if (r->error == HTTP_E_BAD)
                err("bad response from %s: %s", u->host, r->error_msg);
            else if (r->error == HTTP_E_TRUNCATED)
                err("%s", r->error_msg);
            goto out;           // HTTP_E_ABORTED: the callback said why
        }
    }
    rc = c->redirect ? HOP_REDIRECT : HOP_OK;
out:
    conn_close(&conn);
    free(head);
    return rc;
}

// --- main

static void url_problem(int code, const char *text, const url_t *u)
{
    switch (code) {
    case URL_SCHEME: err("%s: unsupported scheme", u->scheme); break;
    case URL_CREDS: err("%s: credentials in URLs are not supported", text); break;
    default: err("%s: bad URL", text); break;
    }
}

// The -d items joined with '&' ("@file" and "@-" read in). NULL on error.
static char *build_body(const fetch_args_t *a, size_t *len)
{
    buf_t b = { NULL, 0, 0 };
    for (int i = 0; i < a->ndata; i++) {
        const char *d = a->data[i];
        if (i > 0 && buf_add(&b, "&", 1) != 0)
            goto nomem;
        if (d[0] != '@') {
            if (buf_add(&b, d, strlen(d)) != 0)
                goto nomem;
            continue;
        }
        FILE *f = strcmp(d + 1, "-") == 0 ? stdin : fopen(d + 1, "rb");
        if (f == NULL) {
            err("%s: %s", d + 1, strerror(errno));
            free(b.p);
            return NULL;
        }
        char chunk[512];
        size_t n;
        while ((n = fread(chunk, 1, sizeof chunk, f)) > 0)
            if (buf_add(&b, chunk, n) != 0) {
                if (f != stdin)
                    fclose(f);
                goto nomem;
            }
        if (f != stdin)
            fclose(f);
    }
    if (b.p == NULL && buf_add(&b, "", 0) != 0)
        goto nomem;
    *len = b.len;
    return b.p;
nomem:
    err("out of memory");
    free(b.p);
    return NULL;
}

int main(int argc, char **argv)
{
    fetch_args_t a;
    if (fetch_parse_args(argc, argv, &a) != 0) {
        fputs(FETCH_USAGE, stderr);
        return 2;
    }
    g_silent = a.silent;

    static ctx_t ctx;
    ctx.a = &a;
    ctx.nheaders = a.nheaders;
    memcpy(ctx.send_headers, a.headers, sizeof(const char *) * (size_t)a.nheaders);
    ctx.show_headers = a.include || a.head;
    ctx.total = -1;

    url_t url;
    int rc = url_parse(a.url, &url);
    if (rc != URL_OK) {
        url_problem(rc, a.url, &url);
        return 1;
    }

    char remote_name[256];
    ctx.out_name = a.out_file;
    if (a.remote_name) {
        if (url_filename(&url, remote_name, sizeof remote_name) != 0) {
            err("no file name in URL");
            return 1;
        }
        ctx.out_name = remote_name;
    }
    ctx.meter = ctx.out_name != NULL && !a.silent && isatty(2);

    request_t rq = { a.head ? "HEAD" : a.method != NULL ? a.method : a.ndata > 0 ? "POST" : "GET",
                     a.ndata > 0 ? "application/x-www-form-urlencoded" : NULL, NULL, 0 };
    char *body = NULL;
    if (a.ndata > 0) {
        body = build_body(&a, &rq.data_len);
        if (body == NULL)
            return 1;
        rq.data = body;
    } else if (strcmp(rq.method, "POST") == 0 || strcmp(rq.method, "PUT") == 0 || strcmp(rq.method, "PATCH") == 0) {
        rq.data = "";           // sends Content-Length: 0
    }

    http_resp_t *resp = malloc(sizeof *resp);
    if (resp == NULL) {
        err("out of memory");
        return 1;
    }

    int exit_code = 1;
    for (int redirects = 0;; redirects++) {
        int h = hop(&ctx, &url, &rq, resp);
        if (h == HOP_REDIRECT) {
            if (redirects == MAX_REDIRECTS) {
                err("too many redirects");
                break;
            }
            url_t next;
            rc = url_resolve(&url, ctx.location, &next);
            if (rc != URL_OK) {
                url_problem(rc, ctx.location, &next);
                break;
            }
            if (strcmp(url.scheme, "https") == 0 && strcmp(next.scheme, "http") == 0) {
                err("refusing a redirect from https to http (%s)", ctx.location);
                break;
            }
            if (strcmp(url.scheme, next.scheme) != 0 || strcmp(url.host, next.host) != 0 ||
                url.port != next.port)
                drop_origin_headers(&ctx);
            if (ctx.status != 307 && ctx.status != 308 && strcmp(rq.method, "HEAD") != 0) {
                rq.method = "GET";
                rq.data = NULL;
                rq.content_type = NULL;
            }
            if (a.verbose) {
                char text[URL_HOST_MAX + URL_TARGET_MAX + 32];
                url_format(&next, text, sizeof text);
                fflush(stdout);
                fprintf(stderr, "* Following redirect to %s\n", text);
            }
            url = next;
            continue;
        }
        if (h == HOP_OK && ctx.http_error) {
            char text[URL_HOST_MAX + URL_TARGET_MAX + 32];
            url_format(&url, text, sizeof text);
            err("%s: HTTP %d %s", text, ctx.status, ctx.reason);
        } else if (h == HOP_OK) {
            exit_code = 0;
        }
        break;
    }
    if (finish_output(&ctx) != 0)
        exit_code = 1;
    free(body);
    free(resp);
    free(ctx.headers.p);
    return exit_code;
}
