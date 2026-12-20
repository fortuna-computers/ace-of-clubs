// Host test of news_api: URL builders, the JSON readers (fixtures in fixtures/), links.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "news_api.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

// The fixture next to this file: __FILE__ is the path the compiler was given.
static char *fixture(const char *name, size_t *len)
{
    char path[512];
    snprintf(path, sizeof path, "%s", __FILE__);
    char *slash = strrchr(path, '/');
    snprintf(slash != NULL ? slash + 1 : path, sizeof path - (size_t)(slash != NULL ? slash + 1 - path : 0),
             "fixtures/%s", name);
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        printf("FAIL: can't open %s\n", path);
        fails++;
        return NULL;
    }
    char *buf = malloc(1 << 20);
    *len = fread(buf, 1, (1 << 20) - 1, f);
    buf[*len] = '\0';
    fclose(f);
    return buf;
}

static void test_urls(void)
{
    char *u = news_url_list(NULL, "k1", "world", NULL, 1);
    CHECK(u != NULL && strcmp(u, "https://content.guardianapis.com/search?api-key=k1&format=json"
                                 "&page-size=30&page=1&order-by=newest&show-fields=trailText&section=world") == 0);
    free(u);
    u = news_url_list("http://127.0.0.1:5302", "test", NULL, NULL, 2);
    CHECK(u != NULL && strncmp(u, "http://127.0.0.1:5302/search?api-key=test&", 42) == 0);
    CHECK(u != NULL && strstr(u, "&page=2&") != NULL && strstr(u, "section=") == NULL && strstr(u, "&q=") == NULL);
    free(u);
    u = news_url_list(NULL, "k", NULL, "rock & roll/é", 3);
    CHECK(u != NULL && strstr(u, "&page=3&") != NULL);
    CHECK(u != NULL && strcmp(strstr(u, "&q="), "&q=rock%20%26%20roll%2F%C3%A9") == 0);
    free(u);
    u = news_url_list(NULL, "k", NULL, NULL, 0);
    CHECK(u != NULL && strstr(u, "&page=1&") != NULL);   // pages count from 1
    free(u);
    CHECK(news_url_list(NULL, "k", "world", "q", 1) == NULL);
    CHECK(news_url_list(NULL, NULL, NULL, NULL, 1) == NULL);

    u = news_url_article(NULL, "k1", "world/2026/dec/19/x y");
    CHECK(u != NULL && strcmp(u, "https://content.guardianapis.com/world/2026/dec/19/x%20y?api-key=k1"
                                 "&format=json&show-fields=headline,standfirst,byline,main,body") == 0);
    free(u);
    CHECK(news_url_article(NULL, "k", "") == NULL);
}

static void test_sections(void)
{
    CHECK(news_section_count == 17);
    CHECK(strcmp(news_sections[0].name, "Latest") == 0 && news_sections[0].id == NULL);
    CHECK(strcmp(news_sections[1].id, "world") == 0);
    for (int i = 1; i < news_section_count; i++)
        CHECK(news_sections[i].name != NULL && news_sections[i].id != NULL);
}

static void test_list(void)
{
    size_t len;
    char *j = fixture("list.json", &len);
    news_list l;
    char err[100] = "";
    CHECK(news_parse_list(j, len, &l, err, sizeof err) == 0);
    CHECK(l.n == 3 && l.page == 1 && l.pages == 412);
    CHECK(strcmp(l.v[0].id, "world/2026/dec/19/ceasefire-talks-resume") == 0);
    CHECK(strcmp(l.v[0].title, "Ceasefire talks resume \xe2\x80\x93 as it happened") == 0);
    CHECK(strcmp(l.v[0].url, "https://www.theguardian.com/world/2026/dec/19/ceasefire-talks-resume") == 0);
    CHECK(strcmp(l.v[0].trail, "Delegates return to the table after a <strong>week</strong> of silence.") == 0);
    CHECK(l.v[0].date == 1797674400);   // 2026-12-19T10:00:00Z
    CHECK(l.v[1].date == 1797671730);   // 09:15:30
    CHECK(strcmp(l.v[1].trail, "Markets &amp; analysts expected a cut.") == 0);
    // No fields: empty strings; a bad date: 0.
    CHECK(l.v[2].trail != NULL && l.v[2].trail[0] == '\0' && l.v[2].date == 0);
    news_list_free(&l);
    CHECK(l.v == NULL && l.n == 0);
    free(j);

    j = fixture("error.json", &len);
    CHECK(news_parse_list(j, len, &l, err, sizeof err) == -1);
    CHECK(strcmp(err, "API error: Unknown parameter: foo") == 0 && l.n == 0 && l.v == NULL);
    free(j);
    j = fixture("unauthorized.json", &len);
    CHECK(news_parse_list(j, len, &l, err, sizeof err) == -1);
    CHECK(strcmp(err, "API error: Unauthorized") == 0);
    free(j);

    const char *nores = "{\"response\":{\"status\":\"ok\"}}";
    CHECK(news_parse_list(nores, strlen(nores), &l, err, sizeof err) == -1 && strcmp(err, "no results field") == 0);
    const char *empty = "{\"response\":{\"status\":\"ok\",\"results\":[]}}";
    CHECK(news_parse_list(empty, strlen(empty), &l, err, sizeof err) == 0 && l.n == 0 && l.page == 1);
    news_list_free(&l);

    j = fixture("list.json", &len);
    CHECK(news_parse_list(j, len / 2, &l, err, sizeof err) == -1);
    CHECK(strncmp(err, "bad JSON at byte ", 17) == 0);
    CHECK(news_parse_list("", 0, &l, err, sizeof err) == -1 && strncmp(err, "bad JSON", 8) == 0);
    CHECK(news_parse_list("{", 1, &l, NULL, 0) == -1);   // no err buffer is fine
    free(j);
}

static void test_article(void)
{
    size_t len;
    char *j = fixture("article.json", &len);
    news_article a;
    char err[100] = "";
    CHECK(news_parse_article(j, len, &a, err, sizeof err) == 0);
    CHECK(strcmp(a.id, "world/2026/dec/19/ceasefire-talks-resume") == 0);
    CHECK(strcmp(a.url, "https://www.theguardian.com/world/2026/dec/19/ceasefire-talks-resume") == 0);
    CHECK(strcmp(a.headline, "Ceasefire talks resume after a week") == 0);
    CHECK(strcmp(a.standfirst, "<p>Delegates return to the table.</p>") == 0);
    CHECK(strcmp(a.byline, "Ana Silva and Tom Reed") == 0);
    CHECK(strstr(a.body, "<a href=\"https://www.theguardian.com/world/2026/dec/18/other\">link</a>") != NULL);
    CHECK(strstr(a.body, "<p>Second paragraph.</p>") != NULL);
    CHECK(strstr(a.main, "<img src=\"https://media.guim.co.uk/x/500.jpg\"") != NULL);
    CHECK(a.date == 1797674400);
    news_article_free(&a);
    CHECK(a.body == NULL);
    free(j);

    // No fields: empty strings, the headline falls back to webTitle.
    j = fixture("article_bare.json", &len);
    CHECK(news_parse_article(j, len, &a, err, sizeof err) == 0);
    CHECK(strcmp(a.headline, "Only a title") == 0);
    CHECK(a.standfirst[0] == '\0' && a.byline[0] == '\0' && a.main[0] == '\0' && a.body[0] == '\0');
    CHECK(a.date == 1767323045);   // 2026-01-02T03:04:05Z
    news_article_free(&a);
    free(j);

    j = fixture("error.json", &len);
    CHECK(news_parse_article(j, len, &a, err, sizeof err) == -1 && strncmp(err, "API error: ", 11) == 0);
    free(j);
    const char *nocont = "{\"response\":{\"status\":\"ok\"}}";
    CHECK(news_parse_article(nocont, strlen(nocont), &a, err, sizeof err) == -1 && strcmp(err, "no content field") == 0);
    CHECK(news_parse_article("[1,", 3, &a, err, sizeof err) == -1 && strncmp(err, "bad JSON at byte ", 17) == 0);
}

static void check_id(const char *url, const char *want)
{
    char *id = news_id_from_url(url);
    if (want == NULL ? id != NULL : (id == NULL || strcmp(id, want) != 0)) {
        printf("FAIL news_id_from_url(%s) = %s\n", url, id != NULL ? id : "(null)");
        fails++;
    }
    free(id);
}

static void test_id(void)
{
    check_id("https://www.theguardian.com/world/2026/dec/19/x", "world/2026/dec/19/x");
    check_id("http://www.theguardian.com/world/2026/dec/19/x", "world/2026/dec/19/x");
    check_id("https://theguardian.com/world/x", "world/x");
    check_id("https://www.theguardian.com/world/x?page=2#top", "world/x");
    check_id("https://www.theguardian.com/world/x/", "world/x");
    check_id("HTTPS://WWW.THEGUARDIAN.COM/world/x", "world/x");
    check_id("https://www.theguardian.com", NULL);
    check_id("https://www.theguardian.com/", NULL);
    check_id("https://www.theguardian.com/?x=1", NULL);
    check_id("https://example.com/world/x", NULL);
    check_id("https://www.theguardian.com.evil.org/world/x", NULL);
    check_id("https://evil.org/www.theguardian.com/x", NULL);
    check_id("ftp://www.theguardian.com/world/x", NULL);
    check_id("/world/x", NULL);
    check_id("", NULL);
    CHECK(news_id_from_url(NULL) == NULL);
}

int main(void)
{
    test_urls();
    test_sections();
    test_list();
    test_article();
    test_id();
    printf("test_news_api: %s\n", fails == 0 ? "ok" : "FAILED");
    return fails != 0;
}
