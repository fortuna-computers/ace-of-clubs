// Host test for mail_reply.c: reply recipients, subjects, threading headers and body texts.
#include <ace/tls.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mail_reply.h"

// mail_conn.c (for mbuf_t, used by compose.c) wants TLS; this test never connects
int ace_tls_start(int fd, const ace_tls_opts_t *o, char *err, size_t n)
{
    (void)fd; (void)o; (void)err; (void)n;
    errno = ENOSYS;
    return -1;
}
int ace_tls_info(int fd, ace_tls_info_t *i) { (void)fd; (void)i; errno = EINVAL; return -1; }

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static reply_t make(const char *hdrs, bool all, int *rc, char *why)
{
    reply_t r;
    *rc = reply_make(hdrs, strlen(hdrs), "me@x.org", all, &r, why, 200);
    return r;
}

static void test_recipients(void)
{
    char why[200] = "";
    int rc;
    const char *h = "From: Ann <ann@a.org>\r\nTo: me@x.org, Bob <bob@b.org>\r\nCc: ME@X.ORG, Cy <cy@c.org>, bob@B.org\r\n"
                    "Subject: Hello\r\nMessage-ID: <m1@a.org>\r\nDate: Mon, 1 Jan 2024 10:00:00 +0000\r\n\r\n";
    reply_t r = make(h, false, &rc, why);
    CHECK(rc == 0 && strcmp(r.to, "\"Ann\" <ann@a.org>") == 0 && r.cc[0] == '\0');
    CHECK(strcmp(r.subject, "Re: Hello") == 0);
    CHECK(strcmp(r.in_reply_to, "<m1@a.org>") == 0 && strcmp(r.references, "<m1@a.org>") == 0);
    CHECK(strcmp(r.who, "Ann") == 0 && strncmp(r.date, "Mon, 1 Jan", 10) == 0);

    r = make(h, true, &rc, why);       // own address (any case) gone, Bob once, Cy in Cc
    CHECK(rc == 0 && strcmp(r.to, "\"Ann\" <ann@a.org>, \"Bob\" <bob@b.org>") == 0);
    CHECK(strcmp(r.cc, "\"Cy\" <cy@c.org>") == 0);

    // Reply-To wins over From
    h = "From: Ann <ann@a.org>\r\nReply-To: list@a.org\r\nSubject: Re: Hello\r\n\r\n";
    r = make(h, false, &rc, why);
    CHECK(rc == 0 && strcmp(r.to, "list@a.org") == 0 && strcmp(r.subject, "Re: Hello") == 0);
    CHECK(r.in_reply_to[0] == '\0' && r.references[0] == '\0');

    // a name with a comma and an encoded word
    h = "From: =?UTF-8?Q?Jos=C3=A9?= <j@x.org>\r\nTo: \"Doe, John\" <d@x.org>\r\nSubject: =?UTF-8?Q?Caf=C3=A9?=\r\n\r\n";
    r = make(h, true, &rc, why);
    CHECK(rc == 0 && strcmp(r.to, "\"Jos\xc3\xa9\" <j@x.org>, \"Doe, John\" <d@x.org>") == 0);
    CHECK(strcmp(r.subject, "Re: Caf\xc3\xa9") == 0);

    // replying to a message of one's own: a plain Reply writes to the user, Reply all to the others
    h = "From: me@x.org\r\nTo: Bob <bob@b.org>\r\nSubject: x\r\n\r\n";
    r = make(h, false, &rc, why);
    CHECK(rc == 0 && strcmp(r.to, "me@x.org") == 0);
    r = make(h, true, &rc, why);
    CHECK(rc == 0 && strcmp(r.to, "\"Bob\" <bob@b.org>") == 0);
    // nobody left
    h = "From: me@x.org\r\nTo: me@x.org\r\n\r\n";
    r = make(h, true, &rc, why);
    CHECK(rc < 0 && why[0] != '\0');
    // no sender
    h = "Subject: x\r\n\r\n";
    r = make(h, false, &rc, why);
    CHECK(rc < 0 && strstr(why, "no sender") != NULL);
}

static void test_limits(void)
{
    char h[8192] = "From: a@a.org\r\nTo: ";
    char one[40];
    for (int i = 0; i < 40; i++) {
        snprintf(one, sizeof one, "%su%d@z.org", i ? ", " : "", i);
        strcat(h, one);
    }
    strcat(h, "\r\n\r\n");
    char why[200] = "";
    int rc;
    make(h, true, &rc, why);
    CHECK(rc < 0 && strstr(why, "too many recipients") != NULL);
    // 31 + the sender: exactly the limit
    char h2[8192] = "From: a@a.org\r\nTo: ";
    for (int i = 0; i < 31; i++) {
        snprintf(one, sizeof one, "%su%d@z.org", i ? ", " : "", i);
        strcat(h2, one);
    }
    strcat(h2, "\r\n\r\n");
    make(h2, true, &rc, why);
    CHECK(rc == 0);
}

static void test_subject_and_refs(void)
{
    char s[100];
    const char *h = "Subject: RE: again\r\n\r\n";
    reply_subject(h, strlen(h), false, s, sizeof s);
    CHECK(strcmp(s, "RE: again") == 0);
    reply_subject(h, strlen(h), true, s, sizeof s);
    CHECK(strcmp(s, "Fwd: RE: again") == 0);
    h = "Subject: fWd: x\r\n\r\n";
    reply_subject(h, strlen(h), true, s, sizeof s);
    CHECK(strcmp(s, "fWd: x") == 0);
    h = "Subject: Fw: x\r\n\r\n";
    reply_subject(h, strlen(h), true, s, sizeof s);
    CHECK(strcmp(s, "Fw: x") == 0);
    h = "Message-ID: <b@x>\r\nReferences: <a@x>\r\nFrom: p@q.org\r\n\r\n";
    int rc;
    char why[200];
    reply_t r = make(h, false, &rc, why);
    CHECK(rc == 0 && strcmp(r.references, "<a@x> <b@x>") == 0 && strcmp(r.subject, "Re: ") == 0);
}

static void test_texts(void)
{
    char *t = reply_new_text("");
    CHECK(t != NULL && t[0] == '\0');
    free(t);
    t = reply_new_text(NULL);
    CHECK(t != NULL && t[0] == '\0');
    free(t);
    t = reply_new_text("Ann\nhttp://a.org\n\n");
    CHECK(t != NULL && strcmp(t, "\n\n-- \nAnn\nhttp://a.org") == 0);
    CHECK(strstr(t, "\n-- \n") != NULL);          // the trailing space of the delimiter
    free(t);

    reply_t r = { .who = "Ann", .date = "Mon, 1 Jan 2024" };
    t = reply_quote_text("Me", &r, "line1\nline2\n");
    CHECK(t != NULL && strncmp(t, "\n\n-- \nMe\n\nOn Mon, 1 Jan 2024, Ann wrote:\n> line1\n> line2", 56) == 0);
    free(t);
    t = reply_quote_text("", &r, "x");
    CHECK(t != NULL && strncmp(t, "\n\nOn ", 5) == 0 && strstr(t, "-- ") == NULL);
    free(t);

    const char *h = "From: Ann <ann@a.org>\r\nTo: me@x.org\r\nSubject: Hi\r\nDate: D\r\n\r\n";
    t = reply_forward_text("Me", h, strlen(h), "orig text");
    CHECK(t != NULL && strncmp(t, "\n\n-- \nMe\n\n", 10) == 0);
    CHECK(t != NULL && strstr(t, "Forwarded message") != NULL && strstr(t, "ann@a.org") != NULL && strstr(t, "orig text") != NULL);
    free(t);
}

int main(void)
{
    test_recipients();
    test_limits();
    test_subject_and_refs();
    test_texts();
    printf("test_mail_reply: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
