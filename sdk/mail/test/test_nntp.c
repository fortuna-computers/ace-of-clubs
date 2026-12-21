// Host test for nntp.c: a fake NNTP server thread on the loopback answers
// scripted replies. TLS is stubbed (no-op); implicit TLS on 563 is checked
// through mconn_implicit_tls only.
#include "nntp.h"

#include <ace/tls.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <netinet/in.h>

int ace_tls_start(int fd, const ace_tls_opts_t *o, char *err, size_t n)
{
    (void)fd; (void)o; (void)err; (void)n;
    return 0;
}
int ace_tls_info(int fd, ace_tls_info_t *i) { (void)fd; (void)i; errno = EINVAL; return -1; }

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// What the fake server does; set before start().
static struct {
    const char *greeting;       // the first line
    const char *mode_reader;    // the answer to MODE READER
    const char *pass_reply;     // the answer to AUTHINFO PASS
    int over_500;               // OVER unknown: only XOVER works
    const char *post_reply;     // the answer to POST ("340 ..." to accept it)
    const char *posted_reply;   // the answer after the article
} cfg;
static int lis, port;
static char seen[16384];        // every command line the client sent
static char data[8192];         // the POST payload as received (still dot-stuffed)

static void out(int s, const char *t) { send(s, t, strlen(t), MSG_NOSIGNAL); }

static int getline_s(int s, char *buf, size_t n)
{
    size_t i = 0;
    while (i + 1 < n) {
        char ch;
        if (recv(s, &ch, 1, 0) <= 0)
            return -1;
        buf[i++] = ch;
        if (ch == '\n')
            break;
    }
    buf[i] = '\0';
    return 0;
}

static void over_reply(int s, const char *range)
{
    if (strcmp(range, "10-12") == 0) {
        out(s, "224 overview follows\r\n");
        out(s, "10\tFirst post\tAnn <ann@x.org>\tMon, 1 Dec 2026 10:00:00 +0000\t<a@x>\t\t1200\t20\r\n");
        out(s, "11\tRe: First post\tBob <bob@y.org>\tMon, 1 Dec 2026 11:00:00 +0000\t<b@y>\t<a@x>\t900\t15\tXref: x\r\n");
        out(s, "12\tCaf\xc3\xa9 \xe2\x82\xac\tCarl <c@z>\tTue, 2 Dec 2026 09:00:00 +0000\t<c@z>\t<a@x> <b@y>\t300\t5\r\n");
        out(s, ".\r\n");
    } else if (strcmp(range, "20-22") == 0) {      // a bad line in the middle
        out(s, "224 overview follows\r\n");
        out(s, "20\tA\tB\tC\t<20@x>\t\t1\t1\r\n");
        out(s, "21\tonly\tfive\tfields\there\r\n");
        out(s, "22\tA\tB\tC\t<22@x>\t\t1\t1\r\n");
        out(s, ".\r\n");
    } else if (strcmp(range, "30-32") == 0) {      // a 9000-byte line between two good ones
        out(s, "224 overview follows\r\n");
        out(s, "30\tA\tB\tC\t<30@x>\t\t1\t1\r\n");
        char big[9100];
        memset(big, 'x', 9000);
        big[0] = '3';
        big[1] = '1';
        big[2] = '\t';
        memcpy(big + 9000, "\r\n", 3);
        out(s, big);
        out(s, "32\tA\tB\tC\t<32@x>\t\t1\t1\r\n");
        out(s, ".\r\n");
    } else {
        out(s, "423 No articles in that range\r\n");
    }
}

static void *server(void *arg)
{
    (void)arg;
    int s = accept(lis, NULL, NULL);
    if (s < 0)
        return NULL;
    out(s, cfg.greeting);
    char line[1000];
    while (getline_s(s, line, sizeof line) == 0) {
        strncat(seen, line, sizeof seen - strlen(seen) - 1);
        if (strncmp(line, "MODE READER", 11) == 0) {
            out(s, cfg.mode_reader);
        } else if (strncmp(line, "AUTHINFO USER ", 14) == 0) {
            out(s, "381 Password required\r\n");
        } else if (strncmp(line, "AUTHINFO PASS ", 14) == 0) {
            out(s, cfg.pass_reply);
        } else if (strcmp(line, "GROUP comp.test\r\n") == 0) {
            out(s, "211 3 10 12 comp.test\r\n");
        } else if (strcmp(line, "GROUP empty.group\r\n") == 0) {
            out(s, "211 0 0 0 empty.group\r\n");
        } else if (strcmp(line, "GROUP stall.group\r\n") == 0) {
            sleep(2);           // no answer: the client times out or is cancelled
            break;
        } else if (strncmp(line, "GROUP ", 6) == 0) {
            out(s, "411 No such group\r\n");
        } else if (strncmp(line, "OVER ", 5) == 0) {
            if (cfg.over_500)
                out(s, "500 What?\r\n");
            else {
                line[strcspn(line, "\r\n")] = '\0';
                over_reply(s, line + 5);
            }
        } else if (strncmp(line, "XOVER ", 6) == 0) {
            line[strcspn(line, "\r\n")] = '\0';
            over_reply(s, line + 6);
        } else if (strcmp(line, "ARTICLE 10\r\n") == 0) {
            out(s, "220 10 <a@x> article\r\nFrom: Ann <ann@x.org>\r\nSubject: First\r\n\r\n");
            out(s, "..hidden\r\n..\r\nend\r\n.\r\n");
        } else if (strcmp(line, "ARTICLE 11\r\n") == 0) {   // 5 KB
            out(s, "220 11 <b@y> article\r\n");
            for (int i = 0; i < 50; i++)
                out(s, "0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567\r\n");
            out(s, ".\r\n");
        } else if (strcmp(line, "ARTICLE 13\r\n") == 0) {   // the server dies mid-reply
            out(s, "220 13 <d@y> article\r\nFrom: x\r\n");
            break;
        } else if (strncmp(line, "ARTICLE ", 8) == 0) {
            out(s, "430 No such article\r\n");
        } else if (strncmp(line, "LIST ACTIVE", 11) == 0) {
            out(s, "215 list follows\r\n");
            out(s, "comp.a 100 1 y\r\ncomp.b 200 50 n\r\ncomp.c 7 3 m\r\ncomp.d 9 9 y\r\ncomp.e 0 1 y\r\n.\r\n");
        } else if (strcmp(line, "POST\r\n") == 0) {
            out(s, cfg.post_reply);
            if (strncmp(cfg.post_reply, "340", 3) == 0) {
                data[0] = '\0';
                while (getline_s(s, line, sizeof line) == 0) {
                    if (strcmp(line, ".\r\n") == 0)
                        break;
                    strncat(data, line, sizeof data - strlen(data) - 1);
                }
                out(s, cfg.posted_reply);
            }
        } else if (strcmp(line, "QUIT\r\n") == 0) {
            out(s, "205 bye\r\n");
            break;
        } else {
            out(s, "500 What?\r\n");
        }
    }
    close(s);
    return NULL;
}

static void defaults(void)
{
    cfg.greeting = "200 news.test ready, posting allowed\r\n";
    cfg.mode_reader = "200 reader mode\r\n";
    cfg.pass_reply = "281 Authentication accepted\r\n";
    cfg.over_500 = 0;
    cfg.post_reply = "340 Send article\r\n";
    cfg.posted_reply = "240 Article received\r\n";
}

static pthread_t start(void)
{
    seen[0] = data[0] = '\0';
    pthread_t t;
    pthread_create(&t, NULL, server, NULL);
    return t;
}

static mail_server_t srv(void)
{
    return (mail_server_t){ .host = "127.0.0.1", .port = port, .user = NULL, .pass = NULL,
                            .timeout_ms = 2000, .cancel_fd = -1 };
}

static double ms_since(const struct timespec *t0)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (t.tv_sec - t0->tv_sec) * 1000.0 + (t.tv_nsec - t0->tv_nsec) / 1e6;
}

static void test_open(void)
{
    nntp_t n;
    char why[200];
    mail_server_t s = srv();

    defaults();
    pthread_t t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == 0);
    CHECK(n.can_post);
    nntp_close(&n);
    nntp_close(&n);                             // safe twice
    pthread_join(t, NULL);
    CHECK(strstr(seen, "MODE READER\r\n") != NULL);
    CHECK(strstr(seen, "AUTHINFO") == NULL);    // no user: no login
    CHECK(strstr(seen, "QUIT\r\n") != NULL);

    defaults();
    cfg.greeting = "201 no posting\r\n";
    cfg.mode_reader = "201 still no posting\r\n";
    t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == 0 && !n.can_post);
    nntp_close(&n);
    pthread_join(t, NULL);

    // MODE READER unknown: the greeting's answer stands (both ways)
    defaults();
    cfg.mode_reader = "500 What?\r\n";
    t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == 0 && n.can_post);
    nntp_close(&n);
    pthread_join(t, NULL);
    cfg.greeting = "201 no posting\r\n";
    t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == 0 && !n.can_post);
    nntp_close(&n);
    pthread_join(t, NULL);

    defaults();
    cfg.greeting = "400 Service temporarily unavailable\r\n";
    t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == -1 && errno == EIO);
    CHECK(strstr(why, "400 Service temporarily unavailable") != NULL);
    nntp_close(&n);                             // safe after a failed open
    pthread_join(t, NULL);

    cfg.greeting = "502 You have no permission to talk\r\n";
    t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == -1 && errno == EACCES);
    CHECK(strstr(why, "502 You have no permission") != NULL);
    pthread_join(t, NULL);
}

static void test_auth(void)
{
    nntp_t n;
    char why[200];
    mail_server_t s = srv();
    s.user = "ann";
    s.pass = "secret word";

    defaults();
    pthread_t t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == 0);
    nntp_close(&n);
    pthread_join(t, NULL);
    CHECK(strstr(seen, "AUTHINFO USER ann\r\nAUTHINFO PASS secret word\r\n") != NULL);
    CHECK(strstr(seen, "MODE READER") < strstr(seen, "AUTHINFO USER"));

    cfg.pass_reply = "481 Authentication failed\r\n";
    t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == -1 && errno == EACCES);
    CHECK(strstr(why, "AUTHINFO PASS: 481 Authentication failed") != NULL);
    pthread_join(t, NULL);

    s.pass = "bad\r\nQUIT";
    defaults();
    t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == -1 && errno == EINVAL);
    pthread_join(t, NULL);
    CHECK(strstr(seen, "AUTHINFO") == NULL);
}

static void test_group(void)
{
    nntp_t n;
    char why[200];
    mail_server_t s = srv();
    defaults();
    pthread_t t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == 0);
    nntp_group_t g = { 0 };
    CHECK(nntp_group(&n, "comp.test", &g, why, sizeof why) == 0);
    CHECK(g.count == 3 && g.low == 10 && g.high == 12);
    CHECK(nntp_group(&n, "no.such", &g, why, sizeof why) == -1 && errno == ENOENT);
    CHECK(strstr(why, "GROUP no.such: 411 No such group") != NULL);
    CHECK(nntp_group(&n, "empty.group", &g, why, sizeof why) == 0);
    CHECK(g.count == 0 && g.low == 0 && g.high == 0);
    CHECK(nntp_group(&n, "bad name", &g, why, sizeof why) == -1 && errno == EINVAL);
    CHECK(nntp_group(&n, "comp.test", NULL, why, sizeof why) == 0);
    nntp_close(&n);
    pthread_join(t, NULL);
    CHECK(strstr(seen, "bad name") == NULL);
}

typedef struct {
    int calls, stop_after;
    long nums[8];
    char subj[3][64], refs[3][64];
} over_seen_t;

static int over_cb(const nntp_over_t *o, void *arg)
{
    over_seen_t *v = arg;
    if (v->calls < 8)
        v->nums[v->calls] = o->num;
    if (v->calls < 3) {
        snprintf(v->subj[v->calls], sizeof v->subj[0], "%s", o->subject);
        snprintf(v->refs[v->calls], sizeof v->refs[0], "%s", o->refs);
    }
    v->calls++;
    return v->stop_after != 0 && v->calls >= v->stop_after;
}

static void test_over(void)
{
    nntp_t n;
    char why[200];
    mail_server_t s = srv();
    defaults();
    pthread_t t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == 0);

    over_seen_t v = { 0 };
    CHECK(nntp_over(&n, 10, 12, over_cb, &v, why, sizeof why) == 0);
    CHECK(v.calls == 3 && v.nums[0] == 10 && v.nums[1] == 11 && v.nums[2] == 12);
    CHECK(strcmp(v.subj[0], "First post") == 0 && strcmp(v.refs[0], "") == 0);
    CHECK(strcmp(v.refs[1], "<a@x>") == 0);
    CHECK(strcmp(v.subj[2], "Caf\xc3\xa9 \xe2\x82\xac") == 0 && strcmp(v.refs[2], "<a@x> <b@y>") == 0);

    // stop early: the rest is drained and the next command works
    v = (over_seen_t){ .stop_after = 1 };
    CHECK(nntp_over(&n, 10, 12, over_cb, &v, why, sizeof why) == 0);
    CHECK(v.calls == 1);
    nntp_group_t g;
    CHECK(nntp_group(&n, "comp.test", &g, why, sizeof why) == 0 && g.high == 12);

    // empty range
    v = (over_seen_t){ 0 };
    CHECK(nntp_over(&n, 100, 200, over_cb, &v, why, sizeof why) == 0 && v.calls == 0);

    // a bad line is skipped, the page is kept
    v = (over_seen_t){ 0 };
    CHECK(nntp_over(&n, 20, 22, over_cb, &v, why, sizeof why) == 0);
    CHECK(v.calls == 2 && v.nums[0] == 20 && v.nums[1] == 22);

    // a line over 8 KB: EMSGSIZE, the others delivered, the connection usable
    v = (over_seen_t){ 0 };
    CHECK(nntp_over(&n, 30, 32, over_cb, &v, why, sizeof why) == -1 && errno == EMSGSIZE);
    CHECK(v.calls == 2 && v.nums[0] == 30 && v.nums[1] == 32);
    CHECK(nntp_group(&n, "comp.test", &g, why, sizeof why) == 0);
    nntp_close(&n);
    pthread_join(t, NULL);

    // OVER unknown: retried as XOVER
    defaults();
    cfg.over_500 = 1;
    t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == 0);
    v = (over_seen_t){ 0 };
    CHECK(nntp_over(&n, 10, 12, over_cb, &v, why, sizeof why) == 0 && v.calls == 3);
    nntp_close(&n);
    pthread_join(t, NULL);
    CHECK(strstr(seen, "OVER 10-12\r\nXOVER 10-12\r\n") != NULL);
}

static void test_over_parse(void)
{
    nntp_over_t o;
    char l1[] = "5\tSubj\tFrom\tDate\t<m@x>\t<r@x>\t123\t4\r\n";
    CHECK(nntp_over_parse(l1, &o) == 0);
    CHECK(o.num == 5 && o.bytes == 123 && o.lines == 4);
    CHECK(strcmp(o.subject, "Subj") == 0 && strcmp(o.from, "From") == 0 && strcmp(o.date, "Date") == 0);
    CHECK(strcmp(o.msgid, "<m@x>") == 0 && strcmp(o.refs, "<r@x>") == 0);
    char l2[] = "5\tonly\tfive\tfields\there";
    CHECK(nntp_over_parse(l2, &o) == -1 && errno == EINVAL);
    char l3[] = "x5\tS\tF\tD\t<m>\t\t1\t1";
    CHECK(nntp_over_parse(l3, &o) == -1 && errno == EINVAL);
    char l4[] = "6\t\t\t\t\t\t\t";                  // eight empty-ish fields
    CHECK(nntp_over_parse(l4, &o) == 0 && o.num == 6 && o.subject[0] == '\0' && o.bytes == 0);
}

static void test_article(void)
{
    nntp_t n;
    char why[200];
    mail_server_t s = srv();
    defaults();
    pthread_t t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == 0);
    mbuf_t a = { 0 };
    CHECK(nntp_article(&n, 10, &a, 1 << 20, why, sizeof why) == 0);
    CHECK(a.p != NULL && strcmp(a.p, "From: Ann <ann@x.org>\r\nSubject: First\r\n\r\n.hidden\r\n.\r\nend\r\n") == 0);
    CHECK(nntp_article(&n, 99, &a, 1 << 20, why, sizeof why) == -1 && errno == ENOENT);
    CHECK(strstr(why, "ARTICLE 99: 430") != NULL);
    CHECK(nntp_article(&n, 11, &a, 1000, why, sizeof why) == -1 && errno == EMSGSIZE);
    CHECK(a.len == 0);
    CHECK(nntp_article(&n, 10, &a, 1 << 20, why, sizeof why) == 0 && strstr(a.p, ".hidden") != NULL);
    CHECK(nntp_article(&n, 11, &a, 1 << 20, why, sizeof why) == 0 && a.len == 50 * 90);
    // the server closes mid-reply
    CHECK(nntp_article(&n, 13, &a, 1 << 20, why, sizeof why) == -1 && errno == EIO);
    CHECK(strstr(why, "ARTICLE 13") != NULL);
    nntp_close(&n);
    mbuf_free(&a);
    pthread_join(t, NULL);
}

typedef struct { int calls; char names[5][16]; long low[5], high[5]; char status[5]; } list_seen_t;

static int list_cb(const char *name, long low, long high, char status, void *arg)
{
    list_seen_t *v = arg;
    if (v->calls < 5) {
        snprintf(v->names[v->calls], sizeof v->names[0], "%s", name);
        v->low[v->calls] = low;
        v->high[v->calls] = high;
        v->status[v->calls] = status;
    }
    v->calls++;
    return 0;
}

static void test_list(void)
{
    nntp_t n;
    char why[200];
    mail_server_t s = srv();
    defaults();
    pthread_t t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == 0);
    list_seen_t v = { 0 };
    CHECK(nntp_list_active(&n, "comp.*", 0, list_cb, &v, why, sizeof why) == 0);
    CHECK(v.calls == 5);
    CHECK(strcmp(v.names[1], "comp.b") == 0 && v.low[1] == 50 && v.high[1] == 200 && v.status[1] == 'n');
    v = (list_seen_t){ 0 };
    CHECK(nntp_list_active(&n, "comp.*", 2, list_cb, &v, why, sizeof why) == 0);
    CHECK(v.calls == 2);
    nntp_group_t g;
    CHECK(nntp_group(&n, "comp.test", &g, why, sizeof why) == 0);
    CHECK(nntp_list_active(&n, "comp. *", 2, list_cb, &v, why, sizeof why) == -1 && errno == EINVAL);
    nntp_close(&n);
    pthread_join(t, NULL);
    CHECK(strstr(seen, "LIST ACTIVE comp.*\r\n") != NULL);
}

static void test_post(void)
{
    nntp_t n;
    char why[200];
    mail_server_t s = srv();
    // a bare LF, a line starting with "." and one with only "."; no final line break
    const char *art = "Newsgroups: comp.test\r\nSubject: hi\n\nHello\n.hidden\n.\nlast";

    defaults();
    pthread_t t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == 0);
    CHECK(nntp_post(&n, art, strlen(art), why, sizeof why) == 0);
    nntp_close(&n);
    pthread_join(t, NULL);
    CHECK(strcmp(data, "Newsgroups: comp.test\r\nSubject: hi\r\n\r\nHello\r\n..hidden\r\n..\r\nlast\r\n") == 0);

    cfg.posted_reply = "441 Posting failed: no such group\r\n";
    t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == 0);
    CHECK(nntp_post(&n, art, strlen(art), why, sizeof why) == -1 && errno == EIO);
    CHECK(strstr(why, "441 Posting failed: no such group") != NULL);
    nntp_close(&n);
    pthread_join(t, NULL);

    defaults();
    cfg.post_reply = "440 Posting not permitted\r\n";
    t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == 0);
    CHECK(nntp_post(&n, art, strlen(art), why, sizeof why) == -1 && errno == EPERM);
    nntp_group_t g;
    CHECK(nntp_group(&n, "comp.test", &g, why, sizeof why) == 0);       // still usable
    nntp_close(&n);
    pthread_join(t, NULL);

    defaults();
    cfg.greeting = "201 no posting\r\n";
    cfg.mode_reader = "201 no posting\r\n";
    t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == 0);
    CHECK(nntp_post(&n, art, strlen(art), why, sizeof why) == -1 && errno == EPERM);
    nntp_close(&n);
    pthread_join(t, NULL);
    CHECK(strstr(seen, "POST") == NULL);
}

static void test_wait(void)
{
    nntp_t n;
    char why[200];
    defaults();
    mail_server_t s = srv();
    s.timeout_ms = 300;
    pthread_t t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == 0);
    struct timespec t0;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    CHECK(nntp_group(&n, "stall.group", NULL, why, sizeof why) == -1 && errno == ETIMEDOUT);
    CHECK(ms_since(&t0) < 1500);
    nntp_close(&n);
    pthread_join(t, NULL);

    int p[2];
    CHECK(pipe(p) == 0);
    s = srv();
    s.timeout_ms = 0;
    s.cancel_fd = p[0];
    t = start();
    CHECK(nntp_open(&n, &s, why, sizeof why) == 0);
    clock_gettime(CLOCK_MONOTONIC, &t0);
    CHECK(write(p[1], "x", 1) == 1);
    CHECK(nntp_group(&n, "stall.group", NULL, why, sizeof why) == -1 && errno == ECANCELED);
    CHECK(ms_since(&t0) < 1000);
    nntp_close(&n);
    pthread_join(t, NULL);
    close(p[0]);
    close(p[1]);

    mail_server_t tls = { .host = "news.example", .port = 563 };
    CHECK(mconn_implicit_tls(&tls));
    tls.port = 119;
    CHECK(!mconn_implicit_tls(&tls));
}

int main(void)
{
    lis = socket(AF_INET, SOCK_STREAM, 0);
    int one = 1;
    setsockopt(lis, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    if (bind(lis, (struct sockaddr *)&a, sizeof a) != 0 || listen(lis, 4) != 0) {
        perror("bind");
        return 1;
    }
    socklen_t al = sizeof a;
    getsockname(lis, (struct sockaddr *)&a, &al);
    port = ntohs(a.sin_port);

    test_open();
    test_auth();
    test_group();
    test_over();
    test_over_parse();
    test_article();
    test_list();
    test_post();
    test_wait();
    printf("test_nntp: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
