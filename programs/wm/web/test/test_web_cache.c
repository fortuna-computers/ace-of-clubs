// Host test for web_cache.c: hit and miss, LRU by bytes and by count, oversize, replacing.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "web_cache.h"

static int failed;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); failed++; } } while (0)

static int put(web_cache *c, const char *url, int w, int h, size_t n)
{
    char *buf = malloc(n);
    memset(buf, 'x', n);
    int rc = web_cache_put(c, url, w, h, buf, n);
    free(buf);
    return rc;
}

static int has(web_cache *c, const char *url, int w, int h)
{
    size_t n;
    return web_cache_get(c, url, w, h, &n) != NULL;
}

static void test_hit_miss(void)
{
    web_cache *c = web_cache_new(1000);
    size_t n = 0;
    CHECK(!has(c, "http://a/1.png", 100, 50));
    CHECK(web_cache_put(c, "http://a/1.png", 100, 50, "hello", 5) == 0);
    const char *d = web_cache_get(c, "http://a/1.png", 100, 50, &n);
    CHECK(d != NULL && n == 5 && memcmp(d, "hello", 5) == 0);
    // The same URL for another box is another entry.
    CHECK(!has(c, "http://a/1.png", 200, 50));
    CHECK(!has(c, "http://a/1.png", 100, 60));
    CHECK(put(c, "http://a/1.png", 200, 50, 7) == 0);
    CHECK(has(c, "http://a/1.png", 100, 50) && has(c, "http://a/1.png", 200, 50));
    CHECK(web_cache_bytes(c) == 12);
    web_cache_free(c);
}

static void test_replace(void)
{
    web_cache *c = web_cache_new(1000);
    CHECK(put(c, "u", 1, 1, 100) == 0);
    CHECK(put(c, "u", 1, 1, 30) == 0);
    CHECK(web_cache_bytes(c) == 30);
    web_cache_free(c);
}

static void test_lru_bytes(void)
{
    web_cache *c = web_cache_new(300);
    CHECK(put(c, "a", 1, 1, 100) == 0);
    CHECK(put(c, "b", 1, 1, 100) == 0);
    CHECK(put(c, "c", 1, 1, 100) == 0);
    CHECK(has(c, "a", 1, 1));               // a is now the most recently used; b the oldest
    CHECK(put(c, "d", 1, 1, 100) == 0);
    CHECK(!has(c, "b", 1, 1));
    CHECK(has(c, "a", 1, 1) && has(c, "c", 1, 1) && has(c, "d", 1, 1));
    CHECK(web_cache_bytes(c) == 300);
    // One big entry pushes out several small ones.
    CHECK(put(c, "e", 1, 1, 250) == 0);
    CHECK(web_cache_bytes(c) == 250 && has(c, "e", 1, 1) && !has(c, "a", 1, 1));
    web_cache_free(c);
}

static void test_oversize(void)
{
    web_cache *c = web_cache_new(300);
    CHECK(put(c, "a", 1, 1, 100) == 0);
    errno = 0;
    CHECK(put(c, "big", 1, 1, 301) == -1 && errno == EFBIG);
    CHECK(has(c, "a", 1, 1) && !has(c, "big", 1, 1));     // nothing was dropped for it
    CHECK(put(c, "full", 1, 1, 300) == 0);                // exactly the budget is kept
    CHECK(web_cache_bytes(c) == 300 && !has(c, "a", 1, 1));
    web_cache_free(c);
}

static void test_count(void)
{
    web_cache *c = web_cache_new(1000000);
    char url[32];
    for (int i = 0; i < WEB_CACHE_ENTRIES + 5; i++) {
        snprintf(url, sizeof url, "http://h/%d", i);
        CHECK(put(c, url, 1, 1, 10) == 0);
    }
    CHECK(web_cache_bytes(c) == 10 * WEB_CACHE_ENTRIES);
    CHECK(!has(c, "http://h/0", 1, 1) && !has(c, "http://h/4", 1, 1));
    CHECK(has(c, "http://h/5", 1, 1));
    web_cache_free(c);
}

int main(void)
{
    test_hit_miss();
    test_replace();
    test_lru_bytes();
    test_oversize();
    test_count();
    if (failed == 0)
        printf("test_web_cache: all passed\n");
    return failed != 0;
}
