// Host test for web_pages.c: put and get by id, LRU by count and by bytes, oversize, replacing,
// and a history entry dropped by a new visit after Back freeing its page.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "web_pages.h"
#include "web_util.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failed++; } } while (0)

static int put(web_pages *p, int id, size_t n)
{
    char *buf = malloc(n + 1);
    memset(buf, 'x', n);
    buf[n] = '\0';
    int rc = web_pages_put(p, id, "http://h/final", "text/html", "utf-8", buf, n);
    free(buf);
    return rc;
}

static int has(web_pages *p, int id)
{
    return web_pages_get(p, id) != NULL;
}

static void test_basic(void)
{
    web_pages *p = web_pages_new(1000);
    CHECK(!has(p, 1) && !has(p, 0));
    CHECK(web_pages_put(p, 1, "http://h/a", "text/plain", "", "hello", 5) == 0);
    const web_page *pg = web_pages_get(p, 1);
    CHECK(pg != NULL && pg->id == 1 && pg->len == 5 && strcmp(pg->body, "hello") == 0);
    CHECK(strcmp(pg->url, "http://h/a") == 0 && strcmp(pg->type, "text/plain") == 0 && pg->charset[0] == '\0');
    CHECK(web_pages_bytes(p) == 5);
    CHECK(web_pages_put(p, 1, "http://h/a", "text/html", "utf-8", "hi", 2) == 0);   // replaces
    CHECK(web_pages_bytes(p) == 2 && strcmp(web_pages_get(p, 1)->body, "hi") == 0);
    web_pages_free(p);
}

static void test_lru(void)
{
    web_pages *p = web_pages_new(1000);
    for (int i = 1; i <= WEB_PAGES_ENTRIES; i++)
        CHECK(put(p, i, 10) == 0);
    CHECK(has(p, 1));                       // 1 is now the most recent; 2 the oldest
    CHECK(put(p, 100, 10) == 0);            // by count: 2 goes
    CHECK(!has(p, 2) && has(p, 1) && has(p, 3) && has(p, 100));
    web_pages_free(p);

    p = web_pages_new(100);                 // by bytes
    CHECK(put(p, 1, 40) == 0 && put(p, 2, 40) == 0);
    CHECK(has(p, 1));                       // 2 is the oldest
    CHECK(put(p, 3, 40) == 0);
    CHECK(!has(p, 2) && has(p, 1) && has(p, 3) && web_pages_bytes(p) == 80);
    CHECK(put(p, 4, 100) == 0);             // exactly the budget: all others go
    CHECK(!has(p, 1) && !has(p, 3) && has(p, 4) && web_pages_bytes(p) == 100);
    web_pages_free(p);
}

static void test_oversize(void)
{
    web_pages *p = web_pages_new(100);
    CHECK(put(p, 1, 50) == 0 && put(p, 2, 50) == 0);
    errno = 0;
    CHECK(put(p, 3, 101) == -1 && errno == EFBIG);
    CHECK(has(p, 1) && has(p, 2) && !has(p, 3));        // nothing else dropped
    errno = 0;
    CHECK(put(p, 1, 101) == -1 && errno == EFBIG);
    CHECK(!has(p, 1) && has(p, 2) && web_pages_bytes(p) == 50);     // the stale page of id 1 went
    web_pages_free(p);
}

static void test_history_drop(void)
{
    web_pages *p = web_pages_new(1000);
    web_hist h;
    web_hist_init(&h);
    int ids[WEB_HIST_MAX];
    const char *urls[] = { "http://a/", "http://b/", "http://c/" };
    for (int i = 0; i < 3; i++) {
        CHECK(web_hist_visit(&h, urls[i]) == 0);
        int n = web_hist_ids(&h, ids);
        web_pages_retain(p, ids, n);
        CHECK(put(p, web_hist_current(&h)->id, 10) == 0);
    }
    int ida = h.e[0].id, idb = h.e[1].id, idc = h.e[2].id;
    CHECK(ida != idb && idb != idc && ida != idc);
    CHECK(has(p, ida) && has(p, idb) && has(p, idc));
    web_hist_back(&h);
    web_hist_back(&h);
    CHECK(web_hist_visit(&h, "http://d/") == 0);        // drops b and c
    int n = web_hist_ids(&h, ids);
    CHECK(n == 2);
    web_pages_retain(p, ids, n);
    CHECK(has(p, ida) && !has(p, idb) && !has(p, idc) && !has(p, h.e[1].id));
    web_hist_free(&h);
    web_pages_free(p);
}

int main(void)
{
    test_basic();
    test_lru();
    test_oversize();
    test_history_drop();
    if (failed == 0)
        printf("test_web_pages: ok\n");
    return failed != 0;
}
