// Host test for sdk/gemini: URLs, header, gemtext and the known-hosts store.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "gemini_known.h"
#include "gemini_resp.h"
#include "gemini_text.h"
#include "gemini_url.h"

static int failed, passed;
#define CHECK(c) do { if (c) passed++; else { failed++; printf("FAIL line %d: %s\n", __LINE__, #c); } } while (0)
#define STREQ(a, b) do { const char *a_ = (a), *b_ = (b); if (strcmp(a_, b_) == 0) passed++; else { failed++; printf("FAIL line %d: \"%s\" != \"%s\"\n", __LINE__, a_, b_); } } while (0)

static const char *perr(const char *s)
{
    gemini_url_t u;
    const char *err = "";
    if (gemini_url_parse(s, &u, &err) == 0)
        return "";
    return err;
}

static const char *fmt(const gemini_url_t *u)
{
    static char buf[2300];
    gemini_url_format(u, buf, sizeof buf);
    return buf;
}

static const char *res(const char *base, const char *ref)
{
    static char out[2300];
    gemini_url_t u;
    if (gemini_url_parse(base, &u, NULL) != 0)
        return "BAD BASE";
    if (gemini_url_resolve(&u, ref, out, sizeof out) != 0)
        return "FAILED";
    return out;
}

static void test_url(void)
{
    gemini_url_t u;
    CHECK(gemini_url_parse("gemini://example.org", &u, NULL) == 0);
    STREQ(u.host, "example.org");
    CHECK(u.port == 1965);
    STREQ(u.path, "/");
    STREQ(u.query, "");
    STREQ(fmt(&u), "gemini://example.org/");

    CHECK(gemini_url_parse("gemini://example.org:1965/a/b?x=1%202", &u, NULL) == 0);
    STREQ(u.path, "/a/b");
    STREQ(u.query, "x=1%202");
    STREQ(fmt(&u), "gemini://example.org/a/b?x=1%202");

    CHECK(gemini_url_parse("GEMINI://EXAMPLE.Org:1966/x#frag", &u, NULL) == 0);
    STREQ(u.host, "example.org");
    CHECK(u.port == 1966);
    STREQ(u.path, "/x");
    STREQ(fmt(&u), "gemini://example.org:1966/x");

    CHECK(gemini_url_parse("gemini://h?q", &u, NULL) == 0);
    STREQ(u.path, "/");
    STREQ(u.query, "q");

    STREQ(perr("gemini://user@host/"), "userinfo not supported");
    STREQ(perr("http://host/"), "not a gemini URL");
    STREQ(perr("host/"), "not a gemini URL");
    STREQ(perr("gemini://[::1]/"), "IPv6 not supported");
    STREQ(perr("gemini:///x"), "no host");
    STREQ(perr("gemini://:70/"), "no host");
    STREQ(perr("gemini://h:0/"), "bad port");
    STREQ(perr("gemini://h:99999/"), "bad port");
    STREQ(perr("gemini://h:x/"), "bad port");
    STREQ(perr("gemini://h:/"), "bad port");

    char longp[1100] = "gemini://h/";
    memset(longp + 11, 'a', 1030);
    longp[11 + 1030] = '\0';
    STREQ(perr(longp), "URL too long");

    char buf[8];
    CHECK(gemini_url_format(&u, buf, sizeof buf) > sizeof buf);
    STREQ(buf, "gemini:");
}

static void test_scheme(void)
{
    char b[16];
    STREQ(gemini_url_scheme("HTTPS://x", b, sizeof b), "https");
    CHECK(gemini_url_scheme("/a:b", b, sizeof b) == NULL);
    CHECK(gemini_url_scheme("a/b:c", b, sizeof b) == NULL);
    CHECK(gemini_url_scheme("g", b, sizeof b) == NULL);
    STREQ(gemini_url_scheme("mailto:a@b", b, sizeof b), "mailto");
    CHECK(gemini_url_scheme("verylongscheme:x", b, 5) == NULL);
}

static void test_resolve(void)
{
    const char *base = "gemini://a/b/c/d;p?q";
    // RFC 3986 5.4.1 normal examples
    STREQ(res(base, "g:h"), "g:h");
    STREQ(res(base, "g"), "gemini://a/b/c/g");
    STREQ(res(base, "./g"), "gemini://a/b/c/g");
    STREQ(res(base, "g/"), "gemini://a/b/c/g/");
    STREQ(res(base, "/g"), "gemini://a/g");
    STREQ(res(base, "//g"), "gemini://g/");
    STREQ(res(base, "?y"), "gemini://a/b/c/d;p?y");
    STREQ(res(base, "g?y"), "gemini://a/b/c/g?y");
    STREQ(res(base, "#s"), "gemini://a/b/c/d;p?q");
    STREQ(res(base, "g#s"), "gemini://a/b/c/g");
    STREQ(res(base, "g?y#s"), "gemini://a/b/c/g?y");
    STREQ(res(base, ";x"), "gemini://a/b/c/;x");
    STREQ(res(base, "g;x"), "gemini://a/b/c/g;x");
    STREQ(res(base, "g;x?y#s"), "gemini://a/b/c/g;x?y");
    STREQ(res(base, ""), "gemini://a/b/c/d;p?q");
    STREQ(res(base, "."), "gemini://a/b/c/");
    STREQ(res(base, "./"), "gemini://a/b/c/");
    STREQ(res(base, ".."), "gemini://a/b/");
    STREQ(res(base, "../"), "gemini://a/b/");
    STREQ(res(base, "../g"), "gemini://a/b/g");
    STREQ(res(base, "../.."), "gemini://a/");
    STREQ(res(base, "../../"), "gemini://a/");
    STREQ(res(base, "../../g"), "gemini://a/g");
    // above the root
    STREQ(res(base, "../../../g"), "gemini://a/g");
    STREQ(res(base, "../../../../g"), "gemini://a/g");
    STREQ(res(base, "/./g"), "gemini://a/g");
    STREQ(res(base, "g/./h/../i"), "gemini://a/b/c/g/i");
    // other forms
    STREQ(res(base, "//h:1966/x"), "gemini://h:1966/x");
    STREQ(res(base, "https://x.org/a#f"), "https://x.org/a");
    STREQ(res(base, "gemini://H/a/../b"), "gemini://h/b");
    STREQ(res(base, "gemini://h:1965"), "gemini://h/");
    STREQ(res("gemini://a", "x"), "gemini://a/x");
    STREQ(res("gemini://a/", "x y"), "gemini://a/x y");

    gemini_url_t u;
    char tiny[10];
    gemini_url_parse("gemini://a/b", &u, NULL);
    CHECK(gemini_url_resolve(&u, "c", tiny, sizeof tiny) == -1);
    CHECK(gemini_url_resolve(&u, "https://example.org/long", tiny, sizeof tiny) == -1);
}

static const char *enc(const char *s)
{
    static char out[64];
    gemini_query_encode(s, out, sizeof out);
    return out;
}

static void test_encode(void)
{
    STREQ(enc("a b"), "a%20b");
    STREQ(enc("a?b&c=d"), "a%3Fb%26c%3Dd");
    STREQ(enc("caf\xc3\xa9"), "caf%C3%A9");
    STREQ(enc("AZaz09-._~"), "AZaz09-._~");
    STREQ(enc(""), "");
    char s[6];
    gemini_query_encode("ab cd", s, sizeof s);   // "ab%20" needs 5 + NUL
    STREQ(s, "ab%20");
    gemini_query_encode("abc d", s, sizeof s);   // the escape does not fit: cut before it
    STREQ(s, "abc");
}

static int hdr(const char *line, int *status, char *meta, size_t size)
{
    return gemini_header_parse(line, strlen(line), status, meta, size);
}

static void test_header(void)
{
    int st = 0;
    char meta[1100];
    CHECK(hdr("20 text/gemini", &st, meta, sizeof meta) == 0 && st == 20);
    STREQ(meta, "text/gemini");
    CHECK(hdr("20", &st, meta, sizeof meta) == 0 && st == 20);
    STREQ(meta, "");
    CHECK(hdr("20 ", &st, meta, sizeof meta) == 0);
    STREQ(meta, "");
    CHECK(hdr("51 Not found", &st, meta, sizeof meta) == 0 && st == 51);
    STREQ(meta, "Not found");
    CHECK(hdr("20\ttext/gemini", &st, meta, sizeof meta) == -1);
    CHECK(hdr("2", &st, meta, sizeof meta) == -1);
    CHECK(hdr("", &st, meta, sizeof meta) == -1);
    CHECK(hdr("200 x", &st, meta, sizeof meta) == -1);
    CHECK(hdr("09 x", &st, meta, sizeof meta) == -1);
    CHECK(hdr("70 x", &st, meta, sizeof meta) == -1);
    CHECK(hdr("ab x", &st, meta, sizeof meta) == -1);
    CHECK(hdr("10 x", &st, meta, sizeof meta) == 0 && st == 10);
    CHECK(hdr("69 x", &st, meta, sizeof meta) == 0 && st == 69);

    char line[1100];
    memcpy(line, "20 ", 3);
    memset(line + 3, 'm', 1024);
    line[3 + 1024] = '\0';
    CHECK(hdr(line, &st, meta, sizeof meta) == 0);
    CHECK(strlen(meta) == 1024);
    line[3 + 1024] = 'm';
    line[3 + 1025] = '\0';
    CHECK(hdr(line, &st, meta, sizeof meta) == -1);
    CHECK(hdr("20 abcdef", &st, meta, 5) == -1);   // the caller's buffer is too small

    STREQ(gemini_status_text(20), "Success");
    STREQ(gemini_status_text(51), "Not found");
    STREQ(gemini_status_text(11), "Sensitive input");
    STREQ(gemini_status_text(62), "Certificate not valid");
    STREQ(gemini_status_text(25), "Success");
    STREQ(gemini_status_text(45), "Temporary failure");
    STREQ(gemini_status_text(57), "Permanent failure");
    STREQ(gemini_status_text(33), "Redirect");
}

static void mime(const char *meta, const char *want_type, const char *want_charset)
{
    char t[64], c[32];
    gemini_mime(meta, t, sizeof t, c, sizeof c);
    STREQ(t, want_type);
    STREQ(c, want_charset);
}

static void test_mime(void)
{
    mime("text/gemini; charset=ISO-8859-1", "text/gemini", "iso-8859-1");
    mime("TEXT/Plain;Charset=\"utf-8\"", "text/plain", "utf-8");
    mime("text/gemini; lang=en", "text/gemini", "utf-8");
    mime("", "text/gemini", "utf-8");
    mime("text/gemini; lang=en; charset=latin1", "text/gemini", "latin1");
    mime("image/png", "image/png", "utf-8");
    mime("  text/plain ", "text/plain", "utf-8");
    mime("; charset=koi8-r", "text/gemini", "koi8-r");
}

// The whole body as "KIND:text|url" tokens, one per line.
static const char *kind_name[] = { "T", "L", "H1", "H2", "H3", "I", "Q", "PS", "P", "PE" };

static const char *scan(const char *body)
{
    static char out[2048];
    out[0] = '\0';
    gt_state st = { 0 };
    const char *p = body, *end = body + strlen(body);
    gt_line l;
    while (gemini_text_next(&st, &p, end, &l)) {
        char one[300];
        if (l.kind == GT_LINK)
            snprintf(one, sizeof one, "%s:%.*s|%.*s\n", kind_name[l.kind], (int)l.text_len, l.text, (int)l.url_len, l.url);
        else
            snprintf(one, sizeof one, "%s:%.*s\n", kind_name[l.kind], (int)l.text_len, l.text);
        strcat(out, one);
    }
    return out;
}

static void test_text(void)
{
    STREQ(scan(""), "");
    STREQ(scan("plain\n"), "T:plain\n");
    STREQ(scan("plain"), "T:plain\n");
    STREQ(scan("a\r\nb\n"), "T:a\nT:b\n");
    STREQ(scan("\n\n"), "T:\nT:\n");
    STREQ(scan("# One\n##  Two\n### Three\n"), "H1:One\nH2:Two\nH3:Three\n");
    STREQ(scan("#####x\n"), "H3:##x\n");
    STREQ(scan("#\n"), "H1:\n");
    STREQ(scan("* item\n*nospace\n"), "I:item\nT:*nospace\n");
    STREQ(scan("> quote\n>tight\n"), "Q:quote\nQ:tight\n");
    STREQ(scan("=> gemini://a/b the link\n"), "L:the link|gemini://a/b\n");
    STREQ(scan("=>/x\n"), "L:|/x\n");
    STREQ(scan("=>\t/x\t\tlabel here  \n"), "L:label here  |/x\n");
    STREQ(scan("=> \n=>\n"), "T:=> \nT:=>\n");
    STREQ(scan("=> /only\n"), "L:|/only\n");
    STREQ(scan("```alt text\n# not a heading\n=> /x no\n```\nafter\n"),
          "PS:alt text\nP:# not a heading\nP:=> /x no\nPE:\nT:after\n");
    STREQ(scan("```\nline\n"), "PS:\nP:line\n");   // unclosed: ends with the body
    STREQ(scan("```\n```\n"), "PS:\nPE:\n");
    STREQ(scan("```\n```alt\n"), "PS:\nPE:\n");   // text after a closing fence is dropped
    STREQ(scan("x\r\n=> /a b\r\n"), "T:x\nL:b|/a\n");
}

static void test_known(void)
{
    uint8_t a[32], b[32];
    memset(a, 0xaa, 32);
    memset(b, 0x0b, 32);
    gemini_known_list l = { 0 };
    CHECK(gemini_known_check(&l, "h:1965", a, 100) == GK_NEW);
    CHECK(gemini_known_set(&l, "h:1965", a, 1000) == 0);
    CHECK(gemini_known_check(&l, "h:1965", a, 100) == GK_KNOWN);
    CHECK(gemini_known_check(&l, "h:1965", b, 999) == GK_CHANGED);
    CHECK(gemini_known_check(&l, "h:1965", b, 1001) == GK_EXPIRED_REPLACED);
    CHECK(gemini_known_check(&l, "h:1966", b, 100) == GK_NEW);

    CHECK(gemini_known_set(&l, "h:1965", b, 2000) == 0);   // replaced in place
    CHECK(l.n == 1);
    CHECK(gemini_known_check(&l, "h:1965", b, 100) == GK_KNOWN);
    CHECK(l.v[0].not_after == 2000);
    for (int i = 0; i < 40; i++) {                          // grows past its first capacity
        char hp[32];
        snprintf(hp, sizeof hp, "host%d:1965", i);
        CHECK(gemini_known_set(&l, hp, a, i) == 0);
    }
    CHECK(l.n == 41);
    char longhp[300];
    memset(longhp, 'x', sizeof longhp - 1);
    longhp[sizeof longhp - 1] = '\0';
    CHECK(gemini_known_set(&l, longhp, a, 0) == -1);

    char path[] = "/tmp/gemknownXXXXXX";
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    close(fd);
    CHECK(gemini_known_save(&l, path) == 0);
    gemini_known_list m = { 0 };
    CHECK(gemini_known_load(&m, path) == 0);
    CHECK(m.n == 41);
    CHECK(gemini_known_check(&m, "h:1965", b, 100) == GK_KNOWN);
    CHECK(gemini_known_check(&m, "host7:1965", a, 100) == GK_KNOWN);
    CHECK(m.v[0].not_after == 2000);
    gemini_known_free(&m);
    gemini_known_free(&l);
    CHECK(l.v == NULL && l.n == 0);

    // good, bad and blank lines
    FILE *f = fopen(path, "w");
    char hex[65];
    for (int i = 0; i < 32; i++)
        sprintf(hex + 2 * i, "%02x", 0xaa);
    fprintf(f, "good:1965\t%s\t500\n", hex);
    fprintf(f, "\n   \n");
    fprintf(f, "nocolon\t%s\t5\n", hex);
    fprintf(f, "short:1965\tabcd\t5\n");
    fprintf(f, "nonhex:1965\t%.62szz\t5\n", hex);
    fprintf(f, "nodate:1965\t%s\n", hex);
    fprintf(f, "baddate:1965\t%s\tx1\n", hex);
    fprintf(f, "crlf:1965\t%s\t7\r\n", hex);
    fprintf(f, "last:1965\t%s\t9", hex);
    fclose(f);
    fflush(stdout);
    fprintf(stderr, "(five 'bad line' messages expected next)\n");
    CHECK(gemini_known_load(&m, path) == 0);
    CHECK(m.n == 3);
    CHECK(gemini_known_check(&m, "good:1965", a, 0) == GK_KNOWN);
    CHECK(gemini_known_check(&m, "crlf:1965", a, 0) == GK_KNOWN);
    CHECK(gemini_known_check(&m, "last:1965", a, 0) == GK_KNOWN);
    gemini_known_free(&m);
    unlink(path);

    CHECK(gemini_known_load(&m, path) == 0 && m.n == 0);   // a missing file is empty
    gemini_known_free(&m);
    CHECK(gemini_known_save(&m, "/nonexistent-dir/x") == -1);
}

int main(void)
{
    test_url();
    test_scheme();
    test_resolve();
    test_encode();
    test_header();
    test_mime();
    test_text();
    test_known();
    printf("%d passed, %d failed\n", passed, failed);
    return failed != 0;
}
