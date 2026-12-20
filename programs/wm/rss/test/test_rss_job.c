// Host test for rss_job.c (17.14b): a loopback server thread answers (or stalls) and the worker
// reports through its message pipe. The TLS calls are stubbed (https is the board's).
#include <ace/tls.h>
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "rss_job.h"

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

static const char FEED[] =
    "<?xml version=\"1.0\"?><rss version=\"2.0\"><channel><title>Test feed</title>"
    "<item><title>One</title><link>http://e/1</link></item>"
    "<item><title>Two</title><link>http://e/2</link></item></channel></rss>";

#define CHUNK_HEAD "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n"
#define REDIR_HEAD "HTTP/1.1 302 Found\r\nLocation: /feed.xml\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"

static int lis, port;
static char request[512];

// What the server does with the connection it accepts.
typedef enum { S_PLAIN, S_CHUNKED, S_404, S_REDIRECT, S_HTML, S_STALL, S_BIG, S_PNG } mode_t_;
static volatile mode_t_ mode;

static void send_all(int s, const char *p, size_t n)
{
    while (n > 0) {
        ssize_t w = send(s, p, n, MSG_NOSIGNAL);
        if (w <= 0)
            return;
        p += w;
        n -= (size_t)w;
    }
}

static void reply(int s, const char *head, const char *body)
{
    char buf[512];
    snprintf(buf, sizeof buf, "HTTP/1.1 %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", head, strlen(body));
    send_all(s, buf, strlen(buf));
    send_all(s, body, strlen(body));
}

static void read_request(int s)
{
    size_t n = 0;
    while (n + 1 < sizeof request) {
        ssize_t r = recv(s, request + n, 1, 0);
        if (r <= 0)
            break;
        n++;
        if (n >= 4 && memcmp(request + n - 4, "\r\n\r\n", 4) == 0)
            break;
    }
    request[n] = '\0';
}

static void *serve(void *arg)
{
    int connections = (int)(long)arg;
    for (int c = 0; c < connections; c++) {
        int s = accept(lis, NULL, NULL);
        if (s < 0)
            return NULL;
        read_request(s);
        switch (mode) {
        case S_PLAIN:
            reply(s, "200 OK", FEED);
            break;
        case S_CHUNKED: {
            send_all(s, CHUNK_HEAD, strlen(CHUNK_HEAD));
            size_t n = strlen(FEED), half = n / 2;
            char h[32];
            snprintf(h, sizeof h, "%zx\r\n", half);
            send_all(s, h, strlen(h));
            send_all(s, FEED, half);
            send_all(s, "\r\n", 2);
            snprintf(h, sizeof h, "%zx\r\n", n - half);
            send_all(s, h, strlen(h));
            send_all(s, FEED + half, n - half);
            send_all(s, "\r\n0\r\n\r\n", 7);
            break;
        }
        case S_404:
            reply(s, "404 Not Found", "nothing here");
            break;
        case S_REDIRECT:
            if (c == 0) {
                send_all(s, REDIR_HEAD, strlen(REDIR_HEAD));
            } else {
                reply(s, "200 OK", FEED);
            }
            break;
        case S_HTML:
            reply(s, "200 OK", "<html><body>hello</body></html>");
            break;
        case S_STALL: {
            struct pollfd p = { .fd = s, .events = POLLIN };
            poll(&p, 1, 3000);   // until the client closes, at most 3 s
            break;
        }
        case S_PNG: {   // 3000 bytes of "picture", with a type
            char body[3000];
            memset(body, 'p', sizeof body);
            char head[160];
            snprintf(head, sizeof head, "HTTP/1.1 200 OK\r\nContent-Type: image/png\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", sizeof body);
            send_all(s, head, strlen(head));
            send_all(s, body, sizeof body);
            break;
        }
        case S_BIG: {
            // 40000 bytes of feed: two progress steps of 16 KB.
            size_t pad = 40000;
            char *body = malloc(pad + 200);
            int n = snprintf(body, 100, "<rss version=\"2.0\"><channel><title>Big</title><item><title>x</title><description>");
            memset(body + n, 'a', pad);
            n += (int)pad;
            n += snprintf(body + n, 100, "</description></item></channel></rss>");
            char head[128];
            snprintf(head, sizeof head, "HTTP/1.1 200 OK\r\nContent-Length: %d\r\nConnection: close\r\n\r\n", n);
            send_all(s, head, strlen(head));
            send_all(s, body, (size_t)n);
            free(body);
            break;
        }
        }
        close(s);
    }
    return NULL;
}

static int listen_any(void)
{
    int s = socket(AF_INET, SOCK_STREAM, 0);
    int on = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t al = sizeof a;
    bind(s, (struct sockaddr *)&a, sizeof a);
    listen(s, 2);
    getsockname(s, (struct sockaddr *)&a, &al);
    port = ntohs(a.sin_port);
    return s;
}

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

// The next message, or kind -1 after ms without one.
static rj_msg next(int fd, int ms)
{
    rj_msg m = { (rj_kind)-1, 0 };
    struct pollfd p = { .fd = fd, .events = POLLIN };
    if (poll(&p, 1, ms) == 1 && read(fd, &m, sizeof m) != (ssize_t)sizeof m)
        m.kind = (rj_kind)-1;
    return m;
}

// Runs one fetch of path against the server in mode m (conns connections); returns the last
// message's kind and fills *doc and err.
static rj_kind run(mode_t_ m, int conns, const char *path, rss_doc **doc, char *err, size_t es, int *progress)
{
    lis = listen_any();
    mode = m;
    pthread_t t;
    pthread_create(&t, NULL, serve, (void *)(long)conns);
    char url[128];
    snprintf(url, sizeof url, "http://127.0.0.1:%d%s", port, path);
    int fd = -1;
    rss_job *j = rss_job_start(url, &fd);
    CHECK(j != NULL && fd >= 0);
    rj_msg msg;
    int prog = 0;
    while ((msg = next(fd, 3000)).kind == RJ_PROGRESS)
        prog++;
    if (progress != NULL)
        *progress = prog;
    rss_job_finish(j, doc, err, es);
    close(lis);
    // A server still waiting for a connection that never came is released by a dummy connect.
    pthread_cancel(t);
    pthread_join(t, NULL);
    return msg.kind;
}

static void test_plain_and_chunked(void)
{
    for (mode_t_ m = S_PLAIN; m <= S_CHUNKED; m++) {
        rss_doc *d = NULL;
        char err[64] = "x";
        rj_kind k = run(m, 1, "/feed.xml", &d, err, sizeof err, NULL);
        CHECK(k == RJ_DONE);
        if (k != RJ_DONE) printf("err: %s\n", err);
        CHECK(d != NULL && d->nitems == 2 && strcmp(d->title, "Test feed") == 0);
        if (d == NULL)
            continue;
        CHECK(strcmp(d->items[1].title, "Two") == 0);
        CHECK(err[0] == '\0');
        CHECK(strncmp(request, "GET /feed.xml HTTP/1.1\r\n", 24) == 0);
        rss_free(d);
    }
}

static void test_404(void)
{
    rss_doc *d = (rss_doc *)1;
    char err[64] = "";
    CHECK(run(S_404, 1, "/nope", &d, err, sizeof err, NULL) == RJ_FAILED);
    CHECK(d == NULL);
    CHECK(strcmp(err, "HTTP 404") == 0);
}

static void test_redirect(void)
{
    rss_doc *d = NULL;
    char err[64] = "";
    CHECK(run(S_REDIRECT, 2, "/old", &d, err, sizeof err, NULL) == RJ_DONE);
    CHECK(d != NULL && d->nitems == 2);
    CHECK(strncmp(request, "GET /feed.xml ", 14) == 0);
    rss_free(d);
}

static void test_html(void)
{
    rss_doc *d = (rss_doc *)1;
    char err[128] = "";
    CHECK(run(S_HTML, 1, "/", &d, err, sizeof err, NULL) == RJ_FAILED);
    CHECK(d == NULL);
    CHECK(strstr(err, "not a feed") != NULL);
}

static void test_refused(void)
{
    // A port nobody listens on.
    int s = listen_any();
    close(s);
    char url[64];
    snprintf(url, sizeof url, "http://127.0.0.1:%d/x", port);
    int fd = -1;
    rss_job *j = rss_job_start(url, &fd);
    CHECK(j != NULL);
    rj_msg m = next(fd, 3000);
    CHECK(m.kind == RJ_FAILED);
    rss_doc *d = (rss_doc *)1;
    char err[128] = "";
    rss_job_finish(j, &d, err, sizeof err);
    CHECK(d == NULL && err[0] != '\0');
}

static void test_progress(void)
{
    rss_doc *d = NULL;
    char err[64] = "";
    int progress = 0;
    CHECK(run(S_BIG, 1, "/big", &d, err, sizeof err, &progress) == RJ_DONE);
    CHECK(progress >= 2);
    CHECK(d != NULL && d->nitems == 1);
    rss_free(d);
}

static void test_cancel(void)
{
    lis = listen_any();
    mode = S_STALL;
    pthread_t t;
    pthread_create(&t, NULL, serve, (void *)1L);
    char url[64];
    snprintf(url, sizeof url, "http://127.0.0.1:%d/slow", port);
    int fd = -1;
    rss_job *j = rss_job_start(url, &fd);
    CHECK(j != NULL);
    rj_msg m = next(fd, 500);
    CHECK((int)m.kind == -1);   // nothing yet: the server stalls
    long t0 = now_ms();
    rss_job_cancel(j);
    m = next(fd, 1000);
    CHECK(m.kind == RJ_CANCELLED);
    CHECK(now_ms() - t0 < 1000);
    char err[64] = "";
    rss_doc *d = (rss_doc *)1;
    rss_job_finish(j, &d, err, sizeof err);
    CHECK(d == NULL && strcmp(err, "cancelled") == 0);
    pthread_join(t, NULL);
    close(lis);
}

// Raw mode: one fetch against the server in mode m with the cap max.
static rj_kind run_raw(mode_t_ m, size_t max, char **data, size_t *len, char *ctype, char *err, size_t es)
{
    lis = listen_any();
    mode = m;
    pthread_t t;
    pthread_create(&t, NULL, serve, (void *)1L);
    char url[64];
    snprintf(url, sizeof url, "http://127.0.0.1:%d/p.png", port);
    int fd = -1;
    rss_job *j = rss_job_start_raw(url, max, &fd);
    CHECK(j != NULL && fd >= 0);
    rj_msg msg;
    while ((msg = next(fd, 3000)).kind == RJ_PROGRESS)
        ;
    rss_job_finish_raw(j, data, len, ctype, 96, err, es);
    close(lis);
    pthread_cancel(t);
    pthread_join(t, NULL);
    return msg.kind;
}

static void test_raw(void)
{
    char *data = NULL, ctype[96] = "x", err[64] = "x";
    size_t len = 0;
    CHECK(run_raw(S_PNG, 1024 * 1024, &data, &len, ctype, err, sizeof err) == RJ_DONE);
    CHECK(data != NULL && len == 3000 && data[0] == 'p' && data[3000] == '\0');
    CHECK(strcmp(ctype, "image/png") == 0);
    CHECK(err[0] == '\0');
    free(data);

    data = (char *)1;
    CHECK(run_raw(S_PNG, 2048, &data, &len, ctype, err, sizeof err) == RJ_FAILED);
    CHECK(data == NULL && len == 0);
    CHECK(strcmp(err, "over 2 KB") == 0);

    CHECK(run_raw(S_404, 1024 * 1024, &data, &len, ctype, err, sizeof err) == RJ_FAILED);
    CHECK(data == NULL && strcmp(err, "HTTP 404") == 0);

    // A body under the cap (the message for whole megabytes reads "over 1 MB").
    CHECK(run_raw(S_BIG, 1024 * 1024, &data, &len, ctype, err, sizeof err) == RJ_DONE);   // 40 KB: fits
    free(data);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    test_plain_and_chunked();
    test_404();
    test_redirect();
    test_html();
    test_refused();
    test_progress();
    test_cancel();
    test_raw();
    if (failed == 0)
        printf("test_rss_job: ok\n");
    return failed != 0;
}
