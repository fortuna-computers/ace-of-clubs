// Host test for http_fetch: a loopback server thread per connection answers canned responses.
// The TLS calls are stubbed (https is not exercised here; the board does).
#include "http_fetch.h"

#include <ace/tls.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include <zlib.h>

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

static int lis, port;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static int open_now, open_max;      // connections being served now, and the most at once
static volatile int hold;           // /hold waits until this is 0
static char last_ua[128];
static unsigned char gz_buf[256];
static size_t gz_len;
static const char gz_text[] = "hello gzip world";

static void send_str(int s, const char *m) { (void)!send(s, m, strlen(m), MSG_NOSIGNAL); }

static void *serve_conn(void *arg)
{
    int s = (int)(long)arg;
    pthread_mutex_lock(&mu);
    if (++open_now > open_max)
        open_max = open_now;
    pthread_mutex_unlock(&mu);

    char req[4096];
    size_t n = 0;
    while (n < sizeof req - 1) {
        ssize_t r = recv(s, req + n, sizeof req - 1 - n, 0);
        if (r <= 0)
            goto out;
        n += (size_t)r;
        req[n] = '\0';
        if (strstr(req, "\r\n\r\n") != NULL)
            break;
    }
    char *ua = strstr(req, "User-Agent: ");
    if (ua != NULL) {
        size_t l = strcspn(ua + 12, "\r");
        snprintf(last_ua, sizeof last_ua, "%.*s", (int)l, ua + 12);
    }
    char head[400];
    if (strncmp(req, "GET /ok ", 8) == 0) {
        send_str(s, "HTTP/1.1 200 OK\r\nContent-Length: 5\r\nConnection: close\r\n\r\nhello");
    } else if (strncmp(req, "GET /nf ", 8) == 0) {
        const char *m = "HTTP/1.1 404 Not Found\r\nContent-Length: 4\r\nConnection: close\r\n\r\ngone";
        send(s, m, strlen(m), 0);
    } else if (strncmp(req, "GET /empty ", 11) == 0) {
        const char *m = "HTTP/1.1 204 No Content\r\nConnection: close\r\n\r\n";
        send(s, m, strlen(m), 0);
    } else if (strncmp(req, "GET /big ", 9) == 0) {
        char body[1000];
        memset(body, 'b', sizeof body);
        snprintf(head, sizeof head, "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", sizeof body);
        send(s, head, strlen(head), 0);
        send(s, body, sizeof body, MSG_NOSIGNAL);
    } else if (strncmp(req, "GET /gz ", 8) == 0) {
        snprintf(head, sizeof head, "HTTP/1.1 200 OK\r\nContent-Encoding: gzip\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", gz_len);
        send(s, head, strlen(head), 0);
        send(s, gz_buf, gz_len, 0);
    } else if (strncmp(req, "GET /ua ", 8) == 0) {
        snprintf(head, sizeof head, "HTTP/1.1 200 OK\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n%s", strlen(last_ua), last_ua);
        send(s, head, strlen(head), 0);
    } else if (strncmp(req, "GET /slow", 9) == 0) {
        usleep(150000);
        send_str(s, "HTTP/1.1 200 OK\r\nContent-Length: 4\r\nConnection: close\r\n\r\nslow");
    } else if (strncmp(req, "GET /hold", 9) == 0) {
        while (hold)
            usleep(10000);
        send_str(s, "HTTP/1.1 200 OK\r\nContent-Length: 4\r\nConnection: close\r\n\r\nheld");
    } else {
        send_str(s, "HTTP/1.1 500 Oops\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    }
out:
    close(s);
    pthread_mutex_lock(&mu);
    open_now--;
    pthread_mutex_unlock(&mu);
    return NULL;
}

static void *server(void *arg)
{
    (void)arg;
    for (;;) {
        int s = accept(lis, NULL, NULL);
        if (s < 0)
            return NULL;
        pthread_t t;
        pthread_create(&t, NULL, serve_conn, (void *)(long)s);
        pthread_detach(t);
    }
}

static char url[128];
static const char *u(const char *path)
{
    snprintf(url, sizeof url, "http://127.0.0.1:%d%s", port, path);
    return url;
}

// Waits up to ms for the pipe, then takes every result there is. Returns how many.
static int collect(http_fetcher *f, int fd, http_fetch_result *out, int want, int ms)
{
    int got = 0;
    for (int waited = 0; got < want && waited < ms; waited += 10) {
        struct pollfd p = { .fd = fd, .events = POLLIN };
        if (poll(&p, 1, 10) > 0)
            while (got < want && http_fetch_next(f, &out[got]) == 1)
                got++;
    }
    return got;
}

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

int main(void)
{
    signal(SIGPIPE, SIG_IGN);
    for (port = 47300; port < 47340; port++) {
        lis = net_listen_tcp(port, 8);
        if (lis >= 0)
            break;
    }
    CHECK(lis >= 0);
    net_set_blocking(lis, true);
    pthread_t th;
    pthread_create(&th, NULL, server, NULL);

    z_stream z;
    memset(&z, 0, sizeof z);
    deflateInit2(&z, 6, Z_DEFLATED, 16 + 15, 8, Z_DEFAULT_STRATEGY);
    z.next_in = (Bytef *)gz_text;
    z.avail_in = (uInt)strlen(gz_text);
    z.next_out = gz_buf;
    z.avail_out = sizeof gz_buf;
    deflate(&z, Z_FINISH);
    gz_len = sizeof gz_buf - z.avail_out;
    deflateEnd(&z);

    int fd = -1;
    http_fetch_result r[8];

    // bad arguments
    CHECK(http_fetcher_new(NULL, 0, 1000, NULL, &fd) == NULL && errno == EINVAL);
    CHECK(http_fetcher_new(NULL, 5, 1000, NULL, &fd) == NULL && errno == EINVAL);
    CHECK(http_fetcher_new(NULL, 1, 0, NULL, &fd) == NULL && errno == EINVAL);
    http_fetcher_free(NULL);

    http_fetcher *f = http_fetcher_new(NULL, 2, 1 << 20, "acetest/1", &fd);
    CHECK(f != NULL && fd >= 0);
    CHECK(http_fetch_add(f, "", 1) == -1 && errno == EINVAL);
    CHECK(http_fetch_next(f, &r[0]) == 0);

    // one GET
    CHECK(http_fetch_add(f, u("/ok"), 7) == 0);
    CHECK(collect(f, fd, r, 1, 3000) == 1);
    CHECK(r[0].tag == 7 && r[0].status == 200 && r[0].len == 5 && r[0].truncated == 0 && r[0].err[0] == '\0');
    CHECK(r[0].body != NULL && strcmp(r[0].body, "hello") == 0 && r[0].body[r[0].len] == '\0');
    free(r[0].body);

    // the User-Agent
    CHECK(http_fetch_add(f, u("/ua"), 1) == 0);
    CHECK(collect(f, fd, r, 1, 3000) == 1 && r[0].body != NULL && strcmp(r[0].body, "acetest/1") == 0);
    free(r[0].body);

    // 404 is a result; a 204 has no body
    CHECK(http_fetch_add(f, u("/nf"), 2) == 0);
    CHECK(collect(f, fd, r, 1, 3000) == 1 && r[0].status == 404 && r[0].err[0] == '\0' && strcmp(r[0].body, "gone") == 0);
    free(r[0].body);
    CHECK(http_fetch_add(f, u("/empty"), 3) == 0);
    CHECK(collect(f, fd, r, 1, 3000) == 1 && r[0].status == 204 && r[0].body == NULL && r[0].len == 0);

    // gzip arrives inflated
    CHECK(http_fetch_add(f, u("/gz"), 4) == 0);
    CHECK(collect(f, fd, r, 1, 3000) == 1 && r[0].status == 200 && r[0].body != NULL && strcmp(r[0].body, gz_text) == 0);
    free(r[0].body);

    // five adds, two at a time: never more than two connections, every tag once
    open_max = 0;
    for (int i = 0; i < 5; i++)
        CHECK(http_fetch_add(f, u("/slow"), 10 + i) == 0);
    CHECK(collect(f, fd, r, 5, 5000) == 5);
    int seen = 0;
    for (int i = 0; i < 5; i++) {
        CHECK(r[i].status == 200 && strcmp(r[i].body, "slow") == 0);
        seen |= 1 << (r[i].tag - 10);
        free(r[i].body);
    }
    CHECK(seen == 0x1f);
    CHECK(open_max == 2);

    // max_bytes cuts the body
    http_fetcher_free(f);
    f = http_fetcher_new(NULL, 1, 100, NULL, &fd);
    CHECK(f != NULL);
    CHECK(http_fetch_add(f, u("/big"), 5) == 0);
    CHECK(collect(f, fd, r, 1, 3000) == 1);
    CHECK(r[0].status == 200 && r[0].len == 100 && r[0].truncated == 1 && r[0].err[0] == '\0');
    CHECK(r[0].body != NULL && r[0].body[100] == '\0' && r[0].body[99] == 'b');
    free(r[0].body);
    http_fetcher_free(f);

    // clear with 2 running and 3 waiting: no result at all, and free is quick
    hold = 1;
    f = http_fetcher_new(NULL, 2, 1 << 20, NULL, &fd);
    CHECK(f != NULL);
    for (int i = 0; i < 5; i++)
        CHECK(http_fetch_add(f, u("/hold"), i) == 0);
    usleep(200000);
    http_fetch_clear(f);
    hold = 0;
    usleep(300000);
    CHECK(http_fetch_next(f, &r[0]) == 0);
    // and the fetcher still works afterwards
    CHECK(http_fetch_add(f, u("/ok"), 99) == 0);
    CHECK(collect(f, fd, r, 1, 3000) == 1 && r[0].tag == 99 && r[0].status == 200);
    free(r[0].body);
    long t0 = now_ms();
    hold = 1;
    for (int i = 0; i < 3; i++)
        CHECK(http_fetch_add(f, u("/hold"), i) == 0);
    usleep(100000);
    http_fetcher_free(f);        // runs and waits are cancelled
    CHECK(now_ms() - t0 < 1000);
    hold = 0;

    // a finished result that was not taken is dropped by clear too
    f = http_fetcher_new(NULL, 2, 1 << 20, NULL, &fd);
    CHECK(http_fetch_add(f, u("/ok"), 1) == 0);
    usleep(300000);
    http_fetch_clear(f);
    CHECK(http_fetch_next(f, &r[0]) == 0);
    http_fetcher_free(f);

    // a refused connection is a result that names the host
    close(lis);
    shutdown(lis, SHUT_RDWR);
    pthread_cancel(th);
    pthread_join(th, NULL);
    f = http_fetcher_new(NULL, 1, 1000, NULL, &fd);
    CHECK(http_fetch_add(f, u("/ok"), 3) == 0);
    CHECK(collect(f, fd, r, 1, 3000) == 1);
    CHECK(r[0].status == 0 && r[0].body == NULL && strstr(r[0].err, "127.0.0.1") != NULL);
    http_fetcher_free(f);

    if (failed == 0)
        printf("test_http_fetch: ok\n");
    return failed != 0;
}
