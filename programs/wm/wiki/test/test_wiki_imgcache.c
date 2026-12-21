// Host test of wiki_imgcache: hit, miss, replacing, eviction by size (oldest first), an entry over the cap.
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wiki_imgcache.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void *blob(size_t n, char fill)
{
    void *p = malloc(n);
    memset(p, fill, n);
    return p;
}

int main(void)
{
    wiki_imgcache *c = wiki_imgcache_new(100);
    size_t n = 0;
    CHECK(c != NULL);
    CHECK(wiki_imgcache_get(c, "a", &n) == NULL);

    CHECK(wiki_imgcache_put(c, "a", blob(40, 'a'), 40) == 0);
    CHECK(wiki_imgcache_put(c, "b", blob(40, 'b'), 40) == 0);
    const char *p = wiki_imgcache_get(c, "a", &n);
    CHECK(p != NULL && n == 40 && p[0] == 'a');
    CHECK(wiki_imgcache_bytes(c) == 80);

    // A third entry does not fit: the oldest (a) goes.
    CHECK(wiki_imgcache_put(c, "c", blob(40, 'c'), 40) == 0);
    CHECK(wiki_imgcache_get(c, "a", &n) == NULL);
    CHECK(wiki_imgcache_get(c, "b", &n) != NULL && wiki_imgcache_get(c, "c", &n) != NULL);
    CHECK(wiki_imgcache_bytes(c) == 80);

    // The same URL again replaces it (and becomes the newest).
    CHECK(wiki_imgcache_put(c, "b", blob(30, 'B'), 30) == 0);
    p = wiki_imgcache_get(c, "b", &n);
    CHECK(p != NULL && n == 30 && p[0] == 'B');
    CHECK(wiki_imgcache_bytes(c) == 70);
    CHECK(wiki_imgcache_put(c, "d", blob(50, 'd'), 50) == 0);   // evicts c (oldest), keeps b
    CHECK(wiki_imgcache_get(c, "c", &n) == NULL && wiki_imgcache_get(c, "b", &n) != NULL);
    CHECK(wiki_imgcache_bytes(c) == 80);

    // Over the cap alone: refused, nothing evicted.
    errno = 0;
    CHECK(wiki_imgcache_put(c, "big", blob(101, 'x'), 101) == -1 && errno == EFBIG);
    CHECK(wiki_imgcache_get(c, "d", &n) != NULL && wiki_imgcache_bytes(c) == 80);

    // Exactly the cap empties the rest.
    CHECK(wiki_imgcache_put(c, "full", blob(100, 'f'), 100) == 0);
    CHECK(wiki_imgcache_get(c, "d", &n) == NULL && wiki_imgcache_bytes(c) == 100);

    wiki_imgcache_free(c);
    wiki_imgcache_free(NULL);
    if (fails == 0)
        printf("test_wiki_imgcache: ok\n");
    return fails != 0;
}
