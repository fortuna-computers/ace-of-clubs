// tlstest: checks <ace/tls.h> (task 8.11) on loopback, so no network is
// needed: every errno ace_tls_start and ace_tls_info give without a real
// TLS server, and handshakes that fail against plain-text servers (junk,
// a close, silence with a timeout). Prints one line per failed check and a
// summary.
//
// Modes for test_tls.py and for trying by hand:
//   tlstest hold HOST PORT N    N threads, each blocked in a handshake
//                               against a silent server, until killed
//   tlstest enfile HOST PORT    one more handshake (2 s timeout): prints
//                               "enfile: yes" or "enfile: no (reason)"
//   tlstest get HOST [PORT] [-k] [--cacert F]   connect, print the
//                               session's details and the first line of
//                               an HTTP GET /
#include <ace/tls.h>
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static int failed, passed;

#define CHECK(cond) do {                                                    \
        if (cond) {                                                         \
            passed++;                                                       \
        } else {                                                            \
            failed++;                                                       \
            fprintf(stderr, "FAIL line %d: %s (errno %d %s)\n", __LINE__,   \
                    #cond, errno, strerror(errno));                         \
        }                                                                   \
    } while (0)

// Threads that run a handshake. Over 16 KB, so the kernel puts the stacks in
// PSRAM: 8 of them in internal RAM would not fit next to Wi-Fi.
#define HANDSHAKE_STACK (20 * 1024)

static long now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static struct sockaddr_in loopback4(int port)
{
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(port) };
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    return a;
}

// What the loopback server does with its one connection.
typedef enum {
    SERVE_JUNK,     // read the ClientHello, answer with plain HTTP, close
    SERVE_CLOSE,    // close at once
    SERVE_SILENT,   // say nothing until the client closes
} serve_t;

typedef struct {
    int listener;
    serve_t how;
    pthread_t thread;
} server_t;

static void *serve(void *arg)
{
    server_t *sv = arg;
    int c = accept(sv->listener, NULL, NULL);
    if (c < 0)
        return NULL;
    char buf[512];
    if (sv->how == SERVE_JUNK) {
        recv(c, buf, sizeof buf, 0);
        const char *reply = "HTTP/1.0 200 OK\r\nContent-Length: 5\r\n\r\nhello";
        send(c, reply, strlen(reply), 0);
        usleep(100000);
    } else if (sv->how == SERVE_SILENT) {
        while (recv(c, buf, sizeof buf, 0) > 0)
            ;
    }
    close(c);
    return NULL;
}

// A loopback server serving one connection as how; a client socket
// connected to it in *fd. False on failure.
static bool start_server(server_t *sv, serve_t how, int *fd)
{
    sv->how = how;
    sv->listener = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = loopback4(0);
    socklen_t len = sizeof a;
    if (sv->listener < 0 || bind(sv->listener, (struct sockaddr *)&a, sizeof a) != 0
        || listen(sv->listener, 1) != 0
        || getsockname(sv->listener, (struct sockaddr *)&a, &len) != 0)
        return false;
    if (pthread_create(&sv->thread, NULL, serve, sv) != 0)
        return false;
    *fd = socket(AF_INET, SOCK_STREAM, 0);
    return *fd >= 0 && connect(*fd, (struct sockaddr *)&a, sizeof a) == 0;
}

// Close the client, then wait for the server.
static void stop_server(server_t *sv, int fd)
{
    close(fd);
    pthread_join(sv->thread, NULL);
    close(sv->listener);
}

static void test_bad_fds(void)
{
    ace_tls_opts_t opts = { .hostname = "example.com" };
    char err[128];
    errno = 0;
    CHECK(ace_tls_start(-1, &opts, err, sizeof err) == -1 && errno == EBADF);
    CHECK(ace_tls_start(15, &opts, err, sizeof err) == -1 && errno == EBADF);
    ace_tls_info_t info;
    CHECK(ace_tls_info(-1, &info) == -1 && errno == EBADF);

    int p[2];
    CHECK(pipe(p) == 0);
    CHECK(ace_tls_start(p[0], &opts, err, sizeof err) == -1 && errno == ENOTSOCK);
    close(p[0]);
    close(p[1]);

    int u = socket(AF_INET, SOCK_DGRAM, 0);
    CHECK(u >= 0);
    CHECK(ace_tls_start(u, &opts, err, sizeof err) == -1 && errno == EINVAL);
    close(u);

    int t = socket(AF_INET, SOCK_STREAM, 0);
    CHECK(t >= 0);
    CHECK(ace_tls_start(t, &opts, err, sizeof err) == -1 && errno == ENOTCONN);
    CHECK(ace_tls_info(t, &info) == -1 && errno == EINVAL);
    close(t);
}

static void test_bad_opts(void)
{
    server_t sv;
    int fd;
    CHECK(start_server(&sv, SERVE_SILENT, &fd));
    char err[128];
    CHECK(ace_tls_start(fd, NULL, err, sizeof err) == -1 && errno == EINVAL);
    ace_tls_opts_t opts = { .hostname = NULL };
    CHECK(ace_tls_start(fd, &opts, err, sizeof err) == -1 && errno == EINVAL);
    ace_tls_info_t info;
    CHECK(ace_tls_info(fd, NULL) == -1 && errno == EINVAL);
    CHECK(ace_tls_info(fd, &info) == -1 && errno == EINVAL);   // a plain socket

    // A CA file that can't be read, or holds no certificate.
    opts = (ace_tls_opts_t){ .hostname = "x", .ca_file = "/sd/no/such.pem" };
    CHECK(ace_tls_start(fd, &opts, err, sizeof err) == -1 && errno == ENOENT);
    CHECK(strstr(err, "/sd/no/such.pem") != NULL);
    opts.ca_file = "/sd/tests/hello.txt";
    CHECK(ace_tls_start(fd, &opts, err, sizeof err) == -1 && errno == EIO);
    CHECK(strstr(err, "CA file: /sd/tests/hello.txt") == err);
    stop_server(&sv, fd);
}

static void test_failed_handshakes(void)
{
    char err[128];
    ace_tls_opts_t opts = { .hostname = "localhost" };

    // Plain text in answer: the handshake fails, the fd stays a socket.
    server_t sv;
    int fd;
    CHECK(start_server(&sv, SERVE_JUNK, &fd));
    err[0] = '\0';
    CHECK(ace_tls_start(fd, &opts, err, sizeof err) == -1 && errno == ECONNABORTED);
    CHECK(err[0] != '\0');
    printf("junk server: %s\n", err);
    ace_tls_info_t info;
    CHECK(ace_tls_info(fd, &info) == -1 && errno == EINVAL);
    int type = 0;
    socklen_t len = sizeof type;
    CHECK(getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &len) == 0 && type == SOCK_STREAM);
    stop_server(&sv, fd);

    // No verification and no name: allowed (no SNI).
    CHECK(start_server(&sv, SERVE_JUNK, &fd));
    ace_tls_opts_t anon = { .flags = ACE_TLS_NO_VERIFY };
    CHECK(ace_tls_start(fd, &anon, NULL, 0) == -1 && errno == ECONNABORTED);
    stop_server(&sv, fd);

    // The server closes at once.
    CHECK(start_server(&sv, SERVE_CLOSE, &fd));
    CHECK(ace_tls_start(fd, &opts, err, sizeof err) == -1 && errno == ECONNABORTED);
    CHECK(strcmp(err, "connection closed during handshake") == 0
          || strncmp(err, "network error", 13) == 0);
    stop_server(&sv, fd);

    // A silent server: the receive timeout ends it, even with O_NONBLOCK
    // (the handshake blocks anyway).
    CHECK(start_server(&sv, SERVE_SILENT, &fd));
    struct timeval tv = { .tv_sec = 0, .tv_usec = 300000 };
    CHECK(setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) == 0);
    CHECK(fcntl(fd, F_SETFL, O_NONBLOCK) == 0);
    long start = now_ms();
    CHECK(ace_tls_start(fd, &opts, err, sizeof err) == -1 && errno == ETIMEDOUT);
    long took = now_ms() - start;
    CHECK(took >= 280 && took < 2000);
    CHECK(strcmp(err, "handshake timed out") == 0);
    stop_server(&sv, fd);
}

static int connect_to(const char *host, const char *port)
{
    struct addrinfo hints = { .ai_socktype = SOCK_STREAM }, *res;
    int e = getaddrinfo(host, port, &hints, &res);
    if (e != 0) {
        fprintf(stderr, "tlstest: %s: %s\n", host, gai_strerror(e));
        return -1;
    }
    int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
    if (fd < 0 || connect(fd, res->ai_addr, res->ai_addrlen) != 0) {
        fprintf(stderr, "tlstest: connect %s:%s: %s\n", host, port, strerror(errno));
        if (fd >= 0)
            close(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    return fd;
}

typedef struct {
    const char *host, *port;
} target_t;

static void *hold_one(void *arg)
{
    const target_t *t = arg;
    int fd = connect_to(t->host, t->port);
    if (fd < 0)
        return NULL;
    ace_tls_opts_t opts = { .hostname = t->host, .flags = ACE_TLS_NO_VERIFY };
    char err[128];
    if (ace_tls_start(fd, &opts, err, sizeof err) != 0)
        fprintf(stderr, "tlstest: hold: %s (%s)\n", strerror(errno), err);
    return NULL;
}

static int hold(const char *host, const char *port, int n)
{
    static target_t t;
    t = (target_t){ host, port };
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, HANDSHAKE_STACK);
    for (int i = 0; i < n; i++) {
        pthread_t th;
        int e = pthread_create(&th, &attr, hold_one, &t);
        if (e != 0) {
            fprintf(stderr, "tlstest: hold: thread %d: %s\n", i, strerror(e));
            return 1;
        }
        pthread_detach(th);
    }
    sleep(1);
    printf("holding %d\n", n);
    fflush(stdout);
    for (;;)
        sleep(60);
}

static int enfile(const char *host, const char *port)
{
    int fd = connect_to(host, port);
    if (fd < 0)
        return 1;
    struct timeval tv = { .tv_sec = 2 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    ace_tls_opts_t opts = { .hostname = host, .flags = ACE_TLS_NO_VERIFY };
    char err[128] = "";
    if (ace_tls_start(fd, &opts, err, sizeof err) != 0 && errno == ENFILE)
        printf("enfile: yes\n");
    else
        printf("enfile: no (%s)\n", err[0] != '\0' ? err : strerror(errno));
    close(fd);
    return 0;
}

static int get(int argc, char **argv)
{
    const char *host = argv[2], *port = "443", *ca = NULL;
    unsigned flags = 0;
    for (int i = 3; i < argc; i++) {
        if (strcmp(argv[i], "-k") == 0)
            flags |= ACE_TLS_NO_VERIFY;
        else if (strcmp(argv[i], "--cacert") == 0 && i + 1 < argc)
            ca = argv[++i];
        else
            port = argv[i];
    }
    int fd = connect_to(host, port);
    if (fd < 0)
        return 1;
    ace_tls_opts_t opts = { .hostname = host, .ca_file = ca, .flags = flags };
    char err[128];
    long start = now_ms();
    if (ace_tls_start(fd, &opts, err, sizeof err) != 0) {
        printf("tls: %s (%s)\n", err, strerror(errno));
        close(fd);
        return 1;
    }
    printf("handshake: %ld ms\n", now_ms() - start);
    ace_tls_info_t info;
    if (ace_tls_info(fd, &info) == 0) {
        time_t when = (time_t)info.not_after;
        struct tm tm;
        gmtime_r(&when, &tm);
        printf("%s, %s\nsubject: %s\nissuer: %s\nexpires: %04d-%02d-%02d\n%s\n",
               info.version, info.cipher, info.subject, info.issuer, tm.tm_year + 1900,
               tm.tm_mon + 1, tm.tm_mday, info.verified ? "verified" : "not verified");
        printf("fingerprint: ");
        for (int i = 0; i < 32; i++)
            printf("%02x", info.fingerprint[i]);
        printf("\n");
    }
    char req[300];
    snprintf(req, sizeof req, "GET / HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n\r\n", host);
    if (write(fd, req, strlen(req)) != (ssize_t)strlen(req)) {
        printf("write: %s\n", strerror(errno));
        close(fd);
        return 1;
    }
    char line[256];
    size_t got = 0;
    while (got < sizeof line - 1) {
        ssize_t n = read(fd, line + got, 1);
        if (n <= 0 || line[got] == '\n')
            break;
        got++;
    }
    line[got] = '\0';
    printf("%s\n", line);
    close(fd);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc > 1) {
        const char *mode = argv[1];
        if (strcmp(mode, "hold") == 0 && argc == 5)
            return hold(argv[2], argv[3], atoi(argv[4]));
        if (strcmp(mode, "enfile") == 0 && argc == 4)
            return enfile(argv[2], argv[3]);
        if (strcmp(mode, "get") == 0 && argc >= 3)
            return get(argc, argv);
        fprintf(stderr, "usage: tlstest [hold HOST PORT N | enfile HOST PORT | "
                        "get HOST [PORT] [-k] [--cacert F]]\n");
        return 2;
    }
    test_bad_fds();
    test_bad_opts();
    test_failed_handshakes();
    printf("tlstest: %d passed, %d failed\n", passed, failed);
    return failed == 0 ? 0 : 1;
}
