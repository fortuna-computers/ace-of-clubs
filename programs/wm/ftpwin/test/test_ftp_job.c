// Host test for ftp_job.c: a small command-driven FTP server on loopback (one thread per
// session) and the worker talking to it through its message pipe.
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

#include "ftp_job.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static int lis;
static volatile int stall_list, stall_stor;   // MLSD: reply 150 and then send nothing for 3 s
static volatile int sessions;
static char stored[4096];
static size_t stored_len;
static const char listing[] = "type=dir;size=0;modify=20260101000000; sub\r\n"
                              "type=file;size=5;modify=20260102030405; a.txt\r\n";

static void say(int s, const char *t) { send(s, t, strlen(t), MSG_NOSIGNAL); }

static int get_line(int s, char *line, size_t size)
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

static void *session(void *arg)
{
    int s = (int)(intptr_t)arg;
    int dl = -1;
    char line[512], reply[128];
    say(s, "220 hi\r\n");
    while (get_line(s, line, sizeof line) == 0) {
        if (!strncmp(line, "USER", 4)) say(s, "331 pw\r\n");
        else if (!strncmp(line, "PASS", 4)) say(s, "230 in\r\n");
        else if (!strncmp(line, "FEAT", 4)) say(s, "211-F\r\n MLST type*;size*;modify*;\r\n211 End\r\n");
        else if (!strncmp(line, "TYPE", 4)) say(s, "200 ok\r\n");
        else if (!strncmp(line, "PWD", 3)) say(s, "257 \"/pub\" is here\r\n");
        else if (!strncmp(line, "SIZE", 4)) say(s, "213 5\r\n");
        else if (!strncmp(line, "MKD ", 4)) say(s, strstr(line, "bad") ? "550 Permission denied.\r\n" : "257 \"x\" created\r\n");
        else if (!strncmp(line, "DELE ", 5)) say(s, strstr(line, "nofile") ? "550 No such file.\r\n" : "250 deleted\r\n");
        else if (!strncmp(line, "RMD ", 4)) say(s, "250 removed\r\n");
        else if (!strncmp(line, "RNFR ", 5)) say(s, "350 ready\r\n");
        else if (!strncmp(line, "RNTO ", 5)) say(s, "250 renamed\r\n");
        else if (!strncmp(line, "EPSV", 4)) {
            if (dl >= 0) close(dl);
            dl = socket(AF_INET, SOCK_STREAM, 0);
            struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
            socklen_t al = sizeof a;
            bind(dl, (struct sockaddr *)&a, sizeof a);
            listen(dl, 1);
            getsockname(dl, (struct sockaddr *)&a, &al);
            snprintf(reply, sizeof reply, "229 Entering Extended Passive Mode (|||%d|)\r\n", ntohs(a.sin_port));
            say(s, reply);
        } else if (!strncmp(line, "MLSD", 4) || !strncmp(line, "RETR", 4) || !strncmp(line, "STOR", 4)) {
            struct pollfd p = { .fd = dl, .events = POLLIN };
            if (dl < 0 || poll(&p, 1, 3000) <= 0) { say(s, "425 no data\r\n"); continue; }
            int d = accept(dl, NULL, NULL);
            say(s, "150 go\r\n");
            if (line[0] == 'S' && stall_stor) {
                for (int k = 0; k < 300; k++) {   // never read: the client's sends back up
                    struct pollfd q = { .fd = d, .events = POLLIN };
                    if (poll(&q, 1, 10) > 0 && recv(d, reply, 0, MSG_PEEK | MSG_DONTWAIT) < 0) break;
                    usleep(10000);
                }
                close(d);
                close(dl);
                dl = -1;
                break;
            } else if (line[0] == 'S') {
                stored_len = 0;
                ssize_t r;
                while ((r = recv(d, stored + stored_len, sizeof stored - stored_len, 0)) > 0) stored_len += (size_t)r;
            } else if (line[0] == 'M' && stall_list) {
                for (int k = 0; k < 300; k++) {   // until the client leaves, or 3 s
                    struct pollfd q = { .fd = d, .events = POLLIN };
                    if (poll(&q, 1, 10) > 0 && recv(d, reply, 1, MSG_PEEK) <= 0) break;
                }
                close(d);
                close(dl);
                dl = -1;
                break;   // the session ends: the client cancelled
            } else {
                const char *t = line[0] == 'M' ? listing : "hello";
                send(d, t, strlen(t), MSG_NOSIGNAL);
            }
            close(d);
            close(dl);
            dl = -1;
            say(s, "226 done\r\n");
        } else if (!strncmp(line, "QUIT", 4)) { say(s, "221 bye\r\n"); break; }
        else say(s, "502 no\r\n");
    }
    if (dl >= 0) close(dl);
    close(s);
    return NULL;
}

static void *acceptor(void *arg)
{
    (void)arg;
    for (;;) {
        int s = accept(lis, NULL, NULL);
        if (s < 0) return NULL;
        sessions++;
        pthread_t t;
        pthread_create(&t, NULL, session, (void *)(intptr_t)s);
        pthread_detach(t);
    }
}

// Wait for the next message, up to ms.
static int next_msg(int fd, fj_msg *m, int ms)
{
    struct pollfd p = { .fd = fd, .events = POLLIN };
    if (poll(&p, 1, ms) <= 0) return -1;
    return read(fd, m, sizeof *m) == sizeof *m ? 0 : -1;
}

// The terminal message of a request (progress skipped).
static fj_kind finish(int fd, int ms)
{
    fj_msg m;
    for (;;) {
        if (next_msg(fd, &m, ms) != 0) return (fj_kind)-1;
        if (m.kind != FJ_PROGRESS) return m.kind;
    }
}

static int64_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

int main(void)
{
    signal(SIGPIPE, SIG_IGN);
    lis = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t al = sizeof a;
    bind(lis, (struct sockaddr *)&a, sizeof a);
    listen(lis, 4);
    getsockname(lis, (struct sockaddr *)&a, &al);
    int port = ntohs(a.sin_port);
    pthread_t at;
    pthread_create(&at, NULL, acceptor, NULL);

    int mfd;
    char text[256];
    ftp_job *j = ftp_job_new("127.0.0.1", port, NULL, NULL, &mfd);
    CHECK(j != NULL);

    // connect, then list
    fj_req r = { .op = FJ_CONNECT, .fd = -1 };
    CHECK(ftp_job_submit(j, &r) == 0);
    CHECK(ftp_job_submit(j, &r) == -1 && errno == EBUSY);
    CHECK(finish(mfd, 3000) == FJ_DONE);
    ftp_job_result(j, NULL, NULL, text, sizeof text);
    CHECK(strcmp(text, "/pub") == 0);

    ftp_entry *e;
    int n;
    r = (fj_req){ .op = FJ_LIST, .a = "/pub", .fd = -1 };
    CHECK(ftp_job_submit(j, &r) == 0);
    CHECK(finish(mfd, 3000) == FJ_DONE);
    ftp_job_result(j, &e, &n, text, sizeof text);
    CHECK(n == 2 && e != NULL && strcmp(e[0].name, "sub") == 0 && e[0].type == FTP_DIR);
    CHECK(n == 2 && strcmp(e[1].name, "a.txt") == 0 && e[1].size == 5);
    ftp_entries_free(e, n);

    // GET into a file, then PUT it back
    char tmpl[] = "/tmp/test_ftp_job_XXXXXX";
    int fd = mkstemp(tmpl);
    unlink(tmpl);
    r = (fj_req){ .op = FJ_GET, .a = "/pub/a.txt", .fd = fd };
    CHECK(ftp_job_submit(j, &r) == 0);
    fj_msg m;
    CHECK(next_msg(mfd, &m, 3000) == 0 && m.kind != FJ_FAILED);
    while (m.kind == FJ_PROGRESS) CHECK(next_msg(mfd, &m, 3000) == 0);
    CHECK(m.kind == FJ_DONE && m.done == 5);
    char buf[16] = "";
    CHECK(pread(fd, buf, sizeof buf, 0) == 5 && memcmp(buf, "hello", 5) == 0);
    lseek(fd, 0, SEEK_SET);
    r = (fj_req){ .op = FJ_PUT, .a = "/pub/b.txt", .fd = fd };
    CHECK(ftp_job_submit(j, &r) == 0);
    CHECK(finish(mfd, 3000) == FJ_DONE);
    CHECK(stored_len == 5 && memcmp(stored, "hello", 5) == 0);
    close(fd);

    // a failure carries the server's text
    r = (fj_req){ .op = FJ_MKDIR, .a = "/pub/bad", .fd = -1 };
    CHECK(ftp_job_submit(j, &r) == 0);
    CHECK(finish(mfd, 3000) == FJ_FAILED);
    ftp_job_result(j, NULL, NULL, text, sizeof text);
    CHECK(strstr(text, "Permission denied") != NULL);
    r.a = "/pub/ok";
    CHECK(ftp_job_submit(j, &r) == 0);
    CHECK(finish(mfd, 3000) == FJ_DONE);

    // the other operations: delete, remove a folder, rename (and a delete the server refuses)
    r = (fj_req){ .op = FJ_DELETE, .a = "/pub/old", .fd = -1 };
    CHECK(ftp_job_submit(j, &r) == 0 && finish(mfd, 3000) == FJ_DONE);
    r = (fj_req){ .op = FJ_DELETE, .a = "/pub/nofile", .fd = -1 };
    CHECK(ftp_job_submit(j, &r) == 0 && finish(mfd, 3000) == FJ_FAILED);
    ftp_job_result(j, NULL, NULL, text, sizeof text);
    CHECK(strstr(text, "No such file") != NULL);
    r = (fj_req){ .op = FJ_RMDIR, .a = "/pub/dir", .fd = -1 };
    CHECK(ftp_job_submit(j, &r) == 0 && finish(mfd, 3000) == FJ_DONE);
    r = (fj_req){ .op = FJ_RENAME, .a = "/pub/a", .b = "/pub/b", .fd = -1 };
    CHECK(ftp_job_submit(j, &r) == 0 && finish(mfd, 3000) == FJ_DONE);
    r = (fj_req){ .op = FJ_RENAME, .a = "/pub/a", .fd = -1 };   // no new name
    CHECK(ftp_job_submit(j, &r) == -1 && errno == EINVAL);

    // a stalled listing, cancelled: CANCELLED in under 1 s; the next request reconnects
    stall_list = 1;
    r = (fj_req){ .op = FJ_LIST, .a = "/pub", .fd = -1 };
    CHECK(ftp_job_submit(j, &r) == 0);
    usleep(300000);
    int64_t t0 = now_ms();
    ftp_job_cancel(j);
    CHECK(finish(mfd, 3000) == FJ_CANCELLED);
    CHECK(now_ms() - t0 < 1000);
    stall_list = 0;
    int before = sessions;
    CHECK(ftp_job_submit(j, &r) == 0);
    CHECK(finish(mfd, 3000) == FJ_DONE);
    ftp_job_result(j, &e, &n, text, sizeof text);
    CHECK(n == 2);
    ftp_entries_free(e, n);
    CHECK(sessions == before + 1);

    // a PUT that backs up (the server reads nothing), cancelled: CANCELLED in under 1 s
    {
        char big[] = "/tmp/test_ftp_job_big_XXXXXX";
        int bf = mkstemp(big);
        unlink(big);
        static char blk[65536];
        for (int i = 0; i < 64; i++) CHECK(write(bf, blk, sizeof blk) == (ssize_t)sizeof blk);   // 4 MB
        lseek(bf, 0, SEEK_SET);
        stall_stor = 1;
        r = (fj_req){ .op = FJ_PUT, .a = "/pub/big", .fd = bf };
        CHECK(ftp_job_submit(j, &r) == 0);
        usleep(500000);
        t0 = now_ms();
        ftp_job_cancel(j);
        CHECK(finish(mfd, 3000) == FJ_CANCELLED);
        CHECK(now_ms() - t0 < 1000);
        stall_stor = 0;
        close(bf);
        r = (fj_req){ .op = FJ_LIST, .a = "/pub", .fd = -1 };   // and the worker is usable again
        CHECK(ftp_job_submit(j, &r) == 0);
        CHECK(finish(mfd, 3000) == FJ_DONE);
        ftp_job_result(j, NULL, NULL, text, sizeof text);
    }

    // cancelling an idle worker changes nothing
    ftp_job_cancel(j);
    CHECK(ftp_job_submit(j, &r) == 0);
    CHECK(finish(mfd, 3000) == FJ_DONE);
    ftp_job_result(j, NULL, NULL, text, sizeof text);

    ftp_job_free(j);

    // a refused port: FAILED with the host in the text
    shutdown(lis, SHUT_RDWR);   // wakes the acceptor
    pthread_join(at, NULL);
    close(lis);
    j = ftp_job_new("127.0.0.1", port, NULL, NULL, &mfd);
    r = (fj_req){ .op = FJ_CONNECT, .fd = -1 };
    CHECK(ftp_job_submit(j, &r) == 0);
    CHECK(finish(mfd, 3000) == FJ_FAILED);
    ftp_job_result(j, NULL, NULL, text, sizeof text);
    CHECK(strstr(text, "127.0.0.1") != NULL);
    ftp_job_free(j);

    printf("test_ftp_job: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
