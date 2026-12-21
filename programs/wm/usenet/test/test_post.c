// Host test for post.c.
#include <ace/tls.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "post.h"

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

static int follow(const char *h, followup_t *f, char *why)
{
    return post_followup(h, strlen(h), f, why, 200);
}

int main(void)
{
    followup_t f;
    char why[200];

    const char *h = "From: Ann <ann@x.org>\r\nNewsgroups: comp.a, comp.b\r\nFollowup-To: comp.b\r\n"
                    "Subject: Re: Hello\r\nMessage-ID: <m3@x>\r\nReferences: <m1@x> <m2@x>\r\n\r\n";
    CHECK(follow(h, &f, why) == 0);
    CHECK(strcmp(f.groups, "comp.b") == 0);                    // Followup-To wins
    CHECK(strcmp(f.subject, "Re: Hello") == 0);                // not doubled
    CHECK(strcmp(f.references, "<m1@x> <m2@x> <m3@x>") == 0);

    h = "Newsgroups: comp.a, comp.b\nSubject: =?UTF-8?Q?Caf=C3=A9?=\nMessage-ID: <m1@x>\n\n";
    CHECK(follow(h, &f, why) == 0);
    CHECK(strcmp(f.groups, "comp.a,comp.b") == 0);
    CHECK(strcmp(f.subject, "Re: Caf\xc3\xa9") == 0);
    CHECK(strcmp(f.references, "<m1@x>") == 0);

    h = "Newsgroups: comp.a\nFollowup-To: POSTER\nSubject: x\n\n";
    CHECK(follow(h, &f, why) == -1 && errno == EPERM && strstr(why, "poster") != NULL);
    h = "Subject: x\n\n";
    CHECK(follow(h, &f, why) == -1 && errno == EINVAL && why[0] != '\0');
    h = "Subject: Re: Re: x\nNewsgroups: a\n\n";
    CHECK(follow(h, &f, why) == 0 && strcmp(f.subject, "Re: Re: x") == 0);

    // a long References: the middle goes, the first and the last stay
    char big[4096];
    size_t o = (size_t)snprintf(big, sizeof big, "Newsgroups: a\nMessage-ID: <last@x>\nReferences:");
    for (int i = 0; i < 60; i++)
        o += (size_t)snprintf(big + o, sizeof big - o, " <%03d%0*d@host.example>", i, 20, i);
    snprintf(big + o, sizeof big - o, "\n\n");
    CHECK(follow(big, &f, why) == 0);
    CHECK(strlen(f.references) <= POST_REFS_MAX);
    CHECK(strncmp(f.references, "<000", 4) == 0);
    CHECK(strlen(f.references) > 10 && strcmp(f.references + strlen(f.references) - 8, "<last@x>") == 0);
    CHECK(strstr(f.references, "<059") != NULL || strstr(f.references, "<058") != NULL);

    // texts
    char *t = post_new_text(NULL);
    CHECK(t != NULL && strcmp(t, "") == 0);
    free(t);
    t = post_new_text("Ann\nhttp://x\n\n");
    CHECK(t != NULL && strcmp(t, "\n\n-- \nAnn\nhttp://x\n") == 0);
    free(t);

    h = "From: =?UTF-8?Q?Jos=C3=A9?= <j@x.org>\nDate: Mon, 1 Jan 2024 10:00:00 +0000\nNewsgroups: a\n\n";
    t = post_quote_text("Me", h, strlen(h), "line one\n> older\n\nlast\n");
    CHECK(t != NULL);
    CHECK(strcmp(t, "On Mon, 1 Jan 2024 10:00:00 +0000, Jos\xc3\xa9 wrote:\n> line one\n>> older\n>\n> last\n\n\n-- \nMe\n") == 0);
    free(t);
    t = post_quote_text("", h, strlen(h), "x\n");
    CHECK(t != NULL && strcmp(t, "On Mon, 1 Jan 2024 10:00:00 +0000, Jos\xc3\xa9 wrote:\n> x\n\n") == 0);
    free(t);

    printf("test_post: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
