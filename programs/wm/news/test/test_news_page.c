// Host test for news_page.c (17.16b): the article page's HTML, and that the view's HTML
// builder takes it.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "news_page.h"
#include "view_internal.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static news_article art(void)
{
    news_article a = { .id = "world/x", .url = "https://www.theguardian.com/world/x", .headline = "Head",
                       .standfirst = "<p>Stand</p>", .byline = "By Me", .body = "<p>Body</p>", .date = 0 };
    return a;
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
    size_t n = 0;
    news_article a = art();

    // No date: the line holds the byline only.
    char *h = news_page_html(&a, &n);
    CHECK(h != NULL && n == strlen(h));
    CHECK(strcmp(h, "<h1>Head</h1><p>Stand</p><p><i>By Me</i></p><hr><p>Body</p>"
                    "<hr><p><a href=\"https://www.theguardian.com/world/x\">Read on theguardian.com</a></p>") == 0);
    through_view(h, n);
    free(h);

    // Date and byline, with escaping in the headline, byline and URL.
    a.headline = "A <b> & \"q\"";
    a.byline = "X & <Y>";
    a.url = "http://x.org/a?b=1&c=2";
    a.date = 1766153100;   // 2025-12-19 14:05 UTC
    h = news_page_html(&a, &n);
    CHECK(strstr(h, "<h1>A &lt;b&gt; &amp; &quot;q&quot;</h1>") == h);
    CHECK(strstr(h, "<p><i>X &amp; &lt;Y&gt;, 2025-12-19 14:05</i></p>") != NULL);
    CHECK(strstr(h, "<a href=\"http://x.org/a?b=1&amp;c=2\">") != NULL);
    through_view(h, n);
    free(h);

    // No headline: a placeholder; no byline: the date alone; no URL: no link.
    a = art();
    a.headline = "";
    a.byline = "";
    a.date = 1766153100;
    a.url = "";
    h = news_page_html(&a, NULL);
    CHECK(strstr(h, "<h1>(no title)</h1>") == h);
    CHECK(strstr(h, "<p><i>2025-12-19 14:05</i></p>") != NULL);
    CHECK(strstr(h, "Read on") == NULL);
    free(h);

    // No date and no byline: no line at all.
    a.date = 0;
    h = news_page_html(&a, NULL);
    CHECK(strstr(h, "<i>") == NULL);
    free(h);

    // The main picture goes between the rule and the body.
    a.main = "<figure><img src=\"http://x/a.jpg\"></figure>";
    h = news_page_html(&a, &n);
    CHECK(strstr(h, "<hr><figure><img src=\"http://x/a.jpg\"></figure><p>Body</p>") != NULL);
    through_view(h, n);
    free(h);

    errno = 0;
    CHECK(news_page_html(NULL, NULL) == NULL && errno == EINVAL);

    if (failures == 0)
        printf("test_news_page: ok\n");
    return failures != 0;
}
