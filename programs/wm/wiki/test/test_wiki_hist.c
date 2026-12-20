// Host test of wiki_hist.
#include <stdio.h>
#include <string.h>

#include "wiki_hist.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int main(void)
{
    wiki_hist h;
    wiki_hist_init(&h);
    CHECK(wiki_hist_cur(&h) == NULL);
    CHECK(wiki_hist_go(&h, -1) == -1);

    wiki_hist_push(&h, "en", "A", NULL);
    wiki_hist_push(&h, "en", "B", "Sec");
    wiki_hist_push(&h, "pt", "C", "");
    CHECK(strcmp(wiki_hist_cur(&h)->title, "C") == 0);
    CHECK(strcmp(wiki_hist_cur(&h)->lang, "pt") == 0);
    CHECK(wiki_hist_peek(&h, 1) == NULL);
    CHECK(strcmp(wiki_hist_peek(&h, -1)->anchor, "Sec") == 0);

    wiki_hist_cur(&h)->scroll = 77;
    CHECK(wiki_hist_go(&h, -1) == 0);
    CHECK(wiki_hist_go(&h, -1) == 0);
    CHECK(wiki_hist_go(&h, -1) == -1);          // at the oldest
    CHECK(strcmp(wiki_hist_cur(&h)->title, "A") == 0);
    CHECK(wiki_hist_go(&h, 2) == 0);
    CHECK(wiki_hist_cur(&h)->scroll == 77);     // an entry keeps its scroll

    wiki_hist_go(&h, -1);                       // on B
    wiki_hist_push(&h, "en", "D", NULL);        // drops C
    CHECK(h.n == 3);
    CHECK(wiki_hist_peek(&h, 1) == NULL);
    CHECK(strcmp(wiki_hist_peek(&h, -1)->title, "B") == 0);

    // The cap drops the oldest.
    wiki_hist_init(&h);
    for (int i = 0; i < WIKI_HIST_MAX + 5; i++) {
        char t[16];
        snprintf(t, sizeof t, "T%d", i);
        wiki_hist_push(&h, "en", t, NULL);
    }
    CHECK(h.n == WIKI_HIST_MAX);
    CHECK(strcmp(wiki_hist_cur(&h)->title, "T54") == 0);
    while (wiki_hist_go(&h, -1) == 0)
        ;
    CHECK(strcmp(wiki_hist_cur(&h)->title, "T5") == 0);

    if (fails == 0)
        printf("test_wiki_hist: ok\n");
    return fails != 0;
}
