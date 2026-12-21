// Host test for rss_images.c (17.14e): the queue, the 40-request cap, the cache and its LRU,
// address resolution and the page reset.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "rss_images.h"

static int failures;
#define CHECK(c) do { if (!(c)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); failures++; } } while (0)

static const char *why;
static const void *fvb;
static size_t fn;

static ri_result req(rss_images *ri, int idx, const char *base, const char *src)
{
    why = "";
    return rss_images_request(ri, idx, base, src, 400, 480, &fvb, &fn, &why);
}

// Fetch the running request as if it worked, with n bytes of picture.
static void finish(rss_images *ri, size_t n)
{
    char *p = malloc(n);
    memset(p, 'x', n);
    int index = rss_images_running(ri)->index;
    rss_images_done(ri, true);
    rss_images_converted(ri, index, p, n);
    free(p);
}

static void test_queue(void)
{
    rss_images *ri = rss_images_new();
    ri_req r;
    CHECK(req(ri, 1, "http://h.org/a/b.html", "p.png") == RI_QUEUED);
    CHECK(req(ri, 2, "http://h.org/a/b.html", "/q.png") == RI_QUEUED);
    CHECK(req(ri, 3, "http://h.org/a/b.html", "https://c.org/r.jpg") == RI_QUEUED);
    int done, total;
    CHECK(rss_images_progress(ri, &done, &total) && done == 0 && total == 3);
    CHECK(rss_images_next(ri, &r) && r.index == 1 && strcmp(r.url, "http://h.org/a/p.png") == 0);
    CHECK(r.max_w == 400 && r.max_h == 480);
    CHECK(rss_images_running(ri) != NULL);
    CHECK(!rss_images_next(ri, &r));   // one at a time
    finish(ri, 100);
    CHECK(rss_images_running(ri) == NULL);
    CHECK(rss_images_next(ri, &r) && r.index == 2 && strcmp(r.url, "http://h.org/q.png") == 0);
    rss_images_done(ri, false);   // failed: not cached
    CHECK(rss_images_next(ri, &r) && r.index == 3 && strcmp(r.url, "https://c.org/r.jpg") == 0);
    finish(ri, 100);
    CHECK(!rss_images_next(ri, &r));
    CHECK(rss_images_progress(ri, &done, &total) && done == 3 && total == 3);
    CHECK(rss_images_cache_bytes(ri) == 200);
    rss_images_free(ri);
}

static void test_hit_and_reset(void)
{
    rss_images *ri = rss_images_new();
    ri_req r;
    CHECK(req(ri, 1, "", "http://h.org/a.png") == RI_QUEUED);
    CHECK(rss_images_next(ri, &r));
    finish(ri, 50);
    CHECK(req(ri, 2, "", "http://h.org/a.png") == RI_HIT && fn == 50 && fvb != NULL);
    // Another box is another picture.
    CHECK(rss_images_request(ri, 3, "", "http://h.org/a.png", 200, 100, &fvb, &fn, &why) == RI_QUEUED);
    // A page change drops the queue and the request in flight; the cache stays.
    CHECK(rss_images_next(ri, &r));
    rss_images_reset(ri);
    CHECK(rss_images_running(ri) == NULL && !rss_images_next(ri, &r));
    int done, total;
    CHECK(!rss_images_progress(ri, &done, &total));
    CHECK(req(ri, 4, "", "http://h.org/a.png") == RI_HIT);
    rss_images_free(ri);
}

static void test_converting(void)
{
    rss_images *ri = rss_images_new();
    ri_req r;
    char px[10] = "0123456789";
    CHECK(req(ri, 1, "", "http://h.org/a.png") == RI_QUEUED && rss_images_next(ri, &r));
    rss_images_done(ri, true);
    CHECK(rss_images_running(ri) == NULL);   // the next download may start
    CHECK(rss_images_cache_bytes(ri) == 0);
    rss_images_converted(ri, 1, px, sizeof px);
    CHECK(req(ri, 2, "", "http://h.org/a.png") == RI_HIT && fn == sizeof px);
    // A failed conversion stores nothing.
    CHECK(req(ri, 3, "", "http://h.org/b.png") == RI_QUEUED && rss_images_next(ri, &r));
    rss_images_done(ri, true);
    rss_images_converted(ri, 3, NULL, 0);
    CHECK(req(ri, 4, "", "http://h.org/b.png") == RI_QUEUED);
    // An unknown index is ignored; a reset forgets conversions in flight.
    rss_images_converted(ri, 77, px, sizeof px);
    CHECK(rss_images_next(ri, &r) && r.index == 4);
    rss_images_done(ri, true);
    rss_images_reset(ri);
    rss_images_converted(ri, 4, px, sizeof px);
    CHECK(req(ri, 5, "", "http://h.org/b.png") == RI_QUEUED);
    rss_images_free(ri);
}

static void test_fail(void)
{
    rss_images *ri = rss_images_new();
    CHECK(req(ri, 1, "http://h.org/", "ftp://h.org/a.png") == RI_FAIL && why[0] != '\0');
    CHECK(req(ri, 2, "http://h.org/", "gopher://h.org/a.png") == RI_FAIL);
    CHECK(req(ri, 3, "http://h.org/", "data:image/png;base64,AAAA") == RI_FAIL);
    CHECK(req(ri, 4, "", "rel.png") == RI_FAIL);   // nothing to resolve against
    CHECK(req(ri, 5, "http://h.org/", "rel.png") == RI_QUEUED);
    rss_images_free(ri);
}

static void test_cap(void)
{
    rss_images *ri = rss_images_new();
    for (int i = 0; i < RI_MAX_REQUESTS; i++) {
        char src[64];
        snprintf(src, sizeof src, "http://h.org/%d.png", i);
        CHECK(req(ri, i, "", src) == RI_QUEUED);
    }
    CHECK(req(ri, 99, "", "http://h.org/over.png") == RI_FAIL);
    rss_images_reset(ri);
    CHECK(req(ri, 100, "", "http://h.org/again.png") == RI_QUEUED);   // a new page: a new count
    rss_images_free(ri);
}

static void test_lru(void)
{
    rss_images *ri = rss_images_new();
    ri_req r;
    const size_t big = 200 * 1024;
    // Three pictures of 200 KB: the third pushes the least recently used (a) out.
    CHECK(req(ri, 1, "", "http://h.org/a") == RI_QUEUED && rss_images_next(ri, &r));
    finish(ri, big);
    CHECK(req(ri, 2, "", "http://h.org/b") == RI_QUEUED && rss_images_next(ri, &r));
    finish(ri, big);
    CHECK(req(ri, 3, "", "http://h.org/a") == RI_HIT);   // a is used again: b is the oldest
    CHECK(req(ri, 4, "", "http://h.org/c") == RI_QUEUED && rss_images_next(ri, &r));
    finish(ri, big);
    CHECK(rss_images_cache_bytes(ri) == 2 * big);
    CHECK(req(ri, 5, "", "http://h.org/b") == RI_QUEUED);   // gone
    CHECK(req(ri, 6, "", "http://h.org/a") == RI_HIT);
    CHECK(req(ri, 7, "", "http://h.org/c") == RI_HIT);
    // A picture over the whole cache is not kept.
    CHECK(rss_images_next(ri, &r));
    finish(ri, RI_CACHE_BYTES + 1);
    CHECK(rss_images_cache_bytes(ri) == 2 * big);
    rss_images_free(ri);
}

int main(void)
{
    test_queue();
    test_hit_and_reset();
    test_converting();
    test_fail();
    test_cap();
    test_lru();
    if (failures == 0)
        printf("test_rss_images: ok\n");
    return failures != 0;
}
