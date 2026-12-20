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

    // The Date column (18.13.2), in a zone 3 h ahead of UTC (POSIX "UTC-3").
    setenv("TZ", "XXX-3", 1);
    tzset();
    char out[32];
    const time_t now = 1766232000;   // 2025-12-20 12:00 UTC = 15:00 local
    rss_date_text(now - 3600, "", now, out, sizeof out);
    CHECK(strcmp(out, "14:00") == 0);
    rss_date_text(now - 86400, "", now, out, sizeof out);               // yesterday
    CHECK(strcmp(out, "Dec 19 15:00") == 0);
    rss_date_text(now - 365 * 86400, "", now, out, sizeof out);         // a year ago
    CHECK(strcmp(out, "2024-12-20 15:00") == 0);
    rss_date_text(1766188800 + 1, "", 1766188800 + 3600, out, sizeof out);   // 2025-12-20 00:00:01 UTC
    CHECK(strcmp(out, "03:00") == 0);
    // Midnight local: 21:00 UTC the day before is already the new day here.
    rss_date_text(1766264400 - 1, "", 1766264400 - 30, out, sizeof out);     // 20 Dec 23:59:59 local, now 23:59:30
    CHECK(strcmp(out, "23:59") == 0);
    rss_date_text(1766264400 - 1, "", 1766264400 + 60, out, sizeof out);     // a minute later: yesterday
    CHECK(strcmp(out, "Dec 20 23:59") == 0);
    rss_date_text(1766264400 + 1, "", 1766264400 + 60, out, sizeof out);     // 21 Dec 00:00:01 local
    CHECK(strcmp(out, "00:00") == 0);
    rss_date_text(0, "Sat, 20 Dec", now, out, sizeof out);              // not understood: the raw text
    CHECK(strcmp(out, "Sat, 20 Dec") == 0);

    // The Today feed (18.13.1), same zone and clock: 2025-12-20 15:00 local.
    {
        rss_item a[3] = { item(), item(), item() }, b[3] = { item(), item(), item() };
        a[0].date = now - 3600;          // today
        a[1].date = now - 86400;         // yesterday
        a[2].date = 0;                   // no date
        b[0].date = now - 100;           // today, newer than a[0]
        b[1].date = 1766178000 + 60;     // 00:01 local today
        b[2].date = 1766178000 - 60;     // 23:59 local yesterday
        rss_doc da = { .nitems = 3, .items = a }, db = { .nitems = 3, .items = b };
        const rss_doc *docs[3] = { &da, NULL, &db };
        rss_today_ref r[8];
        CHECK(rss_today_items(docs, 3, now, r, 8) == 3);
        CHECK(r[0].feed == 2 && r[0].item == 0);
        CHECK(r[1].feed == 0 && r[1].item == 0);
        CHECK(r[2].feed == 2 && r[2].item == 1);
        CHECK(rss_today_items(docs, 3, now, r, 2) == 2);   // cut at max
        CHECK(rss_today_items(docs, 3, now + 86400, r, 8) == 0);
        CHECK(rss_today_items(docs, 0, now, r, 8) == 0);
    }

    if (failures == 0)
        printf("test_rss_page: ok\n");
    return failures != 0;
}
