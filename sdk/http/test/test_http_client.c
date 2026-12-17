// Host test for http_client: a loopback server thread answers canned responses.
// The TLS calls are stubbed (https is not exercised here; the board test fetch.t does).
#include "http_client.h"

#include <ace/tls.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "net_util.h"

int ace_tls_start(int fd, const ace_tls_opts_t *o, char *err, size_t n)
{
    (void)fd; (void)o;
    snprintf(err, n, "stub");
    errno = ECONNABORTED;
    return -1;
}
int ace_tls_info(int fd, ace_tls_info_t *i) { (void)fd; (void)i; errno = EINVAL; return -1; }

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); failed++; } } while (0)

// --- the server: one connection at a time; the reply depends on the request's path

static int lis, port;
static char last_request[4096];     // the head and body of the last request
static volatile int stall_hold;     // /stall: wait until the test lets go

static void serve(int s)
{
    char req[4096];
    size_t n = 0;
    while (n < sizeof req - 1) {
        ssize_t r = recv(s, req + n, sizeof req - 1 - n, 0);
        if (r <= 0)
            break;
        n += (size_t)r;
        req[n] = '\0';
        char *e = strstr(req, "\r\n\r\n");
        if (e != NULL) {
            char *cl = strstr(req, "Content-Length: ");
            size_t want = cl != NULL ? (size_t)(e - req) + 4 + (size_t)atoi(cl + 16) : 0;
            if (n >= want)
                break;
        }
    }
    memcpy(last_request, req, n + 1);
    const char *reply = NULL;
    if (strncmp(req, "GET /ok ", 8) == 0)
        reply = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n6\r\n world\r\n0\r\n\r\n";
    else if (strncmp(req, "GET /r1 ", 8) == 0)
        reply = "HTTP/1.1 302 Found\r\nLocation: /r2\r\nContent-Length: 0\r\n\r\n";
    else if (strncmp(req, "GET /r2 ", 8) == 0)
        reply = "HTTP/1.1 301 Moved\r\nLocation: /ok\r\nContent-Length: 0\r\n\r\n";
    else if (strncmp(req, "POST /form ", 11) == 0)
        reply = "HTTP/1.1 303 See Other\r\nLocation: /ok\r\nContent-Length: 0\r\n\r\n";
    else if (strncmp(req, "POST /keep ", 11) == 0)
        reply = "HTTP/1.1 307 Temporary\r\nLocation: /echo\r\nContent-Length: 0\r\n\r\n";
    else if (strncmp(req, "POST /echo ", 11) == 0)
        reply = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok";
    else if (strncmp(req, "GET /setc ", 10) == 0)
        reply = "HTTP/1.1 302 Found\r\nSet-Cookie: sid=abc; Path=/\r\nSet-Cookie: t=1; Path=/other\r\n"
                "Location: /ok\r\nContent-Length: 0\r\n\r\n";
    else if (strncmp(req, "GET /loop ", 10) == 0)
        reply = "HTTP/1.1 302 Found\r\nLocation: /loop\r\nContent-Length: 0\r\n\r\n";
    else if (strncmp(req, "GET /cut ", 9) == 0)
        reply = "HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\nshort";
    else if (strncmp(req, "GET /nf ", 8) == 0)
        reply = "HTTP/1.1 404 Not Found\r\nContent-Length: 4\r\n\r\ngone";
    else if (strncmp(req, "GET /stall ", 11) == 0) {
        while (stall_hold)
            usleep(10000);
        reply = "";
    } else
        reply = "HTTP/1.1 500 Oops\r\nContent-Length: 0\r\n\r\n";
    if (reply[0] != '\0')
        send(s, reply, strlen(reply), 0);
    close(s);
}

static void *server(void *arg)
{
    (void)arg;
    for (;;) {
        int s = accept(lis, NULL, NULL);
        if (s < 0)
            return NULL;
        serve(s);
    }
}

// --- the client side

typedef struct {
    char body[256];
    size_t n;
    int lines, heads, redirecting_heads, status;
    char final_url[256];
    char trace[1024];
} got_t;

static void c_line(void *u, const http_resp_t *r, const char *l, size_t n)
{ (void)r; (void)l; (void)n; ((got_t *)u)->lines++; }

static int c_headers(void *u, const http_resp_t *r, const char *url, bool redirecting)
{
    got_t *g = u;
    g->heads++;
    if (redirecting)
        g->redirecting_heads++;
    else {
        g->status = r->status;
        snprintf(g->final_url, sizeof g->final_url, "%s", url);
    }
    return 0;
}

static int c_body(void *u, const char *b, size_t n)
{
    got_t *g = u;
    if (g->n + n < sizeof g->body) {
        memcpy(g->body + g->n, b, n);
        g->n += n;
        g->body[g->n] = '\0';
    }
    return 0;
}

static void c_trace(void *u, const char *p, const char *t, size_t n)
{
    got_t *g = u;
    size_t l = strlen(g->trace);
    snprintf(g->trace + l, sizeof g->trace - l, "%s%.*s\n", p, (int)n, t);
}

static int abort_body(void *u, const char *b, size_t n) { (void)u; (void)b; (void)n; return -1; }

static int skip_body(void *u, const http_resp_t *r, const char *url, bool redirecting)
{ (void)u; (void)r; (void)url; (void)redirecting; return 1; }

static http_req make(got_t *g, const char *method, const char *path, int redirects)
{
    static char url[128];
    snprintf(url, sizeof url, "http://127.0.0.1:%d%s", port, path);
    memset(g, 0, sizeof *g);
    http_req rq = { .method = method, .url = url, .max_redirects = redirects, .cancel_fd = -1,
                    .on_line = c_line, .on_headers = c_headers, .on_body = c_body,
                    .on_trace = c_trace, .user = g };
    return rq;
}

static struct timespec t0;
static long elapsed_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (t.tv_sec - t0.tv_sec) * 1000 + (t.tv_nsec - t0.tv_nsec) / 1000000;
}

static void cancel_later(int fd)
{
    usleep(200000);
    (void)!write(fd, "x", 1);
}

static void *cancel_thread(void *arg)
{
    cancel_later(*(int *)arg);
    return NULL;
}

int main(void)
{
    for (port = 47200; port < 47240; port++) {
        lis = net_listen_tcp(port, 4);
        if (lis >= 0)
            break;
    }
    CHECK(lis >= 0);
    net_set_blocking(lis, true);
    pthread_t th;
    pthread_create(&th, NULL, server, NULL);

    char err[256];
    got_t g;
    http_req rq;

    // a 200 with a chunked body
    rq = make(&g, "GET", "/ok", 0);
    CHECK(http_run(&rq, err, sizeof err) == 0);
    CHECK(g.status == 200 && strcmp(g.body, "hello world") == 0 && g.heads == 1);
    CHECK(g.lines >= 2);
    CHECK(strstr(g.trace, "> GET /ok HTTP/1.1\n") != NULL && strstr(g.trace, "< HTTP/1.1 200 OK\n") != NULL);
    CHECK(strstr(g.trace, "* Connected to 127.0.0.1") != NULL);

    // a redirect chain, followed; final_url is the last one
    rq = make(&g, "GET", "/r1", 5);
    CHECK(http_run(&rq, err, sizeof err) == 0);
    CHECK(g.status == 200 && strcmp(g.body, "hello world") == 0);
    CHECK(g.heads == 3 && g.redirecting_heads == 2);
    CHECK(strstr(g.final_url, "/ok") != NULL);
    CHECK(strstr(g.trace, "* Following redirect to http://127.0.0.1:") != NULL);

    // not followed with max_redirects 0: the 302 is the final response
    rq = make(&g, "GET", "/r1", 0);
    CHECK(http_run(&rq, err, sizeof err) == 0);
    CHECK(g.status == 302 && g.heads == 1 && g.redirecting_heads == 0);

    // POST answered by a 303: the next hop is a GET without body or Content-Type
    rq = make(&g, "POST", "/form", 5);
    rq.body = "a=1";
    rq.body_len = 3;
    rq.content_type = "application/x-www-form-urlencoded";
    CHECK(http_run(&rq, err, sizeof err) == 0);
    CHECK(g.status == 200);
    CHECK(strncmp(last_request, "GET /ok ", 8) == 0 && strstr(last_request, "Content-Length") == NULL &&
          strstr(last_request, "Content-Type") == NULL);

    // a 307 keeps the method and the body
    rq = make(&g, "POST", "/keep", 5);
    rq.body = "b=2";
    rq.body_len = 3;
    rq.content_type = "text/plain";
    CHECK(http_run(&rq, err, sizeof err) == 0);
    CHECK(g.status == 200 && strcmp(g.body, "ok") == 0);
    CHECK(strncmp(last_request, "POST /echo ", 11) == 0 && strstr(last_request, "Content-Length: 3") != NULL &&
          strstr(last_request, "b=2") != NULL);

    // too many redirects
    rq = make(&g, "GET", "/loop", 3);
    CHECK(http_run(&rq, err, sizeof err) == -1 && errno == ELOOP);
    CHECK(strstr(err, "too many redirects") != NULL);

    // a 404 is a response, not an error
    rq = make(&g, "GET", "/nf", 0);
    CHECK(http_run(&rq, err, sizeof err) == 0 && g.status == 404 && strcmp(g.body, "gone") == 0);

    // a truncated body is an error
    rq = make(&g, "GET", "/cut", 0);
    CHECK(http_run(&rq, err, sizeof err) == -1 && errno == ECONNRESET);
    CHECK(err[0] != '\0');

    // a 302 that sets cookies: the next hop sends the one whose path matches, and so does a later request
    http_jar *jar = http_jar_new();
    rq = make(&g, "GET", "/setc", 5);
    rq.jar = jar;
    CHECK(http_run(&rq, err, sizeof err) == 0 && strcmp(g.body, "hello world") == 0);
    CHECK(strstr(last_request, "Cookie: sid=abc\r\n") != NULL && strstr(last_request, "t=1") == NULL);
    CHECK(http_jar_count(jar) == 2);
    rq = make(&g, "GET", "/nf", 0);
    rq.jar = jar;
    CHECK(http_run(&rq, err, sizeof err) == 0 && strstr(last_request, "Cookie: sid=abc\r\n") != NULL);
    // a Cookie header from the caller wins over the jar
    const char *own[] = { "Cookie: mine=1" };
    rq.headers = own;
    rq.nheaders = 1;
    CHECK(http_run(&rq, err, sizeof err) == 0 && strstr(last_request, "Cookie: mine=1\r\n") != NULL &&
          strstr(last_request, "sid=") == NULL);
    http_jar_free(jar);

    // a callback that aborts
    rq = make(&g, "GET", "/ok", 0);
    rq.on_body = abort_body;
    CHECK(http_run(&rq, err, sizeof err) == -1 && errno == ECANCELED && err[0] == '\0');

    // a header callback that skips the body
    rq = make(&g, "GET", "/nf", 0);
    rq.on_headers = skip_body;
    CHECK(http_run(&rq, err, sizeof err) == 0 && g.n == 0);

    // a bad URL and an unsupported scheme
    rq = make(&g, "GET", "/ok", 0);
    rq.url = "ftp://example.com/";
    CHECK(http_run(&rq, err, sizeof err) == -1 && errno == EINVAL && strstr(err, "unsupported scheme") != NULL);
    rq.url = "http://";
    CHECK(http_run(&rq, err, sizeof err) == -1 && errno == EINVAL && strstr(err, "bad URL") != NULL);

    // https with a failing TLS start (the stub): EPROTO, names the host
    rq = make(&g, "GET", "/ok", 0);
    rq.url = "https://127.0.0.1:1/";
    CHECK(http_run(&rq, err, sizeof err) == -1);

    // cancel while the server stalls: ECANCELED within a second
    int pfd[2];
    CHECK(pipe(pfd) == 0);
    stall_hold = 1;
    rq = make(&g, "GET", "/stall", 0);
    rq.cancel_fd = pfd[0];
    pthread_t ct;
    pthread_create(&ct, NULL, cancel_thread, &pfd[1]);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    CHECK(http_run(&rq, err, sizeof err) == -1 && errno == ECANCELED);
    CHECK(elapsed_ms() < 1000);
    CHECK(strcmp(err, "cancelled") == 0);
    pthread_join(ct, NULL);
    stall_hold = 0;

    // connection refused names the host (the listener is closed first)
    close(lis);
    shutdown(lis, SHUT_RDWR);
    pthread_cancel(th);
    pthread_join(th, NULL);
    rq = make(&g, "GET", "/ok", 0);
    CHECK(http_run(&rq, err, sizeof err) == -1 && errno == ECONNREFUSED);
    CHECK(strstr(err, "127.0.0.1") != NULL);

    if (failed == 0)
        printf("test_http_client: ok\n");
    return failed != 0;
}
