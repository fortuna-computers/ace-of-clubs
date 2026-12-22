// Host test for article.c.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "article.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static char *text_of(const char *raw, size_t *natt)
{
    return article_text(raw, strlen(raw), natt);
}

int main(void)
{
    size_t natt, hl;
    char *t;

    // split
    const char *s = "A: 1\r\nB: 2\r\n\r\nbody\r\n";
    const char *body = article_split(s, strlen(s), &hl);
    CHECK(hl == 12 && strcmp(body, "body\r\n") == 0);
    s = "A: 1\n\nbody";
    body = article_split(s, strlen(s), &hl);
    CHECK(hl == 5 && strcmp(body, "body") == 0);
    s = "A: 1\n";
    body = article_split(s, strlen(s), &hl);
    CHECK(hl == 5 && *body == '\0');

    // plain 8bit UTF-8
    t = text_of("Subject: x\r\n\r\nh\xc3\xa9llo\r\nworld\r\n", &natt);
    CHECK(t != NULL && strcmp(t, "h\xc3\xa9llo\r\nworld\r\n") == 0 && natt == 0);
    free(t);

    // no charset and not UTF-8: Latin-1
    t = text_of("Subject: x\n\ncaf\xe9\n", NULL);
    CHECK(t != NULL && strcmp(t, "caf\xc3\xa9\n") == 0);
    free(t);

    // Latin-1 with charset, and quoted-printable
    t = text_of("Content-Type: text/plain; charset=iso-8859-1\nContent-Transfer-Encoding: quoted-printable\n\n"
                "caf=E9 =\nok\n", NULL);
    CHECK(t != NULL && strcmp(t, "caf\xc3\xa9 ok\n") == 0);
    free(t);

    // base64
    t = text_of("Content-Type: text/plain; charset=utf-8\nContent-Transfer-Encoding: base64\n\naGVsbG8K\n", NULL);
    CHECK(t != NULL && strcmp(t, "hello\n") == 0);
    free(t);

    // multipart/mixed: text and an image
    t = text_of("Content-Type: multipart/mixed; boundary=\"XX\"\n\n"
                "preamble\n--XX\nContent-Type: text/plain\n\nthe text\n"
                "--XX\nContent-Type: image/png\nContent-Transfer-Encoding: base64\n\niVBORw0K\n--XX--\nepilogue\n", &natt);
    CHECK(t != NULL && strcmp(t, "the text") == 0 && natt == 1);
    free(t);

    // multipart/alternative picks text/plain; the html is not an attachment
    t = text_of("Content-Type: multipart/alternative; boundary=ALT\n\n"
                "--ALT\nContent-Type: text/html\n\n<b>hi</b>\n--ALT\nContent-Type: text/plain\n\nhi\n--ALT--\n", &natt);
    CHECK(t != NULL && strcmp(t, "hi") == 0 && natt == 0);
    free(t);

    // nested: mixed(alternative(plain, html), attachment)
    t = text_of("Content-Type: multipart/mixed; boundary=M\n\n"
                "--M\nContent-Type: multipart/alternative; boundary=A\n\n"
                "--A\nContent-Type: text/plain\n\nplain\n--A\nContent-Type: text/html\n\n<p>x\n--A--\n"
                "--M\nContent-Type: text/plain\nContent-Disposition: attachment; filename=a.txt\n\nfile\n--M--\n", &natt);
    CHECK(t != NULL && strcmp(t, "plain") == 0 && natt == 1);
    free(t);

    // no boundary: the body as it is
    t = text_of("Content-Type: multipart/mixed\n\nraw\n", NULL);
    CHECK(t != NULL && strcmp(t, "raw\n") == 0);
    free(t);

    // yEnc and uuencode blocks
    t = text_of("Subject: x\n\nbefore\n=ybegin line=128 size=3 name=a.bin\n=ypart begin=1\nabc\n=yend size=3\nafter\n", NULL);
    CHECK(t != NULL && strcmp(t, "before\n[binary data not shown]\nafter\n") == 0);
    free(t);
    t = text_of("Subject: x\n\nbefore\nbegin 644 a.bin\nM1234\n`\nend\nafter\n", NULL);
    CHECK(t != NULL && strcmp(t, "before\n[binary data not shown]\nafter\n") == 0);
    free(t);
    t = text_of("Subject: x\n\nthe word begin 644 is fine\n=ybegin never ends\nxx\n", NULL);
    CHECK(t != NULL && strcmp(t, "the word begin 644 is fine\n[binary data not shown]\n") == 0);
    free(t);

    // empty article
    t = text_of("", &natt);
    CHECK(t != NULL && t[0] == '\0' && natt == 0);
    free(t);

    // render: header block, escaping, quotes
    const char *raw = "From: =?UTF-8?Q?Jos=C3=A9?= <j@x.org>\r\nDate: Mon, 1 Jan 2024 10:00:00 +0000\r\n"
                      "Newsgroups: a.b,c.d\r\nSubject: =?UTF-8?B?UmU6IFthXSAxLg==?=\r\nMessage-ID: <1@x>\r\n\r\n"
                      "    * hello_world\r\n1. item\r\n\r\n> quoted *one*\r\n> two\r\n> > deeper\r\nback\r\n";
    t = article_render(raw, strlen(raw));
    CHECK(t != NULL);
    CHECK(strstr(t, "**From:** Jos\xc3\xa9 \\<j\\@x\\.org\\>\\\n") != NULL);
    CHECK(strstr(t, "**Newsgroups:** a\\.b\\,c\\.d\\\n") != NULL);
    CHECK(strstr(t, "**Subject:** Re\\: \\[a\\] 1\\.\n\n---\n") != NULL);
    CHECK(strstr(t, "Message") == NULL);
    CHECK(strstr(t, "\n---\n") != NULL);
    CHECK(strstr(t, "\\* hello\\_world\\\n1\\. item\n\n") != NULL);
    CHECK(strstr(t, "> quoted \\*one\\*\\\n> two\n\n>> deeper\n\nback\n") != NULL);
    free(t);

    // attachments note, singular and plural
    raw = "Content-Type: multipart/mixed; boundary=B\n\n--B\n\nt\n--B\nContent-Type: image/png\n\nx\n--B--\n";
    t = article_render(raw, strlen(raw));
    CHECK(t != NULL && strstr(t, "\\[1 attachment not shown\\]\n\n---\n") != NULL);
    free(t);

    // a long article is cut with a note
    size_t big = ARTICLE_TEXT_MAX + 1000;
    char *huge = malloc(big + 16);
    memcpy(huge, "Subject: x\n\n", 12);
    memset(huge + 12, 'a', big);
    huge[12 + big] = '\0';
    t = article_render(huge, 12 + big);
    CHECK(t != NULL && strstr(t, "the rest is not shown") != NULL && strlen(t) < big);
    free(t);
    free(huge);

    printf("test_article: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
