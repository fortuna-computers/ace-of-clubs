// Host test for news_job.c: a loopback server thread answers (or stalls) and the worker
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

#include "news_job.h"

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

static const char JSON[] = "{\"response\":{\"status\":\"ok\",\"results\":[]}}";
static const char DENIED[] = "{\"message\":\"Unauthorized\"}";

typedef enum { S_PLAIN, S_CHUNKED, S_401, S_REDIRECT, S_STALL, S_BIG, S_HUGE } mode_t_;
static volatile mode_t_ mode;
static int lis, port;
static char request[512];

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

static void reply(int s, const char *head, const char *body, size_t n)
{
    char buf[256];
    snprintf(buf, sizeof buf, "HTTP/1.1 %s\r\nContent-Length: %zu\r\nConnection: close\r\n\r\n", head, n);
    send_all(s, buf, strlen(buf));
    send_all(s, body, n);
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
            reply(s, "200 OK", JSON, strlen(JSON));
            break;
        case S_CHUNKED: {
            const char *head = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nConnection: close\r\n\r\n";
            send_all(s, head, strlen(head));
            size_t n = strlen(JSON), half = n / 2;
            char h[32];
            snprintf(h, sizeof h, "%zx\r\n", half);
            send_all(s, h, strlen(h));
            send_all(s, JSON, half);
            send_all(s, "\r\n", 2);
            snprintf(h, sizeof h, "%zx\r\n", n - half);
            send_all(s, h, strlen(h));
            send_all(s, JSON + half, n - half);
            send_all(s, "\r\n0\r\n\r\n", 7);
            break;
        }
        case S_401:
            reply(s, "401 Unauthorized", DENIED, strlen(DENIED));
            break;
        case S_REDIRECT:
            if (c == 0) {
                const char *r = "HTTP/1.1 302 Found\r\nLocation: /final\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                send_all(s, r, strlen(r));
            } else {
                reply(s, "200 OK", JSON, strlen(JSON));
            }
            break;
        case S_STALL: {
            struct pollfd p = { .fd = s, .events = POLLIN };
            poll(&p, 1, 3000);   // until the client closes, at most 3 s
            break;
        }
        case S_BIG:
        case S_HUGE: {
            size_t n = mode == S_BIG ? 40000 : NEWS_MAX_ANSWER + 1000;
            char *body = malloc(n);
            memset(body, 'a', n);
            reply(s, "200 OK", body, n);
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
static nj_msg next(int fd, int ms)
{
    nj_msg m = { (nj_kind)-1, 0 };
    struct pollfd p = { .fd = fd, .events = POLLIN };
    if (poll(&p, 1, ms) == 1 && read(fd, &m, sizeof m) != (ssize_t)sizeof m)
        m.kind = (nj_kind)-1;
    return m;
}

// One request of path against the server in mode m (conns connections); returns the last
// message's kind and fills the finish outputs.
static nj_kind run(mode_t_ m, int conns, const char *path, char **body, size_t *len, int *status,
                   char *err, size_t es, int *progress)
{
    lis = listen_any();
    mode = m;
    pthread_t t;
    pthread_create(&t, NULL, serve, (void *)(long)conns);
    char url[128];
    snprintf(url, sizeof url, "http://127.0.0.1:%d%s", port, path);
    int fd = -1;
    news_job *j = news_job_start(url, &fd);
    CHECK(j != NULL && fd >= 0);
    nj_msg msg;
    int prog = 0;
    while ((msg = next(fd, 5000)).kind == NJ_PROGRESS)
        prog++;
    if (progress != NULL)
        *progress = prog;
    news_job_finish(j, body, len, status, err, es);
    close(lis);
    pthread_cancel(t);   // a server still waiting for a connection that never came
    pthread_join(t, NULL);
    return msg.kind;
}

static void test_plain_and_chunked(void)
{
    for (mode_t_ m = S_PLAIN; m <= S_CHUNKED; m++) {
        char *body = NULL;
        size_t len = 0;
        int status = 0;
        char err[64] = "x";
        CHECK(run(m, 1, "/search?api-key=k", &body, &len, &status, err, sizeof err, NULL) == NJ_DONE);
        CHECK(status == 200 && err[0] == '\0');
        CHECK(body != NULL && len == strlen(JSON) && strcmp(body, JSON) == 0);
        CHECK(strncmp(request, "GET /search?api-key=k HTTP/1.1\r\n", 32) == 0);
        CHECK(strstr(request, "User-Agent: ace-news/1\r\n") != NULL);
        CHECK(strstr(request, "Accept-Encoding") == NULL);
        free(body);
    }
}

static void test_401(void)
{
    char *body = NULL;
    size_t len = 0;
    int status = 0;
    char err[64] = "x";
    CHECK(run(S_401, 1, "/search", &body, &len, &status, err, sizeof err, NULL) == NJ_DONE);
    CHECK(status == 401 && err[0] == '\0');   // the caller reads the error JSON
    CHECK(body != NULL && strcmp(body, DENIED) == 0);
    free(body);
}

static void test_redirect(void)
{
    char *body = NULL;
    int status = 0;
    char err[64] = "";
    CHECK(run(S_REDIRECT, 2, "/old", &body, NULL, &status, err, sizeof err, NULL) == NJ_DONE);
    CHECK(status == 200 && body != NULL && strcmp(body, JSON) == 0);
    CHECK(strncmp(request, "GET /final ", 11) == 0);
    free(body);
}

static void test_progress(void)
{
    char *body = NULL;
    size_t len = 0;
    int progress = 0;
    CHECK(run(S_BIG, 1, "/big", &body, &len, NULL, NULL, 0, &progress) == NJ_DONE);
    CHECK(progress >= 2 && len == 40000);
    free(body);
}

static void test_too_big(void)
{
    char *body = (char *)1;
    size_t len = 1;
    char err[64] = "";
    CHECK(run(S_HUGE, 1, "/huge", &body, &len, NULL, err, sizeof err, NULL) == NJ_FAILED);
    CHECK(body == NULL && len == 0 && strcmp(err, "answer over 1 MB") == 0);
}

static void test_refused(void)
{
    close(listen_any());   // a port nobody listens on
    char url[64];
    snprintf(url, sizeof url, "http://127.0.0.1:%d/x", port);
    int fd = -1;
    news_job *j = news_job_start(url, &fd);
    CHECK(j != NULL);
    CHECK(next(fd, 3000).kind == NJ_FAILED);
    char *body = (char *)1;
    char err[128] = "";
    news_job_finish(j, &body, NULL, NULL, err, sizeof err);
    CHECK(body == NULL && strstr(err, "127.0.0.1") != NULL);
    printf("refused: %s\n", err);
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
    news_job *j = news_job_start(url, &fd);
    CHECK(j != NULL);
    CHECK((int)next(fd, 500).kind == -1);   // nothing yet: the server stalls
    long t0 = now_ms();
    news_job_cancel(j);
    CHECK(next(fd, 1000).kind == NJ_CANCELLED);
    CHECK(now_ms() - t0 < 1000);
    char err[64] = "";
    char *body = (char *)1;
    news_job_finish(j, &body, NULL, NULL, err, sizeof err);
    CHECK(body == NULL && strcmp(err, "cancelled") == 0);
    pthread_join(t, NULL);
    close(lis);
}

int main(void)
{
    test_plain_and_chunked();
    test_401();
    test_redirect();
    test_progress();
    test_too_big();
    test_refused();
    test_cancel();
    printf("test_news_job: %s\n", failed == 0 ? "ok" : "FAILED");
    return failed != 0;
}
