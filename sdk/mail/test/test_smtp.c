// Host test for smtp.c: a fake server thread on the loopback answers scripted
// replies. TLS is stubbed (no-op), so STARTTLS runs on a plain port; implicit
// TLS (465) is a board matter.
#include "smtp.h"

#include <ace/tls.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <netinet/in.h>

#include "b64.h"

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

enum { M_NORMAL, M_NO_STARTTLS, M_BAD_AUTH, M_LOGIN_ONLY, M_BAD_RCPT, M_REJECT_DATA, M_CLOSE_AT_DATA };
static int lis, port, mode;
static char seen[8192];     // every command line the client sent
static char data[8192];     // the DATA payload as received (after the dot-stuffing)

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

static void *server(void *arg)
{
    (void)arg;
    int s = accept(lis, NULL, NULL);
    if (s < 0)
        return NULL;
    out(s, "220 smtp.test ESMTP ready\r\n");
    int tls = 0, authed = 0;
    char line[600];
    while (getline_s(s, line, sizeof line) == 0) {
        strncat(seen, line, sizeof seen - strlen(seen) - 1);
        if (strncmp(line, "EHLO", 4) == 0) {
            out(s, "250-smtp.test hello\r\n250-SIZE 35882577\r\n");
            if (mode != M_NO_STARTTLS && !tls)
                out(s, "250-STARTTLS\r\n");
            if (mode == M_LOGIN_ONLY)
                out(s, "250 AUTH LOGIN XOAUTH2\r\n");
            else
                out(s, "250 AUTH LOGIN PLAIN\r\n");
        } else if (strncmp(line, "STARTTLS", 8) == 0) {
            out(s, "220 2.0.0 Ready to start TLS\r\n");
            tls = 1;
        } else if (strncmp(line, "AUTH PLAIN ", 11) == 0) {
            if (mode == M_BAD_AUTH) {
                out(s, "535-5.7.8 Username and Password not accepted.\r\n535 5.7.8 Learn more\r\n");
            } else {
                out(s, "235 2.7.0 Accepted\r\n");
                authed = 1;
            }
        } else if (strncmp(line, "AUTH LOGIN", 10) == 0) {
            out(s, "334 VXNlcm5hbWU6\r\n");
            getline_s(s, line, sizeof line);
            strncat(seen, line, sizeof seen - strlen(seen) - 1);
            out(s, "334 UGFzc3dvcmQ6\r\n");
            getline_s(s, line, sizeof line);
            strncat(seen, line, sizeof seen - strlen(seen) - 1);
            out(s, "235 2.7.0 Accepted\r\n");
            authed = 1;
        } else if (strncmp(line, "MAIL FROM:", 10) == 0) {
            out(s, authed ? "250 2.1.0 OK\r\n" : "530 5.7.0 Authentication Required\r\n");
        } else if (strncmp(line, "RCPT TO:", 8) == 0) {
            if (mode == M_BAD_RCPT && strstr(line, "nobody") != NULL)
                out(s, "550 5.1.1 The email account that you tried to reach does not exist\r\n");
            else
                out(s, "250 2.1.5 OK\r\n");
        } else if (strncmp(line, "DATA", 4) == 0) {
            if (mode == M_CLOSE_AT_DATA) {
                close(s);
                return NULL;
            }
            out(s, "354 Go ahead\r\n");
            data[0] = '\0';
            while (getline_s(s, line, sizeof line) == 0) {
                if (strcmp(line, ".\r\n") == 0)
                    break;
                strncat(data, line, sizeof data - strlen(data) - 1);
            }
            out(s, mode == M_REJECT_DATA ? "554 5.7.1 Message looks like spam\r\n" : "250 2.0.0 OK queued\r\n");
        } else if (strncmp(line, "QUIT", 4) == 0) {
            out(s, "221 2.0.0 closing\r\n");
            break;
        } else {
            out(s, "500 5.5.1 unknown\r\n");
        }
    }
    close(s);
    return NULL;
}

static pthread_t start(int m)
{
    mode = m;
    seen[0] = data[0] = '\0';
    tls_calls = 0;
    pthread_t t;
    pthread_create(&t, NULL, server, NULL);
    return t;
}

static mail_server_t srv(void)
{
    return (mail_server_t){ .host = "127.0.0.1", .port = port, .user = "me@example.com", .pass = "app pass",
                            .timeout_ms = 2000, .cancel_fd = -1 };
}

static const char *const RCPT2[] = { "ann@b.com", "carl@d.org" };

static void test_success(void)
{
    pthread_t t = start(M_NORMAL);
    mail_server_t s = srv();
    char err[200] = "x";
    // a bare LF, a line starting with "." and one with only "."; no final line break
    const char *msg = "Subject: hi\nTo: ann@b.com\n\nHello\n.hidden\n.\nlast";
    CHECK(smtp_send(&s, "me@example.com", RCPT2, 2, msg, strlen(msg), err, sizeof err) == 0);
    CHECK(err[0] == '\0');
    pthread_join(t, NULL);
    CHECK(tls_calls == 1);
    CHECK(strstr(seen, "EHLO ace\r\n") != NULL);
    char *first_ehlo = strstr(seen, "EHLO");
    CHECK(first_ehlo != NULL && strstr(first_ehlo + 4, "EHLO") != NULL);        // again after STARTTLS
    CHECK(strstr(seen, "STARTTLS\r\n") != NULL);
    // AUTH PLAIN: base64 of "\0me@example.com\0app pass"
    uint8_t cred[64];
    memcpy(cred, "\0me@example.com\0app pass", 24);
    char want[100] = "AUTH PLAIN ";
    b64_encode(cred, 24, want + 11);
    CHECK(strstr(seen, want) != NULL);
    CHECK(strstr(seen, "MAIL FROM:<me@example.com>\r\n") != NULL);
    CHECK(strstr(seen, "RCPT TO:<ann@b.com>\r\n") != NULL);
    CHECK(strstr(seen, "RCPT TO:<carl@d.org>\r\n") != NULL);
    CHECK(strstr(seen, "QUIT") != NULL);
    CHECK(strcmp(data, "Subject: hi\r\nTo: ann@b.com\r\n\r\nHello\r\n..hidden\r\n..\r\nlast\r\n") == 0);
    // STARTTLS comes before the password
    CHECK(strstr(seen, "STARTTLS") < strstr(seen, "AUTH PLAIN"));
}

static void test_auth(void)
{
    char err[200] = "";
    mail_server_t s = srv();
    pthread_t t = start(M_BAD_AUTH);
    CHECK(smtp_send(&s, "me@example.com", RCPT2, 1, "x\r\n", 3, err, sizeof err) == -1 && errno == EACCES);
    CHECK(strstr(err, "AUTH PLAIN") != NULL && strstr(err, "5.7.8") != NULL && strstr(err, "App Password") != NULL);
    pthread_join(t, NULL);
    CHECK(strstr(seen, "MAIL FROM") == NULL);

    // PLAIN not offered: AUTH LOGIN with two base64 lines
    t = start(M_LOGIN_ONLY);
    CHECK(smtp_send(&s, "me@example.com", RCPT2, 1, "x\r\n", 3, err, sizeof err) == 0);
    pthread_join(t, NULL);
    CHECK(strstr(seen, "AUTH LOGIN\r\n") != NULL);
    CHECK(strstr(seen, "bWVAZXhhbXBsZS5jb20=\r\n") != NULL);        // me@example.com
    CHECK(strstr(seen, "YXBwIHBhc3M=\r\n") != NULL);                // app pass
}

static void test_refusals(void)
{
    char err[300] = "";
    mail_server_t s = srv();
    const char *const bad[] = { "ann@b.com", "nobody@b.com" };
    pthread_t t = start(M_BAD_RCPT);
    CHECK(smtp_send(&s, "me@example.com", bad, 2, "x\r\n", 3, err, sizeof err) == -1 && errno == EPROTO);
    CHECK(strstr(err, "RCPT TO <nobody@b.com>: 550 5.1.1") != NULL);
    pthread_join(t, NULL);
    CHECK(strstr(seen, "DATA") == NULL);

    t = start(M_NO_STARTTLS);
    err[0] = '\0';
    CHECK(smtp_send(&s, "me@example.com", RCPT2, 1, "x\r\n", 3, err, sizeof err) == -1 && errno == EPROTO);
    CHECK(strstr(err, "STARTTLS") != NULL);
    pthread_join(t, NULL);
    CHECK(strstr(seen, "AUTH") == NULL);                // the password was never sent

    t = start(M_REJECT_DATA);
    err[0] = '\0';
    CHECK(smtp_send(&s, "me@example.com", RCPT2, 1, "x\r\n", 3, err, sizeof err) == -1 && errno == EPROTO);
    CHECK(strstr(err, "554 5.7.1") != NULL);
    pthread_join(t, NULL);

    t = start(M_CLOSE_AT_DATA);
    err[0] = '\0';
    CHECK(smtp_send(&s, "me@example.com", RCPT2, 1, "x\r\n", 3, err, sizeof err) == -1 && errno == EIO);
    CHECK(strstr(err, "DATA") != NULL);
    pthread_join(t, NULL);
}

static void test_arguments(void)
{
    char err[200] = "";
    mail_server_t s = srv();
    // nothing is sent for these: no server thread is started, so a connect would hang or fail differently
    CHECK(smtp_send(&s, "me@example.com", RCPT2, 0, "x", 1, err, sizeof err) == -1 && errno == EINVAL);
    const char *const inj[] = { "a@b.com>\r\nRCPT TO:<x@y.z" };
    CHECK(smtp_send(&s, "me@example.com", inj, 1, "x", 1, err, sizeof err) == -1 && errno == EINVAL);
    CHECK(strstr(err, "recipient") != NULL);
    CHECK(smtp_send(&s, "a b@c", RCPT2, 1, "x", 1, err, sizeof err) == -1 && errno == EINVAL);

    mail_server_t d = srv();
    d.port = 1;                                         // nobody listens
    CHECK(smtp_send(&d, "me@example.com", RCPT2, 1, "x", 1, err, sizeof err) == -1 && errno == ECONNREFUSED);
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

    test_success();
    test_auth();
    test_refusals();
    test_arguments();
    printf("test_smtp: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
