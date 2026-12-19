// Host test for http_client: a loopback server thread answers canned responses.
// The TLS calls are stubbed (https is not exercised here; the board test fetch.t does).
#include "http_client.h"

#include <ace/tls.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <zlib.h>

#include "http_pool.h"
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

static volatile int accepts;        // connections the server took
static volatile int posts;          // POST /kpost requests seen
static char big_reply[300];

// Compressed bodies for the gzip tests, made in main: gzip (windowBits 16+15) and zlib.
static const char gz_text[] = "hello gzip world";
static unsigned char gz_buf[256], zl_buf[256], big_buf[16384];
static size_t gz_len, zl_len, big_len;
static unsigned char *big_plain;    // what /gzbig inflates to
#define BIG_PLAIN 200000

static size_t deflate_to(unsigned char *out, size_t cap, const void *in, size_t n, int wbits)
{
    z_stream z;
    memset(&z, 0, sizeof z);
    if (deflateInit2(&z, 6, Z_DEFLATED, wbits, 8, Z_DEFAULT_STRATEGY) != Z_OK)
        return 0;
    z.next_in = (Bytef *)in;
    z.avail_in = (uInt)n;
    z.next_out = out;
    z.avail_out = (uInt)cap;
    deflate(&z, Z_FINISH);
    size_t got = cap - z.avail_out;
    deflateEnd(&z);
    return got;
}

// Sends a response with Content-Encoding enc and the given payload (Content-Length, or chunked
// in two pieces).
static void send_encoded(int s, const char *enc, const unsigned char *p, size_t n, bool chunked)
{
    char head[200];
    if (chunked)
        snprintf(head, sizeof head, "HTTP/1.1 200 OK\r\nContent-Encoding: %s\r\nTransfer-Encoding: chunked\r\n\r\n", enc);
    else
        snprintf(head, sizeof head, "HTTP/1.1 200 OK\r\nContent-Encoding: %s\r\nContent-Length: %zu\r\n\r\n", enc, n);
    send(s, head, strlen(head), 0);
    if (!chunked) {
        send(s, p, n, 0);
        return;
    }
    size_t a = n / 2;
    char sz[32];
    snprintf(sz, sizeof sz, "%zx\r\n", a);
    send(s, sz, strlen(sz), 0);
    send(s, p, a, 0);
    snprintf(sz, sizeof sz, "\r\n%zx\r\n", n - a);
    send(s, sz, strlen(sz), 0);
    send(s, p + a, n - a, 0);
    send(s, "\r\n0\r\n\r\n", 7, 0);
}

// One request per call; returns 1 to read another request on this connection.
static int serve_one(int s)
{
    char req[4096];
    size_t n = 0;
    int ko = 0;                     // keep the connection open after the reply
    while (n < sizeof req - 1) {
        ssize_t r = recv(s, req + n, sizeof req - 1 - n, 0);
        if (r <= 0)
            return 0;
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
    if (strncmp(req, "GET /gz ", 8) == 0) {
        send_encoded(s, "gzip", gz_buf, gz_len, false);
        reply = "";
        ko = 1;
    } else if (strncmp(req, "GET /gzc ", 9) == 0) {
        send_encoded(s, "gzip", gz_buf, gz_len, true);
        reply = "";
        ko = 1;
    } else if (strncmp(req, "GET /zl ", 8) == 0) {
        send_encoded(s, "deflate", zl_buf, zl_len, false);
        reply = "";
        ko = 1;
    } else if (strncmp(req, "GET /gzcut ", 11) == 0) {
        send_encoded(s, "gzip", gz_buf, gz_len - 8, false);   // the stream stops inside its data
        reply = "";
    } else if (strncmp(req, "GET /gzbad ", 11) == 0) {
        static const unsigned char junk[] = { 0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 3, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff };
        send_encoded(s, "gzip", junk, sizeof junk, false);
        reply = "";
    } else if (strncmp(req, "GET /gzbig ", 11) == 0) {
        send_encoded(s, "gzip", big_buf, big_len, false);
        reply = "";
        ko = 1;
    } else if (strncmp(req, "GET /br ", 8) == 0) {
        reply = "HTTP/1.1 200 OK\r\nContent-Encoding: br\r\nContent-Length: 6\r\n\r\nbrbody";
        ko = 1;
    } else if (strncmp(req, "GET /setc ", 10) == 0)
        reply = "HTTP/1.1 302 Found\r\nSet-Cookie: sid=abc; Path=/\r\nSet-Cookie: t=1; Path=/other\r\n"
                "Location: /ok\r\nContent-Length: 0\r\n\r\n";
    else if (strncmp(req, "GET /k1 ", 8) == 0 || strncmp(req, "GET /kshut ", 11) == 0) {
        reply = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nk1";
        ko = 1;
    } else if (strncmp(req, "GET /kc ", 8) == 0) {
        reply = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n2\r\nkc\r\n0\r\n\r\n";
        ko = 1;
    } else if (strncmp(req, "GET /kclose ", 12) == 0) {
        reply = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\nConnection: close\r\n\r\nkx";
        ko = 1;
    } else if (strncmp(req, "GET /k10 ", 9) == 0) {
        reply = "HTTP/1.0 200 OK\r\nContent-Length: 2\r\n\r\nk0";
        ko = 1;
    } else if (strncmp(req, "GET /kuntil ", 12) == 0) {
        reply = "HTTP/1.1 200 OK\r\n\r\nuntil close";
    } else if (strncmp(req, "GET /kextra ", 12) == 0) {
        reply = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nk1HTTP/1.1 200 OK\r\n\r\n";
        ko = 1;
    } else if (strncmp(req, "GET /kr ", 8) == 0) {
        reply = "HTTP/1.1 302 Found\r\nLocation: /k1\r\nContent-Length: 0\r\n\r\n";
        ko = 1;
    } else if (strncmp(req, "GET /kbody ", 11) == 0) {
        memset(big_reply, 'b', sizeof big_reply - 1);
        char head[128];
        snprintf(head, sizeof head, "HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n", 200);
        send(s, head, strlen(head), 0);
        send(s, big_reply, 100, 0);                 // half the body, then wait for the cancel
        while (stall_hold)
            usleep(10000);
        return 0;
    } else if (strncmp(req, "POST /kpost ", 12) == 0) {
        posts++;
        reply = "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nok";
        ko = 1;
    } else if (strncmp(req, "GET /ok ", 8) == 0)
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
    if (ko && strncmp(req, "GET /kshut ", 11) == 0) {     // goes away while idle
        usleep(100000);
        return 0;
    }
    return ko;
}

static void *serve_conn(void *arg)
{
    int s = (int)(long)arg;
    while (serve_one(s))
        ;
    close(s);
    return NULL;
}

// One thread per connection, so a kept-open one does not block the next accept.
static void *server(void *arg)
{
    (void)arg;
    for (;;) {
        int s = accept(lis, NULL, NULL);
        if (s < 0)
            return NULL;
        accepts++;
        pthread_t t;
        pthread_create(&t, NULL, serve_conn, (void *)(long)s);
        pthread_detach(t);
    }
}

// --- the client side

typedef struct {
    char body[256];
    size_t n;
    int lines, heads, redirecting_heads, status;
    bool inflated;
    size_t bign;                // big_body: bytes seen
    int bigbad;
    char final_url[256];
    char trace[1024];
} got_t;

static void c_line(void *u, const http_resp_t *r, const char *l, size_t n)
{ (void)r; (void)l; (void)n; ((got_t *)u)->lines++; }

static int c_headers(void *u, const http_resp_t *r, const char *url, bool redirecting)
{
    got_t *g = u;
    g->heads++;
    g->inflated = r->inflated;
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

// Checks the 200 KB body against big_plain as it arrives.
static int big_body(void *u, const char *b, size_t n)
{
    got_t *s = u;
    if (s->bign + n > BIG_PLAIN || memcmp(b, big_plain + s->bign, n) != 0)
        s->bigbad = 1;
    s->bign += n;
    return 0;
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
    signal(SIGPIPE, SIG_IGN);       // a send on a connection the server closed: EPIPE, not a signal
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


    // --- gzip (17.5b)
    gz_len = deflate_to(gz_buf, sizeof gz_buf, gz_text, strlen(gz_text), 16 + 15);
    zl_len = deflate_to(zl_buf, sizeof zl_buf, gz_text, strlen(gz_text), 15);
    big_plain = malloc(BIG_PLAIN);
    for (size_t i = 0; i < BIG_PLAIN; i++)
        big_plain[i] = (unsigned char)('a' + i % 10 + (i / 1000) % 7);
    big_len = deflate_to(big_buf, sizeof big_buf, big_plain, BIG_PLAIN, 16 + 15);
    CHECK(gz_len > 0 && zl_len > 0 && big_len > 0);
    static const char *const gz_paths[] = { "/gz", "/gzc", "/zl" };
    for (size_t i = 0; i < sizeof gz_paths / sizeof *gz_paths; i++) {
        rq = make(&g, "GET", gz_paths[i], 0);
        rq.gzip = true;
        CHECK(http_run(&rq, err, sizeof err) == 0 && strcmp(g.body, gz_text) == 0 && g.inflated);
        CHECK(strstr(last_request, "Accept-Encoding: gzip, deflate\r\n") != NULL);
    }
    // the caller's own Accept-Encoding is not doubled
    {
        const char *ae[] = { "Accept-Encoding: gzip" };
        rq = make(&g, "GET", "/gz", 0);
        rq.gzip = true;
        rq.headers = ae;
        rq.nheaders = 1;
        CHECK(http_run(&rq, err, sizeof err) == 0 && strcmp(g.body, gz_text) == 0);
        CHECK(strstr(last_request, "Accept-Encoding: gzip, deflate") == NULL && strstr(last_request, "Accept-Encoding: gzip\r\n") != NULL);
    }
    // a truncated stream, and corrupt bytes
    rq = make(&g, "GET", "/gzcut", 0);
    rq.gzip = true;
    CHECK(http_run(&rq, err, sizeof err) == -1 && errno == EPROTO && strstr(err, "127.0.0.1") != NULL);
    rq = make(&g, "GET", "/gzbad", 0);
    rq.gzip = true;
    CHECK(http_run(&rq, err, sizeof err) == -1 && errno == EPROTO);
    // gzip off: the bytes pass as they came; br is never inflated
    rq = make(&g, "GET", "/gz", 0);
    CHECK(http_run(&rq, err, sizeof err) == 0 && g.n == gz_len && memcmp(g.body, gz_buf, gz_len) == 0 && !g.inflated);
    CHECK(strstr(last_request, "Accept-Encoding") == NULL);
    rq = make(&g, "GET", "/br", 0);
    rq.gzip = true;
    CHECK(http_run(&rq, err, sizeof err) == 0 && strcmp(g.body, "brbody") == 0 && !g.inflated);
    // a body that inflates to 200 KB arrives whole and in order
    {
        rq = make(&g, "GET", "/gzbig", 0);
        rq.gzip = true;
        rq.on_body = big_body;
        CHECK(http_run(&rq, err, sizeof err) == 0 && g.bign == BIG_PLAIN && !g.bigbad);
    }
    // with a pool: a gzip body that ends where Content-Length ends keeps the connection
    {
        http_pool *gp = http_pool_new(2, 30);
        int ga = accepts;
        for (int i = 0; i < 2; i++) {
            rq = make(&g, "GET", "/gz", 0);
            rq.gzip = true;
            rq.pool = gp;
            CHECK(http_run(&rq, err, sizeof err) == 0 && strcmp(g.body, gz_text) == 0);
        }
        CHECK(http_pool_idle(gp) == 1 && accepts == ga + 1);
        rq = make(&g, "GET", "/gzcut", 0);      // a bad stream is not kept
        rq.gzip = true;
        rq.pool = gp;
        CHECK(http_run(&rq, err, sizeof err) == -1 && errno == EPROTO);
        http_pool_free(gp);
    }
    free(big_plain);

    // --- keep-alive (17.5a)
    http_pool *pool = http_pool_new(2, 30);
    CHECK(pool != NULL);
    int a0 = accepts;
    rq = make(&g, "GET", "/k1", 0);
    rq.pool = pool;
    CHECK(http_run(&rq, err, sizeof err) == 0 && strcmp(g.body, "k1") == 0);
    CHECK(http_pool_idle(pool) == 1 && accepts == a0 + 1);
    CHECK(strstr(last_request, "Connection: keep-alive") != NULL);
    rq = make(&g, "GET", "/k1", 0);
    rq.pool = pool;
    CHECK(http_run(&rq, err, sizeof err) == 0 && strcmp(g.body, "k1") == 0);
    CHECK(http_pool_idle(pool) == 1 && accepts == a0 + 1);
    CHECK(strstr(g.trace, "* reusing connection to 127.0.0.1") != NULL && strstr(g.trace, "* connection kept") != NULL);

    // chunked bodies are kept too
    rq = make(&g, "GET", "/kc", 0);
    rq.pool = pool;
    CHECK(http_run(&rq, err, sizeof err) == 0 && strcmp(g.body, "kc") == 0);
    CHECK(http_pool_idle(pool) == 1 && accepts == a0 + 1);

    // without a pool: a new connection each time, Connection: close
    rq = make(&g, "GET", "/k1", 0);
    CHECK(http_run(&rq, err, sizeof err) == 0 && accepts == a0 + 2);
    CHECK(strstr(last_request, "Connection: close") != NULL);
    CHECK(http_pool_idle(pool) == 1);

    // not kept: Connection: close, HTTP/1.0, a body until close, bytes after the response
    static const char *const no_keep[] = { "/kclose", "/k10", "/kuntil", "/kextra" };
    http_pool_free(pool);
    pool = http_pool_new(2, 30);
    for (size_t i = 0; i < sizeof no_keep / sizeof *no_keep; i++) {
        a0 = accepts;
        rq = make(&g, "GET", no_keep[i], 0);
        rq.pool = pool;
        CHECK(http_run(&rq, err, sizeof err) == 0 && g.status == 200);
        CHECK(http_pool_idle(pool) == 0);
        rq = make(&g, "GET", no_keep[i], 0);
        rq.pool = pool;
        CHECK(http_run(&rq, err, sizeof err) == 0 && accepts == a0 + 2);
    }

    // on_headers returns 1 (stop without the body): not kept
    rq = make(&g, "GET", "/k1", 0);
    rq.pool = pool;
    rq.on_headers = skip_body;
    CHECK(http_run(&rq, err, sizeof err) == 0 && g.n == 0 && http_pool_idle(pool) == 0);

    // cancelled in the middle of the body: not kept, and the server sees the close
    stall_hold = 1;
    CHECK(pipe(pfd) == 0);
    rq = make(&g, "GET", "/kbody", 0);
    rq.pool = pool;
    rq.cancel_fd = pfd[0];
    pthread_create(&ct, NULL, cancel_thread, &pfd[1]);
    CHECK(http_run(&rq, err, sizeof err) == -1 && errno == ECANCELED);
    pthread_join(ct, NULL);
    stall_hold = 0;
    CHECK(http_pool_idle(pool) == 0);
    close(pfd[0]);
    close(pfd[1]);

    // a redirect to the same server: one connection for both hops
    a0 = accepts;
    rq = make(&g, "GET", "/kr", 3);
    rq.pool = pool;
    CHECK(http_run(&rq, err, sizeof err) == 0 && g.status == 200 && strcmp(g.body, "k1") == 0);
    CHECK(g.heads == 2 && accepts == a0 + 1 && http_pool_idle(pool) == 1);

    // the server closes the idle connection: a GET is retried once on a new one
    http_pool_free(pool);
    pool = http_pool_new(2, 30);
    a0 = accepts;
    rq = make(&g, "GET", "/kshut", 0);
    rq.pool = pool;
    CHECK(http_run(&rq, err, sizeof err) == 0 && http_pool_idle(pool) == 1);
    usleep(300000);
    rq = make(&g, "GET", "/k1", 0);
    rq.pool = pool;
    CHECK(http_run(&rq, err, sizeof err) == 0 && strcmp(g.body, "k1") == 0);
    CHECK(accepts == a0 + 2 && strstr(g.trace, "retrying") != NULL);

    // ... but a POST is not: it fails, and the server saw no second copy
    http_pool_free(pool);
    pool = http_pool_new(2, 30);
    rq = make(&g, "GET", "/kshut", 0);
    rq.pool = pool;
    CHECK(http_run(&rq, err, sizeof err) == 0 && http_pool_idle(pool) == 1);
    usleep(300000);
    rq = make(&g, "POST", "/kpost", 0);
    rq.pool = pool;
    rq.body = "a=1";
    rq.body_len = 3;
    CHECK(http_run(&rq, err, sizeof err) == -1 && err[0] != '\0');
    CHECK(posts == 0);

    // max_idle 1 with two hosts (same server, two names): the older one is closed
    http_pool_free(pool);
    pool = http_pool_new(1, 30);
    rq = make(&g, "GET", "/k1", 0);
    rq.pool = pool;
    CHECK(http_run(&rq, err, sizeof err) == 0 && http_pool_idle(pool) == 1);
    char url2[128];
    snprintf(url2, sizeof url2, "http://localhost:%d/k1", port);
    rq.url = url2;
    CHECK(http_run(&rq, err, sizeof err) == 0 && http_pool_idle(pool) == 1);
    a0 = accepts;
    rq = make(&g, "GET", "/k1", 0);       // the first name's connection was closed to make room
    rq.pool = pool;
    CHECK(http_run(&rq, err, sizeof err) == 0 && accepts == a0 + 1);

    // idle_secs: an older connection is not reused
    http_pool_free(pool);
    pool = http_pool_new(2, 1);
    rq = make(&g, "GET", "/k1", 0);
    rq.pool = pool;
    CHECK(http_run(&rq, err, sizeof err) == 0 && http_pool_idle(pool) == 1);
    sleep(2);
    a0 = accepts;
    CHECK(http_pool_idle(pool) == 0);
    CHECK(http_run(&rq, err, sizeof err) == 0 && accepts == a0 + 1);
    http_pool_free(pool);

    CHECK(http_pool_new(0, 30) == NULL && errno == EINVAL);
    CHECK(http_pool_new(1, 0) == NULL && errno == EINVAL);
    http_pool_free(NULL);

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
