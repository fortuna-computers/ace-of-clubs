// fetch: a curl-like HTTP client (task 8.5), with https (task 8.11). The command line is
// parsed in fetch_args.c; URLs, HTTP and the connection (lookup, connect, TLS, redirects)
// are the SDK HTTP library's (sdk/http/, http_run); this file does the arguments, output,
// the progress meter and the messages.
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "fetch_args.h"
#include "http_client.h"

#define MAX_REDIRECTS    10
#define MAX_HEADER_TEXT  (128 * 1024)   // headers kept for -i
#define METER_MS         250

typedef struct {
    char *p;
    size_t len, cap;
} buf_t;

typedef struct {
    const fetch_args_t *a;
    int show_headers;               // -i or -I
    // output
    FILE *out;
    int out_is_file;
    const char *out_name;           // the file's name, for messages
    buf_t headers;                  // header text for -i, kept until the output opens
    int write_failed;
    // what the final response said
    int status;
    char reason[HTTP_REASON_MAX];
    char final_url[URL_HOST_MAX + URL_TARGET_MAX + 32];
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

// -v: the client's request lines, response lines and notes.
static void on_trace(void *ctx, const char *prefix, const char *text, size_t len)
{
    (void)ctx;
    fflush(stdout);
    fprintf(stderr, "%s%.*s\n", prefix, (int)len, text);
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

// --- client callbacks

static void on_line(void *ctx, const http_resp_t *r, const char *line, size_t len)
{
    ctx_t *c = ctx;
    if (c->show_headers && r->status >= 200 && c->headers.len < MAX_HEADER_TEXT) {
        buf_add(&c->headers, line, len);
        buf_add(&c->headers, "\r\n", 2);
    }
}

static int on_headers(void *ctx, const http_resp_t *r, const char *final_url, bool redirecting)
{
    ctx_t *c = ctx;
    snprintf(c->final_url, sizeof c->final_url, "%s", final_url);
    if (c->show_headers && buf_add(&c->headers, "\r\n", 2) != 0) {
        err("out of memory");
        return -1;
    }
    if (redirecting)
        return 0;
    c->status = r->status;
    snprintf(c->reason, sizeof c->reason, "%s", r->reason);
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

// --- main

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
    ctx.show_headers = a.include || a.head;
    ctx.total = -1;

    char remote_name[256];
    ctx.out_name = a.out_file;
    if (a.remote_name) {
        url_t url;
        // a bad URL is reported by http_run
        if (url_parse(a.url, &url) == URL_OK) {
            if (url_filename(&url, remote_name, sizeof remote_name) != 0) {
                err("no file name in URL");
                return 1;
            }
            ctx.out_name = remote_name;
        }
    }
    ctx.meter = ctx.out_name != NULL && !a.silent && isatty(2);

    http_req rq = { .method = a.head ? "HEAD" : a.method != NULL ? a.method : a.ndata > 0 ? "POST" : "GET",
                    .url = a.url,
                    .content_type = a.ndata > 0 ? "application/x-www-form-urlencoded" : NULL,
                    .headers = a.headers, .nheaders = a.nheaders,
                    .max_redirects = a.follow ? MAX_REDIRECTS : 0,
                    .insecure = a.insecure, .cacert = a.cacert, .cancel_fd = -1,
                    .on_line = on_line, .on_headers = on_headers, .on_body = on_body,
                    .on_trace = a.verbose ? on_trace : NULL, .user = &ctx };
    char *body = NULL;
    if (a.ndata > 0) {
        body = build_body(&a, &rq.body_len);
        if (body == NULL)
            return 1;
        rq.body = body;
    } else if (strcmp(rq.method, "POST") == 0 || strcmp(rq.method, "PUT") == 0 || strcmp(rq.method, "PATCH") == 0) {
        rq.body = "";           // sends Content-Length: 0
    }

    char why[256];
    int exit_code = 1;
    if (http_run(&rq, why, sizeof why) != 0) {
        if (why[0] != '\0')
            err("%s", why);
    } else if (ctx.http_error) {
        err("%s: HTTP %d %s", ctx.final_url, ctx.status, ctx.reason);
    } else {
        exit_code = 0;
    }
    if (finish_output(&ctx) != 0)
        exit_code = 1;
    free(body);
    free(ctx.headers.p);
    return exit_code;
}
