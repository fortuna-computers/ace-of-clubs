// Host test of wiki_sections: the outline from the API sections, the page built from the parts
// loaded so far, placeholder links, and a section's answer cleaned like a whole article.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wiki_api.h"
#include "wiki_clean.h"
#include "wiki_sections.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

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

static char *copy(const char *s)
{
    return strdup(s);
}

static wiki_sections *from_fixture(wiki_article *a)
{
    size_t len;
    char err[WIKI_ERR_MAX];
    char *j = fixture("outline.json", &len);
    CHECK(j != NULL && wiki_read_outline(j, len, a, err, sizeof err) == 0);
    free(j);
    return wiki_sections_new(a->sections, a->nsections, "en");
}

static void test_outline(void)
{
    wiki_article a;
    wiki_sections *ws = from_fixture(&a);
    CHECK(ws != NULL);
    // 15 API sections: References and External links are dropped, the two level-3 ones stay in
    // the outline but make no part: lead + 11 level-2 sections.
    CHECK(ws->nparts == 12);
    CHECK(ws->noutline == 13);
    CHECK(ws->part[0].heading == NULL && ws->part[0].index == 0);
    CHECK(strcmp(ws->part[1].heading, "History") == 0 && ws->part[1].index == 1);
    CHECK(strcmp(ws->part[6].heading, "Advertising slogans") == 0 && ws->part[6].index == 6);
    CHECK(strcmp(ws->part[7].heading, "Deep-fried Mars bar") == 0 && ws->part[7].index == 9);   // indexes kept
    CHECK(ws->outline[6].level == 3 && strcmp(ws->outline[6].text, "Former") == 0 && ws->outline[6].part == 6);
    CHECK(wiki_sections_part_of(ws, "Current") == 6 && wiki_sections_part_of(ws, "Sizes") == 2);
    CHECK(wiki_sections_part_of(ws, "References") == -1 && wiki_sections_part_of(ws, "nothing") == -1);
    int first;
    CHECK(wiki_sections_missing(ws, &first) == 12 && first == 0);
    wiki_sections_free(ws);
    wiki_article_free(&a);

    // Portuguese names drop in a Portuguese article only.
    wiki_section pt[] = {
        { 2, (char *)"História", (char *)"Hist", 1 }, { 2, (char *)"Referências", (char *)"Ref", 2 },
        { 3, (char *)"Sub", (char *)"Sub", 3 }, { 2, (char *)"Outro", (char *)"Outro", 4 },
        { 2, (char *)"Template", (char *)"T", 0 },
    };
    ws = wiki_sections_new(pt, 5, "pt");
    CHECK(ws->nparts == 3 && ws->noutline == 2 && strcmp(ws->part[2].heading, "Outro") == 0);
    wiki_sections_free(ws);
    ws = wiki_sections_new(pt, 5, "en");
    CHECK(ws->nparts == 4 && ws->noutline == 4);   // "Sub" belongs to Referências here
    wiki_sections_free(ws);
}

static void test_page(void)
{
    wiki_section s[] = { { 2, (char *)"A & B", (char *)"A_&_B", 1 }, { 2, (char *)"Two", (char *)"Two", 2 } };
    wiki_sections *ws = wiki_sections_new(s, 2, "en");
    size_t len;
    char *h = wiki_sections_html(ws, &len);
    CHECK(h != NULL && len == strlen(h));
    CHECK(strstr(h, "<h2 id=\"A_&amp;_B\">A &amp; B</h2>") != NULL);
    CHECK(strstr(h, "<a href=\"#wiki-load-1\">Load section</a>") != NULL);
    CHECK(strstr(h, "<a href=\"#wiki-load-2\">Load section</a>") != NULL);
    CHECK(strstr(h, "LEAD") == NULL);
    free(h);

    CHECK(wiki_sections_set(ws, 0, copy("<p>LEAD</p>"), 11) == 0);
    h = wiki_sections_html(ws, &len);
    CHECK(strncmp(h, "<p>LEAD</p>\n<h2", 15) == 0 && strstr(h, "#wiki-load-0") == NULL);
    free(h);
    CHECK(wiki_sections_set(ws, 2, copy("<h2 id=\"Two\">Two</h2><p>body</p>"), 32) == 0);
    h = wiki_sections_html(ws, &len);
    CHECK(strstr(h, "#wiki-load-1") != NULL && strstr(h, "#wiki-load-2") == NULL && strstr(h, "<p>body</p>") != NULL);
    free(h);
    int first;
    CHECK(wiki_sections_missing(ws, &first) == 1 && first == 1);
    CHECK(wiki_sections_bytes(ws) == 11 + 32);
    CHECK(wiki_sections_set(ws, 1, copy("<h2 id=\"A_&amp;_B\">A</h2>"), 26) == 0);
    CHECK(wiki_sections_missing(ws, &first) == 0 && first == -1);
    h = wiki_sections_html(ws, &len);
    CHECK(strstr(h, "Load section") == NULL);
    free(h);
    CHECK(wiki_sections_set(ws, 3, NULL, 0) == -1 && wiki_sections_set(ws, -1, NULL, 0) == -1);
    wiki_sections_free(ws);
}

static void test_links(void)
{
    CHECK(wiki_sections_link("#wiki-load-3") == 3);
    CHECK(wiki_sections_link("#wiki-load-12") == 12);
    CHECK(wiki_sections_link("#wiki-load-") == -1);
    CHECK(wiki_sections_link("#wiki-load-x") == -1);
    CHECK(wiki_sections_link("#History") == -1);
    CHECK(wiki_sections_link("/wiki/Mars") == -1);
    CHECK(wiki_sections_link(NULL) == -1);
}

static void test_section_answer(void)
{
    size_t len;
    char *j = fixture("section.json", &len);
    wiki_article a;
    char err[WIKI_ERR_MAX];
    CHECK(j != NULL && wiki_read_parse(j, len, &a, err, sizeof err) == 0);
    size_t clen;
    char *clean = wiki_clean(a.html, a.html_len, "en", &clen);
    CHECK(clean != NULL && clen < a.html_len && clen == strlen(clean));
    CHECK(strstr(clean, "mw-editsection") == NULL && strstr(clean, "<h2 id=\"Sizes\">") != NULL);
    free(clean);
    wiki_article_free(&a);
    free(j);
}

int main(void)
{
    test_outline();
    test_page();
    test_links();
    test_section_answer();
    if (fails == 0)
        printf("test_wiki_sections: ok\n");
    return fails != 0;
}
