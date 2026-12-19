// Host test for imap.c: a fake server thread on the loopback answers scripted
// replies. TLS is stubbed (no-op), so the STARTTLS path is exercised on a plain port;
// implicit TLS (993) is a board matter.
#include "imap.h"

#include <ace/tls.h>
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "net_util.h"

static int tls_calls;
int ace_tls_start(int fd, const ace_tls_opts_t *o, char *err, size_t n)
{
    (void)fd; (void)err; (void)n;
    if (o->hostname == NULL) { errno = EINVAL; return -1; }
    tls_calls++;
    return 0;
}
int ace_tls_info(int fd, ace_tls_info_t *i) { (void)fd; (void)i; errno = EINVAL; return -1; }

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

// ---- the fake server ----
enum { M_NORMAL, M_NO_STARTTLS, M_NO_MOVE, M_BAD_LOGIN, M_STALL, M_PREAUTH_BYE };
static int lis, port, mode;
static char seen[8192];     // every command line the client sent, for the checks
static char lit[4096];      // the bytes of the last APPEND literal
static size_t lit_n;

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

static void reply(int s, const char *tag, const char *fmt)
{
    char l[300];
    snprintf(l, sizeof l, "%s %s\r\n", tag, fmt);
    out(s, l);
}

static void *server(void *arg)
{
    (void)arg;
    int s = accept(lis, NULL, NULL);
    if (s < 0)
        return NULL;
    if (mode == M_PREAUTH_BYE) {
        out(s, "* BYE go away\r\n");
        close(s);
        return NULL;
    }
    out(s, "* OK [CAPABILITY IMAP4rev1] ready\r\n");
    int authed = 0;
    char line[512];
    while (getline_s(s, line, sizeof line) == 0) {
        strncat(seen, line, sizeof seen - strlen(seen) - 1);
        char tag[16], cmd[512];
        if (sscanf(line, "%15s %511[^\r\n]", tag, cmd) < 2)
            continue;
        if (strcmp(cmd, "CAPABILITY") == 0) {
            char caps[200] = "* CAPABILITY IMAP4rev1 UIDPLUS";
            if (mode != M_NO_STARTTLS && !authed)
                strcat(caps, " STARTTLS");
            if (mode != M_NO_MOVE && authed)
                strcat(caps, " MOVE");
            strcat(caps, "\r\n");
            out(s, caps);
            reply(s, tag, "OK done");
        } else if (strcmp(cmd, "STARTTLS") == 0) {
            reply(s, tag, "OK Begin TLS");
        } else if (strncmp(cmd, "LOGIN ", 6) == 0) {
            if (mode == M_BAD_LOGIN) {
                reply(s, tag, "NO [AUTHENTICATIONFAILED] Invalid credentials");
            } else {
                authed = 1;
                reply(s, tag, "OK logged in");
            }
        } else if (strncmp(cmd, "LIST", 4) == 0) {
            out(s, "* LIST (\\HasNoChildren) \"/\" \"INBOX\"\r\n"
                   "* LIST (\\HasNoChildren \\Trash) \"/\" \"[Gmail]/Trash\"\r\n"
                   "* LIST (\\HasNoChildren) \"/\" \"Entw&APw-rfe\"\r\n");
            reply(s, tag, "OK LIST done");
        } else if (strncmp(cmd, "SELECT ", 7) == 0) {
            if (strstr(cmd, "Nope") != NULL) {
                reply(s, tag, "NO [NONEXISTENT] Unknown Mailbox");
            } else {
                out(s, "* 42 EXISTS\r\n* OK [UIDVALIDITY 777] ok\r\n* OK [UIDNEXT 1043] ok\r\n"
                       "* FLAGS (\\Seen \\Answered)\r\n");
                reply(s, tag, "OK [READ-WRITE] SELECT done");
            }
        } else if (strncmp(cmd, "UID SEARCH", 10) == 0) {
            out(s, "* SEARCH 100 101\r\n* SEARCH 205\r\n");
            reply(s, tag, "OK done");
        } else if (strncmp(cmd, "UID FETCH 99 ", 13) == 0) {
            out(s, "* 1 FETCH (UID 99 FLAGS (\\Se");   // the connection dies mid-response
            close(s);
            return NULL;
        } else if (strstr(cmd, "ENVELOPE") != NULL) {
            out(s, "* 1 FETCH (UID 100 FLAGS (\\Seen) INTERNALDATE \"17-Jul-1996 02:44:25 -0700\" RFC822.SIZE 2048 "
                   "ENVELOPE (\"Wed, 17 Jul 1996 02:23:25 -0700\" \"Hello\" ((\"Ann\" NIL \"ann\" \"b.com\")) NIL NIL "
                   "((NIL NIL \"me\" \"c.org\")) NIL NIL NIL \"<id1@b.com>\"))\r\n"
                   "* 43 EXISTS\r\n"
                   "* 2 FETCH (UID 101 FLAGS () INTERNALDATE \"18-Jul-1996 02:44:25 -0700\" RFC822.SIZE 99 "
                   "ENVELOPE (\"Thu, 18 Jul 1996 02:23:25 -0700\" {7}\r\nLit \r\nl ((NIL NIL \"x\" \"y.z\")) NIL NIL "
                   "NIL NIL NIL NIL \"<id2@y.z>\"))\r\n");
            reply(s, tag, "OK FETCH done");
        } else if (strstr(cmd, "(UID FLAGS)") != NULL) {
            out(s, "* 1 FETCH (UID 100 FLAGS (\\Seen \\Flagged))\r\n");
            reply(s, tag, "OK done");
        } else if (strstr(cmd, "BODYSTRUCTURE") != NULL) {
            if (strstr(cmd, "FETCH 5000") != NULL) {
                reply(s, tag, "OK done");
            } else {
                out(s, "* 1 FETCH (UID 100 BODYSTRUCTURE (\"text\" \"plain\" (\"charset\" \"utf-8\") NIL NIL \"7bit\" 26 1))\r\n");
                reply(s, tag, "OK done");
            }
        } else if (strstr(cmd, "BODY.PEEK[1]") != NULL) {
            out(s, "* 1 FETCH (UID 100 FLAGS (\\Seen) BODY[1] {26}\r\nabcdefghijklmnopqrstuvwxyz)\r\n");
            reply(s, tag, "OK done");
        } else if (strstr(cmd, "BODY.PEEK[9]") != NULL) {
            out(s, "* 1 FETCH (UID 100)\r\n");
            reply(s, tag, "OK done");
        } else if (strncmp(cmd, "UID STORE", 9) == 0 || strncmp(cmd, "UID MOVE", 8) == 0
                   || strncmp(cmd, "UID COPY", 8) == 0 || strncmp(cmd, "UID EXPUNGE", 11) == 0) {
            out(s, "* 3 EXPUNGE\r\n");
            reply(s, tag, "OK done");
        } else if (strncmp(cmd, "APPEND ", 7) == 0) {
            // The folder name picks the behavior: "Refuse" (NO before "+"), "Drop" (the connection
            // dies mid-literal), "NoAfter" (NO after the bytes), "NoUidplus" (OK without APPENDUID).
            size_t n = 0;
            const char *br = strrchr(cmd, '{');
            if (br != NULL)
                n = (size_t)strtoul(br + 1, NULL, 10);
            if (strstr(cmd, "Refuse") != NULL) {
                reply(s, tag, "NO [TRYCREATE] no such folder");
                continue;
            }
            out(s, "+ Ready for literal data\r\n");
            lit_n = 0;
            bool dropped = false;
            while (lit_n < n && lit_n < sizeof lit) {
                ssize_t got = recv(s, lit + lit_n, n - lit_n < sizeof lit - lit_n ? n - lit_n : sizeof lit - lit_n, 0);
                if (got <= 0) { dropped = true; break; }
                lit_n += (size_t)got;
                if (strstr(cmd, "Drop") != NULL && lit_n >= 10) { dropped = true; break; }
            }
            if (dropped) {
                close(s);
                return NULL;
            }
            char tail[8];
            getline_s(s, tail, sizeof tail);       // the CRLF that ends the command
            if (strstr(cmd, "NoAfter") != NULL)
                reply(s, tag, "NO [OVERQUOTA] mailbox full");
            else if (strstr(cmd, "NoUidplus") != NULL)
                reply(s, tag, "OK APPEND completed");
            else
                reply(s, tag, "OK [APPENDUID 777 1044] APPEND completed");
        } else if (strcmp(cmd, "NOOP") == 0) {
            if (mode == M_STALL) {
                sleep(3);       // no answer: the client times out or is cancelled
                close(s);
                return NULL;
            }
            reply(s, tag, "OK noop");
        } else if (strcmp(cmd, "LOGOUT") == 0) {
            out(s, "* BYE bye\r\n");
            reply(s, tag, "OK logout");
            break;
        } else {
            reply(s, tag, "BAD unknown command");
        }
    }
    close(s);
    return NULL;
}

static pthread_t start(int m)
{
    mode = m;
    seen[0] = '\0';
    pthread_t t;
    pthread_create(&t, NULL, server, NULL);
    return t;
}

static mail_server_t srv(void)
{
    return (mail_server_t){ .host = "127.0.0.1", .port = port, .user = "me@example.com", .pass = "app pass",
                            .timeout_ms = 2000, .cancel_fd = -1 };
}

// ---- callbacks ----
typedef struct { int n; uint32_t uid[4]; uint32_t flags[4]; char subj[4][64]; char date[4][64]; } got_t;
static void on_msg(void *user, const imap_fetch_t *m)
{
    got_t *g = user;
    if (g->n < 4) {
        g->uid[g->n] = m->uid;
        g->flags[g->n] = m->flags;
        snprintf(g->subj[g->n], 64, "%.60s", m->has_envelope ? m->env.subject : "");
        snprintf(g->date[g->n], 64, "%.60s", m->internaldate);
    }
    g->n++;
}

typedef struct { char data[64]; size_t n; int stop_after; } sink_t;
static int sink_fn(void *user, const char *buf, size_t n)
{
    sink_t *s = user;
    memcpy(s->data + s->n, buf, n);
    s->n += n;
    return s->stop_after > 0 && (int)s->n >= s->stop_after;
}

static void test_session(void)
{
    pthread_t t = start(M_NORMAL);
    mail_server_t s = srv();
    char err[200] = "";
    tls_calls = 0;
    imap_t *m = imap_open(&s, err, sizeof err);
    CHECK(m != NULL);
    if (m == NULL) {
        printf("  open: %s\n", err);
        pthread_join(t, NULL);
        return;
    }
    CHECK(tls_calls == 1);
    CHECK(strstr(seen, "STARTTLS") != NULL);
    CHECK(strstr(seen, "LOGIN \"me@example.com\" \"app pass\"") != NULL);
    CHECK(imap_has_cap(imap_caps(m), "MOVE"));          // caps refreshed after login

    imap_folder_t *f = NULL;
    size_t nf = 0;
    CHECK(imap_list(m, &f, &nf) == 0 && nf == 3);
    CHECK(nf == 3 && strcmp(f[0].name, "INBOX") == 0);
    CHECK(nf == 3 && (f[1].attrs & IMAP_L_TRASH) && strcmp(f[1].raw, "[Gmail]/Trash") == 0);
    CHECK(nf == 3 && strcmp(f[2].raw, "Entw&APw-rfe") == 0 && strcmp(f[2].name, "Entw\xc3\xbc" "rfe") == 0);
    free(f);

    imap_sel_t st;
    CHECK(imap_select(m, "INBOX", &st) == 0);
    CHECK(st.exists == 42 && st.uidvalidity == 777 && st.uidnext == 1043);
    CHECK(imap_select(m, "Nope", &st) == -1 && errno == ENOENT);
    CHECK(strstr(imap_error(m), "Unknown Mailbox") != NULL);
    CHECK(imap_select(m, "INBOX", &st) == 0);           // still usable after a NO

    uint32_t *u = NULL;
    size_t nu = 0;
    CHECK(imap_search_uids(m, "UID 100:*", &u, &nu) == 0 && nu == 3);
    CHECK(nu == 3 && u[0] == 100 && u[1] == 101 && u[2] == 205);
    free(u);
    CHECK(imap_search_uids(m, "ALL\r\nA9 LOGOUT", &u, &nu) == -1 && errno == EINVAL);

    got_t g = { 0 };
    CHECK(imap_fetch_headers(m, "100:101", on_msg, &g) == 0);
    CHECK(g.n == 2 && g.uid[0] == 100 && g.uid[1] == 101);
    CHECK(g.n == 2 && strcmp(g.subj[0], "Hello") == 0 && strcmp(g.subj[1], "Lit \r\nl") == 0);
    CHECK(g.n == 2 && (g.flags[0] & IMAP_F_SEEN) && g.flags[1] == 0);
    CHECK(g.n == 2 && strncmp(g.date[0], "17-Jul-1996", 11) == 0);
    g.n = 0;
    CHECK(imap_fetch_flags(m, "100", on_msg, &g) == 0 && g.n == 1);
    CHECK((g.flags[0] & IMAP_F_FLAGGED) != 0);

    mime_part_t *root = NULL;
    CHECK(imap_fetch_structure(m, 100, &root) == 0 && root != NULL);
    CHECK(root != NULL && strcmp(root->type, "text") == 0 && root->size == 26);
    imap_part_free(root);
    CHECK(imap_fetch_structure(m, 5000, &root) == -1 && errno == ENOENT);

    sink_t sk = { .stop_after = 0 };
    CHECK(imap_fetch_part(m, 100, "1", 100, sink_fn, &sk) == 0);
    CHECK(sk.n == 26 && memcmp(sk.data, "abcdefghijklmnopqrstuvwxyz", 26) == 0);
    CHECK(strstr(seen, "BODY.PEEK[1]<0.101>") != NULL);
    sk = (sink_t){ 0 };
    CHECK(imap_fetch_part(m, 100, "1", 10, sink_fn, &sk) == 1);      // cut
    CHECK(sk.n == 10 && memcmp(sk.data, "abcdefghij", 10) == 0);
    sk = (sink_t){ .stop_after = 5 };
    CHECK(imap_fetch_part(m, 100, "1", 100, sink_fn, &sk) == -1 && errno == ECANCELED);
    CHECK(imap_fetch_part(m, 100, "9", 100, sink_fn, &sk) == -1 && errno == ENOENT);
    CHECK(imap_noop(m) == 0);                            // the stream is still in step

    CHECK(imap_store_flags(m, "100", "\\Seen", true) == 0);
    CHECK(strstr(seen, "UID STORE 100 +FLAGS.SILENT (\\Seen)") != NULL);
    CHECK(imap_store_flags(m, "100", "\\Seen", false) == 0);
    CHECK(strstr(seen, "-FLAGS.SILENT") != NULL);
    CHECK(imap_move(m, "100", "[Gmail]/Trash") == 0);
    CHECK(strstr(seen, "UID MOVE 100 \"[Gmail]/Trash\"") != NULL);
    CHECK(strstr(seen, "UID COPY") == NULL);
    CHECK(imap_delete(m, "100") == 0);
    CHECK(strstr(seen, "UID STORE 100 +FLAGS.SILENT (\\Deleted)") != NULL);
    imap_close(m);
    CHECK(strstr(seen, "LOGOUT") != NULL);
    pthread_join(t, NULL);
}

static void test_append(void)
{
    pthread_t t = start(M_NORMAL);
    mail_server_t s = srv();
    imap_t *m = imap_open(&s, NULL, 0);
    CHECK(m != NULL);
    if (m == NULL) {
        pthread_join(t, NULL);
        return;
    }
    static const char msg[] = "Subject: hi\r\n\r\nbody\r\n";
    uint32_t uid = 99;
    // UIDPLUS: the new UID comes back
    CHECK(imap_append(m, "Drafts", "\\Draft \\Seen", msg, sizeof msg - 1, &uid) == 0 && uid == 1044);
    CHECK(strstr(seen, "APPEND \"Drafts\" (\\Draft \\Seen) {") != NULL);
    CHECK(lit_n == sizeof msg - 1 && memcmp(lit, msg, lit_n) == 0);
    // no flags, a NULL uid
    CHECK(imap_append(m, "Drafts", "", msg, sizeof msg - 1, NULL) == 0);
    CHECK(strstr(seen, "APPEND \"Drafts\" () {") != NULL);
    // no APPENDUID in the answer: uid 0
    uid = 99;
    CHECK(imap_append(m, "NoUidplus", "", msg, sizeof msg - 1, &uid) == 0 && uid == 0);
    // a quote in the folder name is escaped; a control character is refused
    CHECK(imap_append(m, "a\"b NoUidplus", "", msg, sizeof msg - 1, &uid) == 0);
    CHECK(strstr(seen, "APPEND \"a\\\"b NoUidplus\"") != NULL);
    seen[0] = '\0';
    CHECK(imap_append(m, "bad\nname", "", msg, sizeof msg - 1, &uid) == -1 && errno == EINVAL);
    CHECK(imap_append(m, "Drafts", "\\Draft)", msg, sizeof msg - 1, &uid) == -1 && errno == EINVAL);
    CHECK(seen[0] == '\0');                                  // nothing was sent
    // the server refuses before "+": ENOENT, no bytes sent, the connection stays usable
    lit_n = 0;
    CHECK(imap_append(m, "Refuse", "", msg, sizeof msg - 1, &uid) == -1 && errno == ENOENT);
    CHECK(strstr(imap_error(m), "no such folder") != NULL && lit_n == 0);
    CHECK(imap_noop(m) == 0);
    // NO after the bytes: ENOENT, still in step
    CHECK(imap_append(m, "NoAfter", "", msg, sizeof msg - 1, &uid) == -1 && errno == ENOENT);
    CHECK(strstr(imap_error(m), "mailbox full") != NULL);
    CHECK(imap_noop(m) == 0);
    // the connection drops mid-literal: EIO, then every call fails with EIO
    char big[64];
    memset(big, 'x', sizeof big);
    CHECK(imap_append(m, "Drop", "", big, sizeof big, &uid) == -1 && errno == EIO);
    CHECK(imap_noop(m) == -1 && errno == EIO);
    imap_close(m);
    pthread_join(t, NULL);
}

static void test_open_failures(void)
{
    char err[200] = "";
    mail_server_t s = srv();

    pthread_t t = start(M_BAD_LOGIN);
    CHECK(imap_open(&s, err, sizeof err) == NULL && errno == EACCES);
    CHECK(strstr(err, "App Password") != NULL && strstr(err, "Invalid credentials") != NULL);
    pthread_join(t, NULL);

    t = start(M_NO_STARTTLS);
    err[0] = '\0';
    CHECK(imap_open(&s, err, sizeof err) == NULL && errno == EPROTO);
    CHECK(strstr(err, "STARTTLS") != NULL);
    CHECK(strstr(seen, "LOGIN") == NULL);               // the password was never sent
    pthread_join(t, NULL);

    t = start(M_PREAUTH_BYE);
    CHECK(imap_open(&s, err, sizeof err) == NULL && errno == EPROTO);
    pthread_join(t, NULL);

    // nothing listens: refused
    int dead = net_listen_tcp(port + 7, 1);
    close(dead);
    mail_server_t d = srv();
    d.port = port + 7;
    CHECK(imap_open(&d, err, sizeof err) == NULL && errno == ECONNREFUSED);
}

static void test_move_fallback(void)
{
    pthread_t t = start(M_NO_MOVE);
    mail_server_t s = srv();
    imap_t *m = imap_open(&s, NULL, 0);
    CHECK(m != NULL);
    if (m != NULL) {
        CHECK(!imap_has_cap(imap_caps(m), "MOVE"));
        CHECK(imap_move(m, "7,9", "[Gmail]/Trash") == 0);
        CHECK(strstr(seen, "UID COPY 7,9 \"[Gmail]/Trash\"") != NULL);
        CHECK(strstr(seen, "UID STORE 7,9 +FLAGS.SILENT (\\Deleted)") != NULL);
        CHECK(strstr(seen, "UID EXPUNGE 7,9") != NULL);
        imap_close(m);
    }
    pthread_join(t, NULL);
}

static void test_connection_lost(void)
{
    pthread_t t = start(M_NORMAL);
    mail_server_t s = srv();
    imap_t *m = imap_open(&s, NULL, 0);
    CHECK(m != NULL);
    if (m != NULL) {
        got_t g = { 0 };
        CHECK(imap_fetch_headers(m, "99", on_msg, &g) == -1 && errno == EIO);
        CHECK(strstr(imap_error(m), "connection lost") != NULL);
        CHECK(imap_noop(m) == -1 && errno == EIO);      // broken: no more calls
        imap_close(m);
    }
    pthread_join(t, NULL);
}

static int ms_since(const struct timespec *a)
{
    struct timespec b;
    clock_gettime(CLOCK_MONOTONIC, &b);
    return (int)((b.tv_sec - a->tv_sec) * 1000 + (b.tv_nsec - a->tv_nsec) / 1000000);
}

static void test_stall(void)
{
    // timeout
    pthread_t t = start(M_STALL);
    mail_server_t s = srv();
    s.timeout_ms = 300;
    imap_t *m = imap_open(&s, NULL, 0);
    CHECK(m != NULL);
    struct timespec t0;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    if (m != NULL) {
        CHECK(imap_noop(m) == -1 && errno == ETIMEDOUT);
        CHECK(ms_since(&t0) < 1500);
        imap_close(m);
    }
    pthread_join(t, NULL);

    // cancel
    int p[2];
    CHECK(pipe(p) == 0);
    t = start(M_STALL);
    s = srv();
    s.timeout_ms = 0;
    s.cancel_fd = p[0];
    m = imap_open(&s, NULL, 0);
    CHECK(m != NULL);
    if (m != NULL) {
        clock_gettime(CLOCK_MONOTONIC, &t0);
        struct timespec ts = { 0, 200 * 1000 * 1000 };
        // cancel from this thread, 200 ms into the wait: write first, the client's poll sees it
        CHECK(write(p[1], "x", 1) == 1);
        nanosleep(&ts, NULL);
        CHECK(imap_noop(m) == -1 && errno == ECANCELED);
        CHECK(ms_since(&t0) < 1000);
        imap_close(m);
    }
    pthread_join(t, NULL);
    close(p[0]);
    close(p[1]);
}

int main(void)
{
    for (port = 47300; port < 47340; port++) {
        lis = net_listen_tcp(port, 4);
        if (lis >= 0)
            break;
    }
    if (lis < 0) {
        printf("no free port\n");
        return 1;
    }
    // the server thread accepts on a nonblocking listener: make it blocking
    net_set_blocking(lis, true);

    test_session();
    test_append();
    test_open_failures();
    test_move_fallback();
    test_connection_lost();
    test_stall();
    close(lis);
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
