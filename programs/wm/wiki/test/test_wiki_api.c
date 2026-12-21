// Host test of wiki_api: URL builders, answer readers (fixtures in data/, real API answers
// trimmed), and the link classifier.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "wiki_api.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

// The fixture next to this file: __FILE__ is the path the compiler was given.
static char *fixture(const char *name, size_t *len)
{
    char path[512];
    snprintf(path, sizeof path, "%s", __FILE__);
    char *slash = strrchr(path, '/');
    snprintf(slash != NULL ? slash + 1 : path, sizeof path - (size_t)(slash != NULL ? slash + 1 - path : 0),
             "data/%s", name);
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
    char u[WIKI_URL_MAX];
    CHECK(wiki_url_parse(u, sizeof u, "en", "São Paulo & co?/x") == 0);
    CHECK(strstr(u, "page=S%C3%A3o_Paulo_%26_co%3F%2Fx&prop=") != NULL);
    CHECK(strncmp(u, "https://en.wikipedia.org/w/api.php?format=json&formatversion=2&action=parse", 74) == 0);
    CHECK(strstr(u, "redirects=1") != NULL);
    CHECK(wiki_url_suggest(u, sizeof u, "pt", "Brasi lia") == 0);
    CHECK(strstr(u, "pt.wikipedia.org") != NULL);
    CHECK(strstr(u, "action=opensearch&search=Brasi_lia&limit=10&namespace=0") != NULL);
    CHECK(wiki_url_page(u, sizeof u, "en", "Mars (chocolate)") == 0);
    CHECK(strcmp(u, "https://en.wikipedia.org/wiki/Mars_%28chocolate%29") == 0);
    CHECK(wiki_url_parse(u, sizeof u, "en", "") == -1);
    CHECK(wiki_url_parse(u, sizeof u, "", "x") == -1);
    CHECK(wiki_url_parse(u, sizeof u, "e/n", "x") == -1);
    CHECK(wiki_url_parse(u, 40, "en", "Mars") == -1);          // does not fit
    CHECK(wiki_url_suggest(u, 120, "en", "a long text that will not fit in the buffer at all, no") == -1);
}

static void test_parse(void)
{
    size_t len;
    char *j = fixture("parse.json", &len);
    wiki_article a;
    char err[WIKI_ERR_MAX];
    CHECK(j != NULL && wiki_read_parse(j, len, &a, err, sizeof err) == 0);
    CHECK(strcmp(a.title, "Mars bar") == 0);
    CHECK(strcmp(a.display, "Mars bar") == 0);           // the <span>s are gone
    CHECK(a.html_len > 1000 && strncmp(a.html, "<div class=\"mw-content-ltr", 26) == 0);
    CHECK(a.nlangs == 3 && strcmp(a.langs[0].lang, "de") == 0);
    CHECK(strcmp(a.langs[0].title, "Mars (Schokoriegel)") == 0);
    CHECK(wiki_article_lang(&a, "cs") != NULL && wiki_article_lang(&a, "pt") == NULL);
    CHECK(a.nsections == 3 && a.sections[0].level == 2 && a.sections[0].index == 1);
    CHECK(strcmp(a.sections[0].line, "History") == 0 && strcmp(a.sections[0].anchor, "History") == 0);
    wiki_article_free(&a);
    CHECK(a.title == NULL && a.nlangs == 0);
    free(j);

    const char *nolang = "{\"parse\":{\"title\":\"X\",\"text\":\"<p>hi</p>\"}}";
    CHECK(wiki_read_parse(nolang, strlen(nolang), &a, err, sizeof err) == 0);
    CHECK(a.nlangs == 0 && a.nsections == 0 && strcmp(a.display, "X") == 0);
    wiki_article_free(&a);

    j = fixture("missing.json", &len);
    CHECK(wiki_read_parse(j, len, &a, err, sizeof err) == -2);
    CHECK(strcmp(err, "missingtitle") == 0);
    free(j);

    const char *notext = "{\"parse\":{\"title\":\"X\"}}";
    CHECK(wiki_read_parse(notext, strlen(notext), &a, err, sizeof err) == -1);
    CHECK(strstr(err, "parse.text") != NULL);
    const char *noparse = "{\"batchcomplete\":true}";
    CHECK(wiki_read_parse(noparse, strlen(noparse), &a, err, sizeof err) == -1);
    CHECK(strstr(err, "parse") != NULL);
    CHECK(wiki_read_parse("{\"parse\":", 9, &a, err, sizeof err) == -1);
    CHECK(strstr(err, "not JSON") != NULL);
    CHECK(strstr(err, "byte ") != NULL && strstr(err, " of 9)") != NULL);   // a body cut short says where it stopped
}

// cJSON's allocator, failing after `allowed` allocations (errno as malloc sets it).
static int allowed;
static void *flaky_malloc(size_t n)
{
    if (allowed-- <= 0) {
        errno = ENOMEM;
        return NULL;
    }
    return malloc(n);
}

static void test_parse_no_memory(void)
{
    cJSON_Hooks h = { flaky_malloc, free };
    cJSON_InitHooks(&h);
    const char *j = "{\"parse\":{\"title\":\"X\",\"text\":\"<p>x</p>\"}}";
    wiki_article a;
    char err[WIKI_ERR_MAX];
    allowed = 2;
    CHECK(wiki_read_parse(j, strlen(j), &a, err, sizeof err) == -3);
    CHECK(strstr(err, "out of memory") != NULL);
    cJSON_InitHooks(NULL);
    CHECK(wiki_read_parse(j, strlen(j), &a, err, sizeof err) == 0);
    wiki_article_free(&a);
}

static void test_suggest(void)
{
    size_t len;
    char *j = fixture("suggest.json", &len);
    char **v;
    int n;
    char err[WIKI_ERR_MAX];
    CHECK(wiki_read_suggest(j, len, &v, &n, err, sizeof err) == 0);
    CHECK(n == 10 && strcmp(v[0], "Brazil") == 0 && strcmp(v[2], "Brasília") == 0);
    wiki_free_strings(v, n);
    free(j);
    const char *empty = "[\"zz\",[],[],[]]";
    CHECK(wiki_read_suggest(empty, strlen(empty), &v, &n, err, sizeof err) == 0 && n == 0);
    wiki_free_strings(v, n);
    CHECK(wiki_read_suggest("{}", 2, &v, &n, err, sizeof err) == -1);
    CHECK(strstr(err, "titles") != NULL);
    CHECK(wiki_read_suggest("[", 1, &v, &n, err, sizeof err) == -1);
}

static wiki_link_kind classify(const char *href, char *t, char *a)
{
    return wiki_classify_link(href, t, WIKI_TITLE_MAX, a, WIKI_TITLE_MAX);
}

static void test_links(void)
{
    char t[WIKI_TITLE_MAX], a[WIKI_TITLE_MAX];
    CHECK(classify("#History", t, a) == WIKI_LINK_ANCHOR && strcmp(a, "History") == 0 && t[0] == '\0');
    CHECK(classify("#Caf%C3%A9", t, a) == WIKI_LINK_ANCHOR && strcmp(a, "Café") == 0);
    CHECK(classify("/wiki/Mars_bar", t, a) == WIKI_LINK_ARTICLE && strcmp(t, "Mars bar") == 0 && a[0] == '\0');
    CHECK(classify("./Mars_bar#History", t, a) == WIKI_LINK_ARTICLE && strcmp(t, "Mars bar") == 0
          && strcmp(a, "History") == 0);
    CHECK(classify("/wiki/S%C3%A3o_Paulo", t, a) == WIKI_LINK_ARTICLE && strcmp(t, "São Paulo") == 0);
    CHECK(classify("/wiki/Star_Wars:_A_New_Hope", t, a) == WIKI_LINK_ARTICLE);    // not a namespace
    CHECK(classify("/wiki/File:Mars.jpg", t, a) == WIKI_LINK_EXTERNAL && t[0] == '\0');
    CHECK(classify("./File:Mars.jpg", t, a) == WIKI_LINK_EXTERNAL && t[0] == '\0' && a[0] == '\0');
    CHECK(classify("./Ficheiro:Mars.jpg", t, a) == WIKI_LINK_EXTERNAL);
    CHECK(classify("/wiki/Image:Mars.jpg", t, a) == WIKI_LINK_EXTERNAL);
    CHECK(classify("/wiki/Category:Chocolate", t, a) == WIKI_LINK_SKIP);
    CHECK(classify("/wiki/Categoria:Chocolate", t, a) == WIKI_LINK_SKIP);
    CHECK(classify("/wiki/Special:Random", t, a) == WIKI_LINK_SKIP);
    CHECK(classify("/wiki/Predefini%C3%A7%C3%A3o:X", t, a) == WIKI_LINK_SKIP);
    CHECK(classify("/wiki/Help:Contents", t, a) == WIKI_LINK_SKIP);
    CHECK(classify("/wiki/Talk:Mars", t, a) == WIKI_LINK_SKIP);
    CHECK(classify("/w/index.php?title=Nope&action=edit&redlink=1", t, a) == WIKI_LINK_SKIP);
    CHECK(classify("/wiki/", t, a) == WIKI_LINK_SKIP);
    CHECK(classify("https://example.com/x", t, a) == WIKI_LINK_EXTERNAL);
    CHECK(classify("https://pt.wikipedia.org/wiki/Marte", t, a) == WIKI_LINK_EXTERNAL);
    CHECK(classify("//upload.wikimedia.org/x.png", t, a) == WIKI_LINK_EXTERNAL);
    CHECK(classify("mailto:a@b.c", t, a) == WIKI_LINK_EXTERNAL);
}

static void test_search_random(void)
{
    char u[WIKI_URL_MAX], err[WIKI_ERR_MAX];
    CHECK(wiki_url_search(u, sizeof u, "pt", "S\xc3\xa3o Paulo") == 0);
    CHECK(strstr(u, "pt.wikipedia.org") != NULL);
    CHECK(strstr(u, "list=search&srlimit=20&srprop=snippet&srsearch=S%C3%A3o_Paulo") != NULL);
    CHECK(wiki_url_search(u, sizeof u, "en", "") == -1);
    CHECK(wiki_url_random(u, sizeof u, "en") == 0);
    CHECK(strstr(u, "list=random&rnnamespace=0&rnlimit=1") != NULL);
    CHECK(wiki_url_random(u, 30, "en") == -1);
    CHECK(wiki_url_random(u, sizeof u, "") == -1);

    const char *hits = "{\"query\":{\"search\":[{\"ns\":0,\"title\":\"Mars (planet)\","
                       "\"snippet\":\"the <span class=\\\"searchmatch\\\">red</span> &amp; dusty\"},"
                       "{\"title\":\"R&D <x>\",\"snippet\":\"s\"}]}}";
    char *html;
    size_t hl;
    int n;
    CHECK(wiki_read_search(hits, strlen(hits), "a<b", &html, &hl, &n, err, sizeof err) == 0);
    CHECK(n == 2 && hl == strlen(html));
    CHECK(strstr(html, "<h1>Search: a&lt;b</h1>") == html);
    CHECK(strstr(html, "<a href=\"/wiki/Mars_%28planet%29\">Mars (planet)</a><br>the <span class=\"searchmatch\">red</span> &amp; dusty</p>") != NULL);
    CHECK(strstr(html, ">R&amp;D &lt;x&gt;</a>") != NULL);
    free(html);

    const char *none = "{\"query\":{\"search\":[]}}";
    CHECK(wiki_read_search(none, strlen(none), "zzz", &html, &hl, &n, err, sizeof err) == 0);
    CHECK(n == 0 && strstr(html, "No results.") != NULL);
    free(html);
    const char *bad = "{\"query\":{}}";
    CHECK(wiki_read_search(bad, strlen(bad), "x", &html, &hl, &n, err, sizeof err) == -1 && html == NULL);
    CHECK(strstr(err, "query.search") != NULL);
    CHECK(wiki_read_search("{", 1, "x", &html, &hl, &n, err, sizeof err) == -1);
    const char *apierr = "{\"error\":{\"code\":\"badquery\"}}";
    CHECK(wiki_read_search(apierr, strlen(apierr), "x", &html, &hl, &n, err, sizeof err) == -1);
    CHECK(strcmp(err, "badquery") == 0);

    char t[64];
    const char *rnd = "{\"query\":{\"random\":[{\"id\":1,\"ns\":0,\"title\":\"Mars bar\"}]}}";
    CHECK(wiki_read_random(rnd, strlen(rnd), t, sizeof t, err, sizeof err) == 0 && strcmp(t, "Mars bar") == 0);
    CHECK(wiki_read_random(rnd, strlen(rnd), t, 4, err, sizeof err) == -1);
    const char *rnone = "{\"query\":{\"random\":[]}}";
    CHECK(wiki_read_random(rnone, strlen(rnone), t, sizeof t, err, sizeof err) == -1);
    CHECK(strstr(err, "query.random") != NULL);
    CHECK(wiki_read_random("[", 1, t, sizeof t, err, sizeof err) == -1);
}

static void test_outline(void)
{
    char url[WIKI_URL_MAX];
    CHECK(wiki_url_outline(url, sizeof url, "en", "Mars bar") == 0);
    CHECK(strstr(url, "action=parse&page=Mars_bar") != NULL && strstr(url, "prop=sections%7Clanglinks%7Cdisplaytitle") != NULL);
    CHECK(strstr(url, "prop=text") == NULL && strstr(url, "redirects=1") != NULL);
    CHECK(wiki_url_section(url, sizeof url, "pt", "Mars bar", 12) == 0);
    CHECK(strstr(url, "pt.wikipedia.org") != NULL && strstr(url, "&section=12&prop=text") != NULL);
    CHECK(strstr(url, "disableeditsection=1") != NULL);
    CHECK(wiki_url_section(url, sizeof url, "en", "Mars bar", -1) == -1);

    size_t len;
    char *j = fixture("outline.json", &len);
    wiki_article a;
    char err[WIKI_ERR_MAX];
    CHECK(j != NULL && wiki_read_outline(j, len, &a, err, sizeof err) == 0);
    CHECK(strcmp(a.title, "Mars bar") == 0 && a.html_len == 0 && a.html[0] == '\0');
    CHECK(a.nsections == 15 && a.sections[0].index == 1 && a.sections[6].level == 3);
    CHECK(wiki_article_lang(&a, "de") != NULL);
    wiki_article_free(&a);
    CHECK(wiki_read_parse(j, len, &a, err, sizeof err) == -1);   // a whole-article answer needs the text
    free(j);

    j = fixture("section.json", &len);
    CHECK(j != NULL && wiki_read_parse(j, len, &a, err, sizeof err) == 0);
    CHECK(strstr(a.html, "<h2 id=\"Sizes\">") != NULL && a.nsections == 0);
    wiki_article_free(&a);
    free(j);
}

int main(void)
{
    test_outline();
    test_search_random();
    test_urls();
    test_parse();
    test_parse_no_memory();
    test_suggest();
    test_links();
    if (fails == 0)
        printf("test_wiki_api: ok\n");
    return fails != 0;
}
