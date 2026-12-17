// Host test for web_util.c: history, addresses, link resolution, Content-Type, pages.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "web_util.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failed++; } } while (0)

static void test_history(void)
{
    web_hist h;
    web_hist_init(&h);
    CHECK(web_hist_current(&h) == NULL && !web_hist_can_back(&h) && !web_hist_can_forward(&h));
    CHECK(web_hist_back(&h) == NULL && web_hist_forward(&h) == NULL);
    web_hist_set_scroll(&h, 5);                 // no entry: harmless
    CHECK(web_hist_visit(&h, "http://a/") == 0);
    web_hist_set_scroll(&h, 40);
    CHECK(web_hist_visit(&h, "http://b/") == 0);
    web_hist_set_scroll(&h, 90);
    CHECK(web_hist_visit(&h, "http://c/") == 0);
    CHECK(!web_hist_can_forward(&h) && web_hist_can_back(&h));
    const web_hist_entry *e = web_hist_back(&h);
    CHECK(e != NULL && strcmp(e->url, "http://b/") == 0 && e->scroll == 90);
    e = web_hist_back(&h);
    CHECK(e != NULL && strcmp(e->url, "http://a/") == 0 && e->scroll == 40);
    CHECK(web_hist_back(&h) == NULL && !web_hist_can_back(&h));
    e = web_hist_forward(&h);
    CHECK(e != NULL && strcmp(e->url, "http://b/") == 0);
    // A visit from the middle drops the forward entries.
    CHECK(web_hist_visit(&h, "http://d/") == 0);
    CHECK(!web_hist_can_forward(&h) && h.n == 3);
    e = web_hist_back(&h);
    CHECK(strcmp(e->url, "http://b/") == 0);
    web_hist_free(&h);
    CHECK(h.n == 0 && h.cur == -1);

    // Full: the oldest goes.
    for (int i = 0; i < WEB_HIST_MAX + 5; i++) {
        char u[32];
        snprintf(u, sizeof u, "http://h/%d", i);
        CHECK(web_hist_visit(&h, u) == 0);
    }
    CHECK(h.n == WEB_HIST_MAX && h.cur == WEB_HIST_MAX - 1);
    CHECK(strcmp(h.e[0].url, "http://h/5") == 0);
    CHECK(strcmp(web_hist_current(&h)->url, "http://h/54") == 0);
    web_hist_free(&h);
}

static void test_address(void)
{
    char out[128];
    CHECK(web_address("example.org", out, sizeof out) == 0 && strcmp(out, "https://example.org") == 0);
    CHECK(web_address("  http://x.org/a b  ", out, sizeof out) == 0 && strcmp(out, "http://x.org/a b") == 0);
    CHECK(web_address("HTTPS://X.org", out, sizeof out) == 0 && strcmp(out, "HTTPS://X.org") == 0);
    CHECK(web_address("about:blank", out, sizeof out) == 0 && strcmp(out, "about:blank") == 0);
    CHECK(web_address("localhost:8080/x", out, sizeof out) == 0 && strcmp(out, "https://localhost:8080/x") == 0);
    CHECK(web_address("", out, sizeof out) < 0 && errno == EINVAL);
    CHECK(web_address("   ", out, sizeof out) < 0 && errno == EINVAL);
    CHECK(web_address("ftp://x.org", out, sizeof out) < 0 && errno == EPROTONOSUPPORT);
    CHECK(web_address("mailto:a@b.c", out, sizeof out) < 0 && errno == EPROTONOSUPPORT);
    CHECK(web_address("example.org", out, 8) < 0 && errno == ENAMETOOLONG);
}

static void test_resolve(void)
{
    char out[256], frag[64];
    const char *base = "http://h.org:8080/a/b.html?q=1";
    CHECK(web_resolve(base, "c.html", out, sizeof out, frag, sizeof frag) == 0
          && strcmp(out, "http://h.org:8080/a/c.html") == 0 && frag[0] == '\0');
    CHECK(web_resolve(base, "/x#top", out, sizeof out, frag, sizeof frag) == 0
          && strcmp(out, "http://h.org:8080/x") == 0 && strcmp(frag, "top") == 0);
    CHECK(web_resolve(base, "../up", out, sizeof out, frag, sizeof frag) == 0
          && strcmp(out, "http://h.org:8080/up") == 0);
    CHECK(web_resolve(base, "https://o.org/p?x=2#f", out, sizeof out, frag, sizeof frag) == 0
          && strcmp(out, "https://o.org/p?x=2") == 0 && strcmp(frag, "f") == 0);
    CHECK(web_resolve(base, "//cdn.org/s", out, sizeof out, frag, sizeof frag) == 0
          && strcmp(out, "http://cdn.org/s") == 0);
    CHECK(web_resolve(base, "mailto:a@b.c", out, sizeof out, frag, sizeof frag) < 0 && errno == EPROTONOSUPPORT);
    CHECK(web_resolve(base, "ftp://x/y", out, sizeof out, frag, sizeof frag) < 0 && errno == EPROTONOSUPPORT);
    // No page: only absolute links.
    CHECK(web_resolve("about:blank", "rel.html", out, sizeof out, frag, sizeof frag) < 0 && errno == EINVAL);
    CHECK(web_resolve("", "http://o.org/x#y", out, sizeof out, frag, sizeof frag) == 0
          && strcmp(out, "http://o.org/x") == 0 && strcmp(frag, "y") == 0);
    CHECK(web_resolve(base, "c.html", out, 10, frag, sizeof frag) < 0 && errno == ENAMETOOLONG);
}

static void test_content_type(void)
{
    char t[64], c[32];
    web_content_type("text/html; charset=UTF-8", t, sizeof t, c, sizeof c);
    CHECK(strcmp(t, "text/html") == 0 && strcmp(c, "utf-8") == 0);
    web_content_type("Text/Plain", t, sizeof t, c, sizeof c);
    CHECK(strcmp(t, "text/plain") == 0 && c[0] == '\0');
    web_content_type("text/html;charset=\"ISO-8859-1\"; x=y", t, sizeof t, c, sizeof c);
    CHECK(strcmp(t, "text/html") == 0 && strcmp(c, "iso-8859-1") == 0);
    web_content_type("text/html; boundary=x; charset=windows-1252", t, sizeof t, c, sizeof c);
    CHECK(strcmp(c, "windows-1252") == 0);
    web_content_type("", t, sizeof t, c, sizeof c);
    CHECK(t[0] == '\0' && c[0] == '\0');

    CHECK(web_kind_of("text/html", "", 0) == WEB_HTML);
    CHECK(web_kind_of("application/xhtml+xml", "", 0) == WEB_HTML);
    CHECK(web_kind_of("text/plain", "<b>", 3) == WEB_TEXT);
    CHECK(web_kind_of("text/markdown", "", 0) == WEB_MARKDOWN);
    CHECK(web_kind_of("image/png", "", 0) == WEB_OTHER);
    CHECK(web_kind_of("", "  \n<html>", 9) == WEB_HTML);
    CHECK(web_kind_of("", "hello", 5) == WEB_TEXT);
    CHECK(web_kind_of("", "", 0) == WEB_TEXT);
}

static void test_pages(void)
{
    char *p = web_plain_html("a<b>&c", 6);
    CHECK(p != NULL && strcmp(p, "<pre>a&lt;b&gt;&amp;c</pre>") == 0);
    free(p);
    p = web_plain_html("", 0);
    CHECK(p != NULL && strcmp(p, "<pre></pre>") == 0);
    free(p);
    p = web_error_html("http://x/<y>", "Connection refused");
    CHECK(p != NULL && strstr(p, "http://x/&lt;y&gt;") != NULL && strstr(p, "Connection refused") != NULL
          && strstr(p, "<title>") != NULL);
    free(p);
    p = web_notice_html("T&C", "line");
    CHECK(p != NULL && strstr(p, "<h1>T&amp;C</h1>") != NULL);
    free(p);
}

int main(void)
{
    test_history();
    test_address();
    test_resolve();
    test_content_type();
    test_pages();
    if (failed == 0)
        printf("test_web: all passed\n");
    return failed != 0;
}
