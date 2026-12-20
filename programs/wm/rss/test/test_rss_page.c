// Host test for rss_page.c (17.14b): the item page's HTML, and that the view's HTML builder
// takes it.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rss_page.h"
#include "view_internal.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static rss_item item(void)
{
    rss_item it = { .key = "k", .title = "Title", .link = "", .author = "", .date_raw = "", .date = 0,
                    .html = "<p>Body</p>", .image = "", .truncated = false };
    return it;
}

static char *page(const rss_item *it, size_t *n)
{
    rss_doc d = { .title = "Feed", .link = "", .description = "", .charset = "UTF-8", .error = "",
                  .nitems = 1, .items = (rss_item *)it };
    char *h = rss_page_html(&d, 0, n);
    CHECK(h != NULL);
    return h;
}

// The page goes through the view's HTML parser without error.
static void through_view(const char *h, size_t n)
{
    ui_view_model m;
    memset(&m, 0, sizeof m);
    CHECK(ui__view_parse_html(&m, h, n, "UTF-8", NULL) == 0);
    CHECK(m.nblocks >= 3);
    ui__view_free(&m);
}

int main(void)
{
    setenv("TZ", "UTC", 1);
    tzset();
    size_t n;
    rss_item it = item();

    char *h = page(&it, &n);
    CHECK(strcmp(h, "<h1>Title</h1><hr><p>Body</p>") == 0);
    CHECK(n == strlen(h));
    through_view(h, n);
    free(h);

    it.link = "http://x.org/a?b=1&c=\"2\"";
    it.author = "A <b> & Co";
    it.title = "T <i> & more";
    it.date = 1766153100;   // 2025-12-19 14:05 UTC
    h = page(&it, &n);
    CHECK(strstr(h, "<h1><a href=\"http://x.org/a?b=1&amp;c=&quot;2&quot;\">T &lt;i&gt; &amp; more</a></h1>") == h);
    CHECK(strstr(h, "<p><i>2025-12-19 14:05 - A &lt;b&gt; &amp; Co</i></p>") != NULL);
    through_view(h, n);
    free(h);

    it = item();
    it.date_raw = "yesterday";
    h = page(&it, &n);
    CHECK(strstr(h, "<p><i>yesterday</i></p>") != NULL);
    free(h);

    it = item();
    it.author = "Ann";
    h = page(&it, &n);
    CHECK(strstr(h, "<p><i>Ann</i></p>") != NULL);
    free(h);

    it = item();
    it.title = "";
    it.truncated = true;
    h = page(&it, &n);
    CHECK(strstr(h, "(no title)") != NULL);
    CHECK(strstr(h, "(cut: the item was longer than 64 KB)") != NULL);
    through_view(h, n);
    free(h);

    // The lead image: only when the body has no <img (any case).
    it = item();
    it.image = "http://x.org/p.jpg?a=1&b=2";
    h = page(&it, &n);
    CHECK(strcmp(h, "<h1>Title</h1><hr><p><img src=\"http://x.org/p.jpg?a=1&amp;b=2\" alt=\"\"></p><p>Body</p>") == 0);
    through_view(h, n);
    free(h);
    it.html = "<p>x <IMG SRC=\"a.png\"></p>";
    h = page(&it, &n);
    CHECK(strstr(h, "p.jpg") == NULL);
    free(h);
    it.html = "<p>an <image> word, <b>bold</b></p>";   // "<im" prefixes that are not <img
    it.html = "<p>a <i>x</i> <b>y</b></p>";
    h = page(&it, &n);
    CHECK(strstr(h, "p.jpg") != NULL);
    free(h);

    rss_doc d = { .nitems = 1, .items = &it };
    errno = 0;
    CHECK(rss_page_html(&d, 1, NULL) == NULL && errno == EINVAL);
    CHECK(rss_page_html(&d, -1, NULL) == NULL && errno == EINVAL);

    if (failures == 0)
        printf("test_rss_page: ok\n");
    return failures != 0;
}
