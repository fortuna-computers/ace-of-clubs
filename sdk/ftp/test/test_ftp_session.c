// Host test for ftp.c: a fake server thread plays a scripted dialog per case on loopback.
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "ftp.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// --- the fake server

enum {
    A_NONE,
    A_LISTEN,        // EPSV: open a passive listener, "%d" in the reply is its port
    A_LISTEN_PASV,   // PASV: "%d,%d" in the reply is the port as p1,p2
    A_SEND,          // after the reply: accept the data connection, send data, close it
    A_RECV,          // after the reply: accept the data connection, read it to EOF into got
    A_ACCEPT_HOLD,   // after the reply: accept the data connection and send nothing
    A_HOLD,          // before the reply: wait until released (or 3 s)
};

typedef struct {
    const char *expect;   // command prefix to read first (NULL: send the reply without reading)
    const char *reply;
    int action;
    const char *data;     // A_SEND: the bytes (NULL: the big blob)
    size_t data_len;
} step_t;

#define BIG (100 * 1024)
static char big[BIG];
static char got[BIG + 100];
static size_t got_len;
static char sv_err[256];
static volatile int hold;

typedef struct {
    int lis;
    const step_t *steps;
    int n;
} server_t;

static void sv_fail(const char *what, const char *line)
{
    if (!sv_err[0]) snprintf(sv_err, sizeof sv_err, "%s: %.150s", what, line);
}

static int read_line(int s, char *line, size_t size)
{
    size_t n = 0;
    for (;;) {
        struct pollfd p = { .fd = s, .events = POLLIN };
        if (poll(&p, 1, 5000) <= 0) return -1;
        char c;
        if (recv(s, &c, 1, 0) <= 0) return -1;
        if (c == '\n') break;
        if (c != '\r' && n + 1 < size) line[n++] = c;
    }
    line[n] = 0;
    return 0;
}

static void send_text(int s, const char *t) { send(s, t, strlen(t), MSG_NOSIGNAL); }

static int accept_data(int dl)
{
    struct pollfd p = { .fd = dl, .events = POLLIN };
    if (poll(&p, 1, 3000) <= 0) return -1;
    return accept(dl, NULL, NULL);
}

static void *server(void *arg)
{
    server_t *sv = arg;
    struct pollfd p = { .fd = sv->lis, .events = POLLIN };
    if (poll(&p, 1, 5000) <= 0) return NULL;
    int s = accept(sv->lis, NULL, NULL);
    if (s < 0) return NULL;
    int dl = -1;
    char line[1200], reply[512];
    for (int i = 0; i < sv->n; i++) {
        const step_t *st = &sv->steps[i];
        if (st->expect) {
            if (read_line(s, line, sizeof line) != 0) { sv_fail("client closed before", st->expect); break; }
            if (strncmp(line, st->expect, strlen(st->expect)) != 0) sv_fail("unexpected command", line);
        }
        if (st->action == A_HOLD)
            for (int k = 0; k < 300 && hold; k++) usleep(10000);
        if (st->action == A_LISTEN || st->action == A_LISTEN_PASV) {
            if (dl >= 0) close(dl);
            dl = socket(AF_INET, SOCK_STREAM, 0);
            struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
            socklen_t al = sizeof a;
            bind(dl, (struct sockaddr *)&a, sizeof a);
            listen(dl, 2);
            getsockname(dl, (struct sockaddr *)&a, &al);
            int port = ntohs(a.sin_port);
            if (st->action == A_LISTEN) snprintf(reply, sizeof reply, st->reply, port);
            else snprintf(reply, sizeof reply, st->reply, port / 256, port % 256);
            send_text(s, reply);
        } else {
            send_text(s, st->reply);
        }
        if (st->action == A_SEND || st->action == A_RECV || st->action == A_ACCEPT_HOLD) {
            int d = accept_data(dl);
            if (d >= 0) {
                if (st->action == A_SEND) {
                    const char *data = st->data ? st->data : big;
                    size_t len = st->data ? st->data_len : BIG;
                    for (size_t off = 0; off < len;) {
                        ssize_t w = send(d, data + off, len - off, MSG_NOSIGNAL);
                        if (w <= 0) break;
                        off += (size_t)w;
                    }
                } else if (st->action == A_RECV) {
                    got_len = 0;
                    ssize_t r;
                    while ((r = recv(d, got + got_len, sizeof got - got_len, 0)) > 0) got_len += (size_t)r;
                } else {
                    for (int k = 0; k < 200; k++) {   // up to 2 s, or until the client leaves
                        struct pollfd q = { .fd = d, .events = POLLIN };
                        if (poll(&q, 1, 10) > 0 && recv(d, line, 1, MSG_PEEK) <= 0) break;
                    }
                }
                close(d);
            }
            close(dl);
            dl = -1;
        }
    }
    if (dl >= 0) close(dl);
    // Anything the client sends after the script is wrong, except the end of the stream.
    if (read_line(s, line, sizeof line) == 0) sv_fail("extra command", line);
    close(s);
    return NULL;
}

typedef struct { server_t sv; pthread_t th; int port; } run_t;

static void start(run_t *r, const step_t *steps, int n)
{
    sv_err[0] = 0;
    r->sv.lis = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t al = sizeof a;
    bind(r->sv.lis, (struct sockaddr *)&a, sizeof a);
    listen(r->sv.lis, 1);
    getsockname(r->sv.lis, (struct sockaddr *)&a, &al);
    r->port = ntohs(a.sin_port);
    r->sv.steps = steps;
    r->sv.n = n;
    pthread_create(&r->th, NULL, server, &r->sv);
}

static void finish(run_t *r)
{
    pthread_join(r->th, NULL);
    close(r->sv.lis);
    if (sv_err[0]) printf("  server: %s\n", sv_err);
    CHECK(sv_err[0] == 0);
}

#define D(s) (s), (sizeof(s) - 1)
#define N(a) ((int)(sizeof(a) / sizeof((a)[0])))

// The usual start of a session.
#define HELLO \
    { NULL, "220 hi\r\n" }, { "USER anonymous", "331 pw\r\n" }, { "PASS anonymous@", "230 in\r\n" }
#define FEAT_SIZE { "FEAT", "211-Features:\r\n SIZE\r\n 123 odd\r\n211 End\r\n" }
#define FEAT_MLSD { "FEAT", "211-Features:\r\n MLST type*;size*;modify*;\r\n SIZE\r\n211 End\r\n" }
#define TYPE_I { "TYPE I", "200 ok\r\n" }
#define QUIT { "QUIT", "221 bye\r\n" }

static ftp_t *open_anon(run_t *r, char *err)
{
    return ftp_open("127.0.0.1", r->port, NULL, NULL, 2000, -1, err, 256);
}

// --- cases

static void test_login(void)
{
    char err[256];
    run_t r;
    {
        static const step_t s[] = { HELLO, { "FEAT", "211-Features:\r\n UTF8\r\n211 End\r\n" },
                                    { "OPTS UTF8 ON", "200 ok\r\n" }, TYPE_I, QUIT };
        start(&r, s, N(s));
        ftp_t *f = open_anon(&r, err);
        CHECK(f != NULL);
        ftp_close(f);
        finish(&r);
    }
    {
        static const step_t s[] = { { NULL, "220 hi\r\n" }, { "USER bob", "331 pw\r\n" }, { "PASS s3cret", "230 in\r\n" },
                                    { "FEAT", "500 no\r\n" }, TYPE_I, QUIT };   // FEAT refused: carries on
        start(&r, s, N(s));
        ftp_t *f = ftp_open("127.0.0.1", r.port, "bob", "s3cret", 2000, -1, err, sizeof err);
        CHECK(f != NULL);
        ftp_close(f);
        finish(&r);
    }
    {
        static const step_t s[] = { { NULL, "220 hi\r\n" }, { "USER bob", "230 welcome\r\n" },   // no PASS
                                    { "FEAT", "500 no\r\n" }, TYPE_I, QUIT };
        start(&r, s, N(s));
        ftp_t *f = ftp_open("127.0.0.1", r.port, "bob", NULL, 2000, -1, err, sizeof err);
        CHECK(f != NULL);
        ftp_close(f);
        finish(&r);
    }
    {
        // pass NULL with a 331: an empty password is sent
        static const step_t s2[] = { { NULL, "220 hi\r\n" }, { "USER bob", "331 pw\r\n" }, { "PASS ", "230 in\r\n" },
                                     { "FEAT", "500 no\r\n" }, TYPE_I, QUIT };
        start(&r, s2, N(s2));
        ftp_t *f = ftp_open("127.0.0.1", r.port, "bob", NULL, 2000, -1, err, sizeof err);
        CHECK(f != NULL);
        ftp_close(f);
        finish(&r);
    }
    {
        static const step_t s[] = { { NULL, "220 hi\r\n" }, { "USER bob", "331 pw\r\n" }, { "PASS bad", "530 Login incorrect.\r\n" }, QUIT };
        start(&r, s, N(s));
        ftp_t *f = ftp_open("127.0.0.1", r.port, "bob", "bad", 2000, -1, err, sizeof err);
        CHECK(f == NULL && errno == EACCES && strstr(err, "Login incorrect") && strstr(err, "530"));
        finish(&r);
    }
    {
        static const step_t s[] = { { NULL, "421 Too many users\r\n" } };
        start(&r, s, N(s));
        ftp_t *f = open_anon(&r, err);
        CHECK(f == NULL && errno == ECONNRESET && strstr(err, "Too many users"));
        finish(&r);
    }
    {   // a refused connection
        int l = socket(AF_INET, SOCK_STREAM, 0);
        struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
        socklen_t al = sizeof a;
        bind(l, (struct sockaddr *)&a, sizeof a);
        getsockname(l, (struct sockaddr *)&a, &al);
        close(l);
        ftp_t *f = ftp_open("127.0.0.1", ntohs(a.sin_port), NULL, NULL, 2000, -1, err, sizeof err);
        CHECK(f == NULL && errno == ECONNREFUSED && strstr(err, "127.0.0.1"));
    }
}

static void test_list(void)
{
    char err[256];
    run_t r;
    ftp_entry *v;
    int n, skipped;
    {
        static const step_t s[] = { HELLO, FEAT_MLSD, TYPE_I,
            { "EPSV", "229 Entering Extended Passive Mode (|||%d|)\r\n", A_LISTEN },
            { "MLSD /pub", "150 here it comes\r\n", A_SEND,
              D("type=file;size=3;modify=20261217100000; a b\r\ntype=dir; d\r\nbad line\r\ntype=cdir; .\r\n") },
            { NULL, "226 done\r\n" }, QUIT };
        start(&r, s, N(s));
        ftp_t *f = open_anon(&r, err);
        CHECK(f != NULL);
        CHECK(ftp_list(f, "/pub", &v, &n, &skipped) == 0 && n == 2 && skipped == 1);
        CHECK(n == 2 && !strcmp(v[0].name, "a b") && v[0].size == 3 && v[0].type == FTP_FILE && v[1].type == FTP_DIR);
        ftp_entries_free(v, n);
        ftp_close(f);
        finish(&r);
    }
    {   // no MLSD: LIST; the current folder; an empty listing; then a 550
        static const step_t s[] = { HELLO, FEAT_SIZE, TYPE_I,
            { "EPSV", "229 ok (|||%d|)\r\n", A_LISTEN },
            { "LIST", "150 ok\r\n", A_SEND,
              D("total 4\r\n-rw-r--r-- 1 u g 12 Dec 17 10:04 x.txt\r\ndrwxr-xr-x 2 u g 4096 Dec 17 10:04 sub\r\n") },
            { NULL, "226 done\r\n" },
            { "EPSV", "229 ok (|||%d|)\r\n", A_LISTEN },
            { "LIST empty", "150 ok\r\n", A_SEND, D("") },
            { NULL, "226 done\r\n" },
            { "EPSV", "229 ok (|||%d|)\r\n", A_LISTEN },
            { "LIST nope", "550 No such directory.\r\n" },
            QUIT };
        start(&r, s, N(s));
        ftp_t *f = open_anon(&r, err);
        CHECK(f != NULL);
        CHECK(ftp_list(f, NULL, &v, &n, &skipped) == 0 && n == 2 && skipped == 0);
        CHECK(n == 2 && !strcmp(v[0].name, "x.txt") && v[1].type == FTP_DIR);
        ftp_entries_free(v, n);
        CHECK(ftp_list(f, "empty", &v, &n, NULL) == 0 && n == 0);
        ftp_entries_free(v, n);
        CHECK(ftp_list(f, "nope", &v, &n, NULL) == -1 && errno == ENOENT && strstr(ftp_error(f), "No such directory"));
        ftp_close(f);
        finish(&r);
    }
}

typedef struct { int fd; size_t n; char *buf; } sink_t;

static void *drain(void *arg)
{
    sink_t *k = arg;
    ssize_t r;
    while ((r = read(k->fd, k->buf + k->n, BIG + 100 - k->n)) > 0) k->n += (size_t)r;
    return NULL;
}

typedef struct { int64_t last, total; int calls; int stop_after; } prog_t;

static int on_progress(int64_t done, int64_t total, void *ctx)
{
    prog_t *p = ctx;
    p->last = done;
    p->total = total;
    p->calls++;
    return p->stop_after > 0 && p->calls >= p->stop_after;
}

static void test_get(void)
{
    char err[256];
    run_t r;
    {
        static const step_t s[] = { HELLO, FEAT_SIZE, TYPE_I,
            { "SIZE f.bin", "213 102400\r\n" },
            { "EPSV", "229 ok (|||%d|)\r\n", A_LISTEN },
            { "RETR f.bin", "150 go\r\n", A_SEND },
            { NULL, "226 done\r\n" }, QUIT };
        start(&r, s, N(s));
        ftp_t *f = open_anon(&r, err);
        CHECK(f != NULL);
        int p[2];
        CHECK(pipe(p) == 0);
        static char out[BIG + 100];
        sink_t k = { .fd = p[0], .buf = out };
        pthread_t th;
        pthread_create(&th, NULL, drain, &k);
        prog_t pr = { 0 };
        CHECK(ftp_get(f, "f.bin", p[1], on_progress, &pr) == 0);
        close(p[1]);
        pthread_join(th, NULL);
        close(p[0]);
        CHECK(k.n == BIG && memcmp(out, big, BIG) == 0);
        CHECK(pr.total == BIG && pr.last == BIG && pr.calls > 2);
        ftp_close(f);
        finish(&r);
    }
    {   // the callback stops it: ECANCELED, then the session is gone
        static const step_t s[] = { HELLO, FEAT_SIZE, TYPE_I,
            { "SIZE f", "550 no\r\n" },
            { "EPSV", "229 ok (|||%d|)\r\n", A_LISTEN },
            { "RETR f", "150 go\r\n", A_SEND } };
        start(&r, s, N(s));
        ftp_t *f = open_anon(&r, err);
        CHECK(f != NULL);
        int fd = open("/dev/null", O_WRONLY);
        prog_t pr = { .stop_after = 3 };
        CHECK(ftp_get(f, "f", fd, on_progress, &pr) == -1 && errno == ECANCELED && pr.total == -1);
        char path[64];
        errno = 0;
        CHECK(ftp_pwd(f, path, sizeof path) == -1 && errno == ENOTCONN && !strcmp(ftp_error(f), "not connected"));
        close(fd);
        ftp_close(f);
        finish(&r);
    }
    {   // the server hangs up early and says why
        static const step_t s[] = { HELLO, FEAT_SIZE, TYPE_I,
            { "SIZE f", "550 no\r\n" },
            { "EPSV", "229 ok (|||%d|)\r\n", A_LISTEN },
            { "RETR f", "150 go\r\n", A_SEND, D("abc") },
            { NULL, "426 Connection closed; transfer aborted.\r\n" }, QUIT };
        start(&r, s, N(s));
        ftp_t *f = open_anon(&r, err);
        int fd = open("/dev/null", O_WRONLY);
        CHECK(ftp_get(f, "f", fd, NULL, NULL) == -1 && errno == EIO && strstr(ftp_error(f), "426"));
        close(fd);
        ftp_close(f);
        finish(&r);
    }
    {   // silence on the data connection
        static const step_t s[] = { HELLO, FEAT_SIZE, TYPE_I,
            { "SIZE f", "550 no\r\n" },
            { "EPSV", "229 ok (|||%d|)\r\n", A_LISTEN },
            { "RETR f", "150 go\r\n", A_ACCEPT_HOLD } };
        start(&r, s, N(s));
        ftp_t *f = open_anon(&r, err);
        ftp_set_data_idle_ms(f, 300);
        int fd = open("/dev/null", O_WRONLY);
        CHECK(ftp_get(f, "f", fd, NULL, NULL) == -1 && errno == ETIMEDOUT);
        errno = 0;
        CHECK(ftp_cwd(f, "/") == -1 && errno == ENOTCONN);
        close(fd);
        ftp_close(f);
        finish(&r);
    }
}

static void test_put(void)
{
    char err[256];
    run_t r;
    {
        static const step_t s[] = { HELLO, FEAT_SIZE, TYPE_I,
            { "EPSV", "229 ok (|||%d|)\r\n", A_LISTEN },
            { "STOR up.bin", "150 send it\r\n", A_RECV },
            { NULL, "226 stored\r\n" }, QUIT };
        start(&r, s, N(s));
        ftp_t *f = open_anon(&r, err);
        FILE *t = tmpfile();
        fwrite(big, 1, BIG, t);
        rewind(t);
        prog_t pr = { 0 };
        CHECK(ftp_put(f, "up.bin", fileno(t), on_progress, &pr) == 0);
        CHECK(pr.total == BIG && pr.last == BIG);
        fclose(t);
        ftp_close(f);
        finish(&r);
        CHECK(got_len == BIG && memcmp(got, big, BIG) == 0);
    }
    {
        static const step_t s[] = { HELLO, FEAT_SIZE, TYPE_I,
            { "EPSV", "229 ok (|||%d|)\r\n", A_LISTEN },
            { "STOR bad:name", "553 Not allowed.\r\n" }, QUIT };
        start(&r, s, N(s));
        ftp_t *f = open_anon(&r, err);
        int fd = open("/dev/null", O_RDONLY);
        CHECK(ftp_put(f, "bad:name", fd, NULL, NULL) == -1 && errno == EINVAL && strstr(ftp_error(f), "553"));
        close(fd);
        ftp_close(f);
        finish(&r);
    }
}

static void test_pasv(void)
{
    char err[256];
    run_t r;
    ftp_entry *v;
    int n;
    // EPSV refused once: PASV, and PASV again the next time without asking EPSV; the address
    // in the reply (10.9.9.9) is ignored.
    static const step_t s[] = { HELLO, FEAT_SIZE, TYPE_I,
        { "EPSV", "500 no\r\n" },
        { "PASV", "227 Entering Passive Mode (10,9,9,9,%d,%d)\r\n", A_LISTEN_PASV },
        { "LIST", "150 ok\r\n", A_SEND, D("") },
        { NULL, "226 done\r\n" },
        { "PASV", "227 Entering Passive Mode (10,9,9,9,%d,%d)\r\n", A_LISTEN_PASV },
        { "LIST", "150 ok\r\n", A_SEND, D("") },
        { NULL, "226 done\r\n" }, QUIT };
    start(&r, s, N(s));
    ftp_t *f = open_anon(&r, err);
    CHECK(f != NULL);
    CHECK(ftp_list(f, NULL, &v, &n, NULL) == 0 && n == 0);
    CHECK(ftp_list(f, NULL, &v, &n, NULL) == 0 && n == 0);
    ftp_close(f);
    finish(&r);
}

static void test_small(void)
{
    char err[256], out[64];
    run_t r;
    static const step_t s[] = { HELLO, FEAT_SIZE, TYPE_I,
        { "PWD", "257 \"/a \"\"b\"\"\" is the current directory\r\n" },
        { "CWD /pub", "250 ok\r\n" },
        { "CWD gone", "550 no\r\n" },
        { "MKD new", "257 \"new\" created\r\n" },
        { "RMD new", "250 ok\r\n" },
        { "DELE x", "250 ok\r\n" },
        { "RNFR a", "350 ready\r\n" }, { "RNTO b", "250 renamed\r\n" },
        { "RNFR zz", "550 no such file\r\n" },
        { "SIZE x", "213 4321\r\n" }, { "SIZE y", "550 no\r\n" },
        { "DELE z", "550 no\r\n" },
        QUIT };
    start(&r, s, N(s));
    ftp_t *f = open_anon(&r, err);
    CHECK(f != NULL);
    CHECK(ftp_pwd(f, out, sizeof out) == 0 && !strcmp(out, "/a \"b\""));
    CHECK(ftp_cwd(f, "/pub") == 0);
    CHECK(ftp_cwd(f, "gone") == -1 && errno == ENOENT);
    CHECK(ftp_mkdir(f, "new") == 0);
    CHECK(ftp_rmdir(f, "new") == 0);
    CHECK(ftp_delete(f, "x") == 0);
    CHECK(ftp_rename(f, "a", "b") == 0);
    CHECK(ftp_rename(f, "zz", "b") == -1 && errno == ENOENT);   // RNTO is not sent
    CHECK(ftp_size(f, "x") == 4321);
    CHECK(ftp_size(f, "y") == -1 && errno == ENOENT);
    CHECK(ftp_delete(f, "z") == -1 && errno == ENOENT);
    // paths with a line break are refused before anything is sent
    CHECK(ftp_cwd(f, "a\r\nDELE b") == -1 && errno == EINVAL);
    CHECK(ftp_delete(f, "a\nb") == -1 && errno == EINVAL);
    int fd = open("/dev/null", O_WRONLY);
    CHECK(ftp_get(f, "a\r\nb", fd, NULL, NULL) == -1 && errno == EINVAL);
    close(fd);
    // the session is still alive: QUIT is the next command the server sees
    ftp_close(f);
    finish(&r);
}

static void test_trace_and_cancel(void)
{
    char err[256], out[64];
    run_t r;
    {
        static const step_t s[] = { HELLO, FEAT_SIZE, TYPE_I,
            { "PWD", "257 \"/\" ok\r\n" }, QUIT };
        start(&r, s, N(s));
        ftp_t *f = open_anon(&r, err);
        FILE *tr = tmpfile();
        ftp_set_trace(f, tr);
        CHECK(ftp_pwd(f, out, sizeof out) == 0);
        fflush(tr);
        rewind(tr);
        char text[256] = "";
        size_t n = fread(text, 1, sizeof text - 1, tr);
        text[n] = 0;
        CHECK(strstr(text, "> PWD\n") && strstr(text, "< 257 \"/\" ok\n"));
        fclose(tr);
        ftp_close(f);
        finish(&r);
    }
    {   // a reply that never comes, and the cancel fd
        static const step_t s[] = { HELLO, FEAT_SIZE, TYPE_I,
            { "PWD", "257 \"/\" ok\r\n", A_HOLD } };
        hold = 1;
        start(&r, s, N(s));
        int cp[2];
        CHECK(pipe(cp) == 0);
        ftp_t *f = ftp_open("127.0.0.1", r.port, NULL, NULL, 2000, cp[0], err, sizeof err);
        CHECK(f != NULL);
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        pthread_t th;
        static int wfd;
        wfd = cp[1];
        extern void *cancel_later(void *);
        pthread_create(&th, NULL, cancel_later, &wfd);
        CHECK(ftp_pwd(f, out, sizeof out) == -1 && errno == ECANCELED);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        CHECK((t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_nsec - t0.tv_nsec) / 1000000 < 1000);
        pthread_join(th, NULL);
        hold = 0;
        char b;
        CHECK(read(cp[0], &b, 1) == 1);   // the byte was left unread
        ftp_close(f);
        finish(&r);
        close(cp[0]);
        close(cp[1]);
    }
    {   // a server that says nothing: the reply timeout
        static const step_t s[] = { HELLO, FEAT_SIZE, TYPE_I, { "PWD", "257 \"/\" ok\r\n", A_HOLD } };
        hold = 1;
        start(&r, s, N(s));
        ftp_t *f = ftp_open("127.0.0.1", r.port, NULL, NULL, 300, -1, err, sizeof err);
        CHECK(f != NULL);
        CHECK(ftp_pwd(f, out, sizeof out) == -1 && errno == ETIMEDOUT);
        hold = 0;
        ftp_close(f);
        finish(&r);
    }
}

void *cancel_later(void *arg)
{
    usleep(200000);
    char b = 'x';
    if (write(*(int *)arg, &b, 1) != 1) perror("write");
    return NULL;
}

int main(void)
{
    signal(SIGPIPE, SIG_IGN);
    for (int i = 0; i < BIG; i++) big[i] = (char)(i * 7 + i / 251);
    test_login();
    test_list();
    test_get();
    test_put();
    test_pasv();
    test_small();
    test_trace_and_cancel();
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
