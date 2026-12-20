// Host test of wiki_cache.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wiki_cache.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static char *blob(size_t n)
{
    char *p = malloc(n + 1);
    memset(p, 'x', n);
    p[n] = '\0';
    return p;
}

int main(void)
{
    wiki_cache c;
    wiki_cache_init(&c);
    CHECK(wiki_cache_get(&c, "en", "A") == NULL);
    wiki_cached *e = wiki_cache_put(&c, "en", "A", "A!", "Á", blob(10), 10);
    CHECK(e != NULL && strcmp(e->display, "A!") == 0 && strcmp(e->other, "Á") == 0 && e->len == 10);
    CHECK(wiki_cache_get(&c, "en", "A") != NULL);
    CHECK(wiki_cache_get(&c, "pt", "A") == NULL);          // the language is part of the key

    // Five fit; the sixth drops the oldest; a get makes an entry newest.
    for (const char *t = "BCDE"; *t; t++) {
        char k[2] = { *t, 0 };
        wiki_cache_put(&c, "en", k, k, "", blob(10), 10);
    }
    CHECK(c.n == 5);
    CHECK(wiki_cache_get(&c, "en", "A") != NULL);          // A is newest now
    wiki_cache_put(&c, "en", "F", "F", "", blob(10), 10);
    CHECK(c.n == 5);
    CHECK(wiki_cache_get(&c, "en", "B") == NULL);          // B was the oldest
    CHECK(wiki_cache_get(&c, "en", "A") != NULL);

    // The same key is replaced, not doubled.
    wiki_cache_put(&c, "en", "A", "A2", "", blob(5), 5);
    CHECK(c.n == 5 && strcmp(wiki_cache_get(&c, "en", "A")->display, "A2") == 0);

    // The byte cap drops older entries, but the newest stays even when it alone is over.
    wiki_cache_put(&c, "en", "G", "G", "", blob(600000), 600000);
    wiki_cache_put(&c, "en", "H", "H", "", blob(600000), 600000);
    CHECK(c.n == 1 && wiki_cache_get(&c, "en", "H") != NULL);
    wiki_cache_put(&c, "en", "I", "I", "", blob(WIKI_CACHE_BYTES + 5), WIKI_CACHE_BYTES + 5);
    CHECK(c.n == 1 && wiki_cache_get(&c, "en", "I") != NULL);
    CHECK(wiki_cache_put(&c, "en", "J", "J", "", NULL, 0) == NULL);
    // Shrinking frees the oldest and always leaves the newest.
    wiki_cache_put(&c, "en", "K", "K", "", blob(5), 5);   // drops the huge I
    wiki_cache_put(&c, "en", "L", "L", "", blob(5), 5);
    wiki_cache_get(&c, "en", "K");
    CHECK(c.n == 2 && wiki_cache_shrink(&c) && c.n == 1 && wiki_cache_get(&c, "en", "K") != NULL);
    CHECK(!wiki_cache_shrink(&c) && c.n == 1);
    wiki_cache_free(&c);
    CHECK(c.n == 0 && !wiki_cache_shrink(&c));
    // Section-by-section entries own their parts; their size follows what is loaded.
    wiki_section api[] = { { 2, (char *)"One", (char *)"One", 1 } };
    wiki_sections *ws = wiki_sections_new(api, 1, "en");
    wiki_cached *s = wiki_cache_put_sections(&c, "en", "S", "S", "", ws);
    CHECK(s != NULL && s->html == NULL && s->secs == ws && s->len == 0);
    wiki_sections_set(ws, 0, blob(100), 100);
    wiki_cache_grown(s);
    CHECK(wiki_cache_peek(&c, "en", "S")->len == 100);
    wiki_cache_put(&c, "en", "T", "T", "", blob(5), 5);
    CHECK(wiki_cache_peek(&c, "en", "S") == s && wiki_cache_peek(&c, "en", "Z") == NULL);   // peek does not reorder
    CHECK(wiki_cache_put_sections(&c, "en", "U", "U", "", NULL) == NULL);
    wiki_cache_remove(&c, "en", "S");
    CHECK(wiki_cache_peek(&c, "en", "S") == NULL && wiki_cache_peek(&c, "en", "T") != NULL);
    wiki_cache_remove(&c, "en", "nothing");
    wiki_cache_free(&c);
    if (fails == 0)
        printf("test_wiki_cache: ok\n");
    return fails != 0;
}
