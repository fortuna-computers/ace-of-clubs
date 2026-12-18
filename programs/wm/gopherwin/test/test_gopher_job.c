// Host test for gopher_job.c: a loopback server thread answers (or stalls) and
// the worker reports through its message pipe.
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

#include "gopher_job.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

#define BIN_LEN 50000
#define BIG 40000   // over two progress steps of 16 KB

static int lis, port;
static volatile int binary;    // the server sends BIN_LEN odd bytes (\0, ".\r\n" lines)
static volatile int stall;     // the server reads the request and then sends nothing
static char request[256];

static void *serve(void *arg)
{
    (void)arg;
    int s = accept(lis, NULL, NULL);
    if (s < 0)
        return NULL;
    size_t n = 0;
    while (n + 1 < sizeof request) {
        ssize_t r = recv(s, request + n, 1, 0);
        if (r <= 0 || request[n++] == '\n')
            break;
    }
    request[n] = '\0';
    if (stall) {
        struct pollfd p = { .fd = s, .events = POLLIN };
        poll(&p, 1, 3000);   // until the client closes, at most 3 s
    } else if (binary) {
        char *body = malloc(BIN_LEN);
        for (int i = 0; i < BIN_LEN; i++)
            body[i] = (char)(i * 7 % 256);
        memcpy(body + 100, ".\r\n\0.\r\n", 7);
        send(s, body, BIN_LEN, MSG_NOSIGNAL);
        free(body);
    } else {
        char *body = malloc(BIG);
        for (int i = 0; i < BIG; i++)
            body[i] = i % 64 == 63 ? '\n' : 'a' + i % 26;
        memcpy(body, "1Dir\t/dir\tlocalhost\t70\r\n", 24);
        send(s, body, BIG, MSG_NOSIGNAL);
        free(body);
    }
    close(s);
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
    listen(s, 1);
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
static gj_msg next(int fd, int ms)
{
    gj_msg m = { (gj_kind)-1, 0 };
    struct pollfd p = { .fd = fd, .events = POLLIN };
    if (poll(&p, 1, ms) == 1 && read(fd, &m, sizeof m) != (ssize_t)sizeof m)
        m.kind = (gj_kind)-1;
    return m;
}

static void url(gopher_url_t *u, const char *sel)
{
    memset(u, 0, sizeof *u);
    strcpy(u->host, "127.0.0.1");
    u->port = port;
    u->type = '1';
    strcpy(u->selector, sel);
}

static void test_menu(void)
{
    lis = listen_any();
    stall = 0;
    pthread_t t;
    pthread_create(&t, NULL, serve, NULL);
    gopher_url_t u;
    url(&u, "/dir");
    int fd = -1;
    gopher_job *j = gopher_job_start(&u, &fd);
    CHECK(j != NULL && fd >= 0);
    int progress = 0;
    size_t last = 0;
    gj_msg m;
    while ((m = next(fd, 3000)).kind == GJ_PROGRESS) {
        CHECK(m.total > last);
        last = m.total;
        progress++;
    }
    CHECK(progress >= 2);
    CHECK(m.kind == GJ_DONE);
    CHECK(m.total == BIG);
    char *data = NULL;
    size_t len = 0;
    int trunc = -1;
    char err[64] = "x";
    gopher_job_finish(j, &data, &len, &trunc, err, sizeof err);
    CHECK(len == BIG && data != NULL && memcmp(data, "1Dir\t", 5) == 0);
    CHECK(trunc == 0);
    CHECK(err[0] == '\0');
    CHECK(strcmp(request, "/dir\r\n") == 0);
    free(data);
    pthread_join(t, NULL);
    close(lis);
}

static void test_cancel(void)
{
    lis = listen_any();
    stall = 1;
    pthread_t t;
    pthread_create(&t, NULL, serve, NULL);
    gopher_url_t u;
    url(&u, "/slow");
    int fd = -1;
    gopher_job *j = gopher_job_start(&u, &fd);
    CHECK(j != NULL);
    gj_msg m = next(fd, 500);
    CHECK((int)m.kind == -1);   // nothing yet: the server stalls
    long t0 = now_ms();
    gopher_job_cancel(j);
    m = next(fd, 1000);
    CHECK(m.kind == GJ_CANCELLED);
    CHECK(now_ms() - t0 < 1000);
    gopher_job_finish(j, NULL, NULL, NULL, NULL, 0);
    pthread_join(t, NULL);
    close(lis);
}

static void test_file(void)
{
    lis = listen_any();
    stall = 0;
    binary = 1;
    pthread_t t;
    pthread_create(&t, NULL, serve, NULL);
    gopher_url_t u;
    url(&u, "/bin");
    char path[] = "/tmp/test_gopher_job_XXXXXX";
    int tmp = mkstemp(path);
    close(tmp);
    int fd = -1;
    gopher_job *j = gopher_job_start_file(&u, path, &fd);
    CHECK(j != NULL && fd >= 0);
    gj_msg m;
    while ((m = next(fd, 3000)).kind == GJ_PROGRESS)
        ;
    CHECK(m.kind == GJ_DONE);
    CHECK(m.total == BIN_LEN);
    char *data = (char *)1;
    gopher_job_finish(j, &data, NULL, NULL, NULL, 0);
    CHECK(data == NULL);
    pthread_join(t, NULL);
    close(lis);
    FILE *f = fopen(path, "rb");
    unsigned char *got = malloc(BIN_LEN + 1);
    size_t n = f != NULL ? fread(got, 1, BIN_LEN + 1, f) : 0;
    if (f != NULL)
        fclose(f);
    CHECK(n == BIN_LEN);
    int same = n == BIN_LEN;
    for (int i = 0; same && i < BIN_LEN; i++) {
        unsigned char want = (unsigned char)(i * 7 % 256);
        if (i >= 100 && i < 107)
            want = (unsigned char)".\r\n\0.\r\n"[i - 100];
        same = got[i] == want;
    }
    CHECK(same);
    free(got);
    unlink(path);
    binary = 0;
}

static void test_file_cancel_and_failure(void)
{
    // Cancelled: the file is removed again.
    lis = listen_any();
    stall = 1;
    pthread_t t;
    pthread_create(&t, NULL, serve, NULL);
    gopher_url_t u;
    url(&u, "/slow");
    char path[] = "/tmp/test_gopher_job_XXXXXX";
    close(mkstemp(path));
    int fd = -1;
    gopher_job *j = gopher_job_start_file(&u, path, &fd);
    CHECK(j != NULL);
    CHECK(access(path, F_OK) == 0);   // created at the start
    gopher_job_cancel(j);
    gj_msg m = next(fd, 1000);
    CHECK(m.kind == GJ_CANCELLED);
    gopher_job_finish(j, NULL, NULL, NULL, NULL, 0);
    CHECK(access(path, F_OK) != 0);
    pthread_join(t, NULL);
    close(lis);
    stall = 0;
    // Failed (refused): removed too.
    close(listen_any());
    url(&u, "/");
    strcpy(path, "/tmp/test_gopher_job_XXXXXX");
    close(mkstemp(path));
    fd = -1;
    j = gopher_job_start_file(&u, path, &fd);
    CHECK(j != NULL);
    m = next(fd, 3000);
    CHECK(m.kind == GJ_FAILED);
    gopher_job_finish(j, NULL, NULL, NULL, NULL, 0);
    CHECK(access(path, F_OK) != 0);
    // A path that can't be created.
    j = gopher_job_start_file(&u, "/no/such/dir/x", &fd);
    CHECK(j == NULL && errno == ENOENT);
}

static void test_refused(void)
{
    close(listen_any());   // a port nobody listens on
    gopher_url_t u;
    url(&u, "/");
    int fd = -1;
    gopher_job *j = gopher_job_start(&u, &fd);
    CHECK(j != NULL);
    gj_msg m = next(fd, 3000);
    CHECK(m.kind == GJ_FAILED);
    char err[256] = "";
    char *data = (char *)1;
    gopher_job_finish(j, &data, NULL, NULL, err, sizeof err);
    CHECK(strncmp(err, "127.0.0.1: ", 11) == 0);
    CHECK(data == NULL);
    printf("refused: %s\n", err);
}

int main(void)
{
    test_menu();
    test_cancel();
    test_refused();
    test_file();
    test_file_cancel_and_failure();
    printf("test_gopher_job: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
