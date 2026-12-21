// Host test for compose.c: the message builder, address lists, reply and forward text.
#include "compose.h"

#include <ace/tls.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "mime.h"

// mail_conn.c (for mbuf_t) wants TLS; this test never connects
int ace_tls_start(int fd, const ace_tls_opts_t *o, char *err, size_t n)
{
    (void)fd; (void)o; (void)err; (void)n;
    errno = ENOSYS;
    return -1;
}
int ace_tls_info(int fd, ace_tls_info_t *i) { (void)fd; (void)i; errno = EINVAL; return -1; }

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void test_addrs(void)
{
    compose_addr_t a[8];
    int n = compose_parse_addrs("ann@b.com, \"Doe, John\" <john@d.org>; Carl X <carl@e.net> (work), <f@g.h>", a, 8);
    CHECK(n == 4);
    CHECK(strcmp(a[0].addr, "ann@b.com") == 0 && a[0].name[0] == '\0');
    CHECK(strcmp(a[1].name, "Doe, John") == 0 && strcmp(a[1].addr, "john@d.org") == 0);
    CHECK(strcmp(a[2].name, "Carl X") == 0 && strcmp(a[2].addr, "carl@e.net") == 0);
    CHECK(strcmp(a[3].addr, "f@g.h") == 0);
    CHECK(compose_parse_addrs("", a, 8) == 0);
    CHECK(compose_parse_addrs(NULL, a, 8) == 0);
    CHECK(compose_parse_addrs("a@b.c,, d@e.f,", a, 8) == 2);
    CHECK(compose_parse_addrs("nobody", a, 8) == -1 && errno == EINVAL);
    CHECK(compose_parse_addrs("a@b.c, x y@z", a, 8) == -1 && errno == EINVAL);
    CHECK(compose_parse_addrs("a@b.c, d@e.f", a, 1) == -1 && errno == E2BIG);
    CHECK(compose_parse_addrs("\"Q \\\"x\\\"\" <q@r.s>", a, 8) == 1 && strcmp(a[0].name, "Q \"x\"") == 0);
}

static const char *body_of(const mbuf_t *m)
{
    const char *p = strstr(m->p, "\r\n\r\n");
    return p != NULL ? p + 4 : NULL;
}

static void test_ascii(void)
{
    compose_t c = { .from_name = "Me", .from_addr = "me@example.com", .to = "ann@b.com, \"Doe, J\" <j@d.org>",
                    .cc = "carl@e.net", .subject = "Hello", .body = "Line one\nLine two\n", .now = 1500000000 };
    mbuf_t m;
    char err[200] = "";
    CHECK(compose_build(&c, &m, err, sizeof err) == 0);
    CHECK(strstr(m.p, "Date: ") == m.p);
    CHECK(strstr(m.p, "\r\nMessage-ID: <") != NULL && strstr(m.p, "@ace>\r\n") != NULL);
    CHECK(strstr(m.p, "\r\nFrom: Me <me@example.com>\r\n") != NULL);
    CHECK(strstr(m.p, "\r\nTo: ann@b.com,\r\n \"Doe, J\" <j@d.org>\r\n") != NULL);
    CHECK(strstr(m.p, "\r\nCc: carl@e.net\r\n") != NULL);
    CHECK(strstr(m.p, "\r\nSubject: Hello\r\n") != NULL);
    CHECK(strstr(m.p, "\r\nMIME-Version: 1.0\r\n") != NULL);
    CHECK(strstr(m.p, "Content-Transfer-Encoding: 7bit\r\n") != NULL);
    CHECK(strstr(m.p, "In-Reply-To") == NULL);
    CHECK(body_of(&m) != NULL && strcmp(body_of(&m), "Line one\r\nLine two\r\n") == 0);
    // every line ends with CRLF
    bool bare = false;
    for (size_t i = 0; i < m.len; i++)
        if (m.p[i] == '\n' && (i == 0 || m.p[i - 1] != '\r'))
            bare = true;
    CHECK(!bare);
    // the Date round-trips through the header reader
    char d[80];
    CHECK(mime_header_get(m.p, m.len, "Date", d, sizeof d) > 20);
    CHECK(d[3] == ',' && strstr(d, "2017") != NULL);
    mbuf_free(&m);
}

static void test_utf8_and_reply(void)
{
    compose_t c = { .from_name = "José Müller", .from_addr = "jose@example.com", .to = "ann@b.com",
                    .subject = "Café — ação com um assunto bem longo para forçar mais de uma palavra codificada",
                    .body = "Olá, tudo bem?\n", .in_reply_to = "<id1@x.y>", .references = "<id0@x.y> <id1@x.y>",
                    .now = 1500000000 };
    mbuf_t m;
    CHECK(compose_build(&c, &m, NULL, 0) == 0);
    char v[400];
    CHECK(mime_header_get(m.p, m.len, "Subject", v, sizeof v) > 0);
    char dec[400];
    mime_decode_words(v, dec, sizeof dec);
    CHECK(strcmp(dec, c.subject) == 0);
    CHECK(strstr(m.p, "Subject: =?UTF-8?B?") != NULL);
    CHECK(strstr(m.p, "?=\r\n =?UTF-8?B?") != NULL);                // folded between words
    CHECK(mime_header_get(m.p, m.len, "From", v, sizeof v) > 0);
    mime_decode_words(v, dec, sizeof dec);
    CHECK(strcmp(dec, "José Müller <jose@example.com>") == 0);
    CHECK(strstr(m.p, "\r\nIn-Reply-To: <id1@x.y>\r\n") != NULL);
    CHECK(strstr(m.p, "\r\nReferences: <id0@x.y> <id1@x.y>\r\n") != NULL);
    CHECK(strstr(m.p, "Content-Transfer-Encoding: quoted-printable\r\n") != NULL);
    CHECK(strcmp(body_of(&m), "Ol=C3=A1, tudo bem?\r\n") == 0);
    mbuf_free(&m);

    // a reply without a References value uses In-Reply-To alone
    c.references = NULL;
    c.from_name = NULL;
    CHECK(compose_build(&c, &m, NULL, 0) == 0);
    CHECK(strstr(m.p, "\r\nReferences: <id1@x.y>\r\n") != NULL);
    CHECK(strstr(m.p, "\r\nFrom: jose@example.com\r\n") != NULL);
    mbuf_free(&m);

    // header injection through the subject
    c.subject = "a\r\nBcc: x@y.z";
    CHECK(compose_build(&c, &m, NULL, 0) == 0);
    CHECK(strstr(m.p, "\r\nBcc:") == NULL);
    mbuf_free(&m);
}

static void test_qp(void)
{
    // a long line, '=' and trailing blanks
    char body[400];
    memset(body, 'x', 200);
    strcpy(body + 200, "\n a=b  \nshort\t\n");
    compose_t c = { .from_addr = "me@example.com", .to = "ann@b.com", .subject = "s", .body = body, .now = 1500000000 };
    mbuf_t m;
    CHECK(compose_build(&c, &m, NULL, 0) == 0);
    CHECK(strstr(m.p, "Content-Transfer-Encoding: quoted-printable\r\n") != NULL);
    const char *b = body_of(&m);
    // no line over 76 characters
    size_t col = 0;
    bool longline = false;
    for (const char *p = b; *p != '\0'; p++) {
        if (*p == '\n') col = 0; else if (++col > 77) longline = true;
    }
    CHECK(!longline);
    CHECK(strstr(b, " a=3Db=20=20\r\n") != NULL);
    CHECK(strstr(b, "short=09\r\n") != NULL);
    // decode back
    uint8_t dec[512];
    size_t used;
    size_t n = mime_qp_decode(b, strlen(b), dec, sizeof dec, &used);
    dec[n] = '\0';
    char want[400];
    snprintf(want, sizeof want, "%s", body);
    // the decoder keeps CRLF; compare after removing CRs
    char got[512];
    size_t g = 0;
    for (size_t i = 0; i < n; i++)
        if (dec[i] != '\r')
            got[g++] = (char)dec[i];
    got[g] = '\0';
    CHECK(strcmp(got, want) == 0);
    mbuf_free(&m);
}

static void test_attach(void)
{
    char path[] = "/tmp/test_compose_XXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    uint8_t data[1000];
    for (size_t i = 0; i < sizeof data; i++)
        data[i] = (uint8_t)(i * 7);
    CHECK(write(fd, data, sizeof data) == (ssize_t)sizeof data);
    close(fd);
    char renamed[] = "/tmp/relatório.png";
    CHECK(rename(path, renamed) == 0);

    const char *files[] = { renamed };
    compose_t c = { .from_addr = "me@example.com", .to = "ann@b.com", .subject = "s", .body = "see attached\n",
                    .attach = files, .nattach = 1, .now = 1500000000 };
    mbuf_t m;
    char err[200] = "";
    CHECK(compose_build(&c, &m, err, sizeof err) == 0);
    char ct[200];
    CHECK(mime_header_get(m.p, m.len, "Content-Type", ct, sizeof ct) > 0);
    CHECK(strncmp(ct, "multipart/mixed", 15) == 0);
    char bnd[80];
    CHECK(mime_param(ct, "boundary", bnd, sizeof bnd) > 0);
    CHECK(strstr(m.p, "Content-Type: image/png; name*=UTF-8''relat%C3%B3rio.png") != NULL);
    CHECK(strstr(m.p, "Content-Disposition: attachment; filename*=UTF-8''relat%C3%B3rio.png") != NULL);
    char delim[100], endd[100];
    snprintf(delim, sizeof delim, "--%s\r\n", bnd);
    snprintf(endd, sizeof endd, "--%s--\r\n", bnd);
    CHECK(strstr(m.p, endd) != NULL);
    // the part after the second delimiter: skip its headers, decode the base64 until the closing line
    char *p1 = strstr(m.p, delim);
    CHECK(p1 != NULL);
    char *p2 = p1 != NULL ? strstr(p1 + 1, delim) : NULL;
    CHECK(p2 != NULL);
    char *bodyb = p2 != NULL ? strstr(p2, "\r\n\r\n") + 4 : NULL;
    char *endp = strstr(m.p, endd);
    uint8_t back[1100];
    long n = bodyb != NULL ? mime_b64_decode(bodyb, (size_t)(endp - bodyb), back, sizeof back) : -1;
    CHECK(n == (long)sizeof data && memcmp(back, data, sizeof data) == 0);
    // base64 lines are at most 76 columns
    size_t col = 0;
    bool wide = false;
    for (char *p = bodyb; p != NULL && p < endp; p++) {
        if (*p == '\n') col = 0; else if (++col > 77) wide = true;
    }
    CHECK(!wide);
    mbuf_free(&m);

    // a missing file
    const char *missing[] = { "/tmp/no/such/file.bin" };
    c.attach = missing;
    CHECK(compose_build(&c, &m, err, sizeof err) == -1 && errno == ENOENT);
    CHECK(strstr(err, "no/such/file.bin") != NULL);
    unlink(renamed);
}

static void test_errors(void)
{
    mbuf_t m;
    char err[200] = "";
    compose_t c = { .from_addr = "me@example.com", .to = "", .subject = "s", .body = "x" };
    CHECK(compose_build(&c, &m, err, sizeof err) == -1 && errno == EINVAL && strstr(err, "recipient") != NULL);
    c.to = "not an address";
    CHECK(compose_build(&c, &m, err, sizeof err) == -1 && errno == EINVAL && strstr(err, "To") != NULL);
    c.to = "a@b.c";
    c.from_addr = NULL;
    CHECK(compose_build(&c, &m, err, sizeof err) == -1 && errno == EINVAL);
    c.from_addr = "me@example.com";
    c.cc = "a@b.c,\nx";
    CHECK(compose_build(&c, &m, err, sizeof err) == -1 && strstr(err, "Cc") != NULL);
}

static void test_quote(void)
{
    char *q = compose_reply_quote("Wed, 17 Jul 1996", "Ann <ann@b.com>", "Hi\n\n> older\nbye");
    CHECK(q != NULL);
    CHECK(strcmp(q, "On Wed, 17 Jul 1996, Ann <ann@b.com> wrote:\n> Hi\n>\n>> older\n> bye\n") == 0);
    free(q);
    char *f = compose_forward("Ann <ann@b.com>", "Wed, 17 Jul 1996", "Hello", "me@c.org", "Body\n");
    CHECK(f != NULL);
    CHECK(strcmp(f, "---------- Forwarded message ----------\nFrom: Ann <ann@b.com>\nDate: Wed, 17 Jul 1996\n"
                    "Subject: Hello\nTo: me@c.org\n\nBody\n") == 0);
    free(f);
    CHECK(strcmp(compose_mime_type("a/b.c/photo.JPG"), "image/jpeg") == 0);
    CHECK(strcmp(compose_mime_type("/x.d/readme"), "application/octet-stream") == 0);
    CHECK(strcmp(compose_mime_type("x.unknown"), "application/octet-stream") == 0);
}

static void test_parts_and_draft(void)
{
    mbuf_t m;
    char err[200] = "";
    const unsigned char png[] = { 0x89, 'P', 'N', 'G' };
    compose_part_t parts[2] = { { .name = "pic.png", .type = NULL, .data = png, .len = sizeof png },
                                { .name = "x.bin", .type = "application/x-thing", .data = "abc", .len = 3 } };
    compose_t c = { .from_addr = "me@example.com", .to = "a@b.c", .subject = "s", .body = "x", .parts = parts, .nparts = 2 };
    CHECK(compose_build(&c, &m, err, sizeof err) == 0);
    CHECK(strstr(m.p, "multipart/mixed") != NULL);
    CHECK(strstr(m.p, "Content-Type: image/png; name=\"pic.png\"") != NULL);   // guessed from the name
    CHECK(strstr(m.p, "iVBORw==\r\n") != NULL);                                // base64 of the 4 bytes
    CHECK(strstr(m.p, "Content-Type: application/x-thing; name=\"x.bin\"") != NULL);   // given
    CHECK(strstr(m.p, "filename=\"x.bin\"") != NULL && strstr(m.p, "YWJj\r\n") != NULL);
    mbuf_free(&m);

    // files and memory together count toward the cap
    size_t big = 4u * 1024 * 1024;
    char *blk = calloc(1, big);
    compose_part_t two[2] = { { .name = "a", .data = blk, .len = big }, { .name = "b", .data = blk, .len = big } };
    c.parts = two;
    CHECK(compose_build(&c, &m, err, sizeof err) == -1 && errno == EFBIG && strstr(err, "attachment b") != NULL);
    free(blk);
    c.parts = NULL;
    c.nparts = 0;

    // a draft may have no recipient; a message may not
    c.to = "";
    CHECK(compose_build(&c, &m, err, sizeof err) == -1 && errno == EINVAL);
    c.draft = true;
    CHECK(compose_build(&c, &m, err, sizeof err) == 0);
    CHECK(strstr(m.p, "\r\nTo:") == NULL && strstr(m.p, "\r\nMessage-ID: <") != NULL);
    mbuf_free(&m);
    c.to = "bad address";
    CHECK(compose_build(&c, &m, err, sizeof err) == -1 && errno == EINVAL);   // still checked in a draft

    // a given Message-ID is kept, none makes a new one each time
    c.to = "a@b.c";
    c.message_id = "<keep-me@host>";
    CHECK(compose_build(&c, &m, err, sizeof err) == 0);
    CHECK(strstr(m.p, "\r\nMessage-ID: <keep-me@host>\r\n") != NULL);
    mbuf_free(&m);
    c.message_id = NULL;
    mbuf_t m2;
    CHECK(compose_build(&c, &m, err, sizeof err) == 0 && compose_build(&c, &m2, err, sizeof err) == 0);
    const char *i1 = strstr(m.p, "Message-ID: "), *i2 = strstr(m2.p, "Message-ID: ");
    CHECK(i1 != NULL && i2 != NULL && strstr(m.p, "@ace>") != NULL && strncmp(i1, i2, 30) != 0);
    mbuf_free(&m);
    mbuf_free(&m2);
}

static void test_newsgroups(void)
{
    mbuf_t m;
    char err[200] = "";
    compose_t c = { .from_name = "Ann", .from_addr = "ann@example.com", .to = "", .newsgroups = "comp.lang.c,comp.test",
                    .subject = "Hello", .body = "text\n", .references = "<a@x> <b@x>", .in_reply_to = "<b@x>" };
    // a post needs no To; the header comes right after From
    CHECK(compose_build(&c, &m, err, sizeof err) == 0);
    const char *f = strstr(m.p, "\r\nFrom: "), *n = strstr(m.p, "\r\nNewsgroups: comp.lang.c,comp.test\r\n");
    CHECK(f != NULL && n != NULL && n > f && strstr(n + 2, "\r\nSubject: Hello\r\n") != NULL);
    CHECK(strstr(m.p, "\r\nTo:") == NULL && strstr(m.p, "\r\nReferences: <a@x> <b@x>\r\n") != NULL);
    mbuf_free(&m);
    // a line break in the value cannot start another header
    c.newsgroups = "a.b\r\nBcc: x@y.z";
    CHECK(compose_build(&c, &m, err, sizeof err) == 0 && strstr(m.p, "\r\nBcc:") == NULL);
    mbuf_free(&m);
    // empty or NULL newsgroups is a mail message again: it needs a recipient
    c.newsgroups = "";
    CHECK(compose_build(&c, &m, err, sizeof err) == -1 && errno == EINVAL);
    c.newsgroups = NULL;
    CHECK(compose_build(&c, &m, err, sizeof err) == -1 && errno == EINVAL);
    // a bad To is still refused
    c.newsgroups = "a.b";
    c.to = "not an address";
    CHECK(compose_build(&c, &m, err, sizeof err) == -1 && errno == EINVAL);
}

int main(void)
{
    test_addrs();
    test_ascii();
    test_utf8_and_reply();
    test_qp();
    test_attach();
    test_errors();
    test_parts_and_draft();
    test_quote();
    test_newsgroups();
    printf("test_compose: %d passed, %d failed\n", passed, failed);
    return failed != 0;
}
