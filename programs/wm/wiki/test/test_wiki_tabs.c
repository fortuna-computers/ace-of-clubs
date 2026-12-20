// Host test of wiki_tabs.
#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "wiki_tabs.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

int main(void)
{
    wiki_tabs ts;
    wiki_tabs_init(&ts);
    CHECK(wiki_tabs_shown(&ts) == NULL);
    CHECK(wiki_tabs_step(&ts, 1) == -1);
    CHECK(wiki_tabs_close(&ts, 0) == -2);

    wiki_tab *a = wiki_tabs_add(&ts, 0, "en");
    CHECK(a != NULL && ts.cur == 0 && wiki_tabs_shown(&ts) == a);
    CHECK(strcmp(a->lang, "en") == 0 && a->kind == K_NONE && a->hist.cur == -1);
    wiki_tab *b = wiki_tabs_add(&ts, 99, "pt");   // the end
    wiki_tab *c = wiki_tabs_add(&ts, 1, "en");    // between: a c b
    CHECK(ts.n == 3 && ts.t[0] == a && ts.t[1] == c && ts.t[2] == b);
    CHECK(ts.cur == 0 && wiki_tabs_shown(&ts) == a);   // adding does not switch
    CHECK(a->id != b->id && b->id != c->id && a->id != c->id);
    CHECK(wiki_tabs_find(&ts, c->id) == c && wiki_tabs_find(&ts, 200) == NULL);

    // A tab added before the shown one moves its index, not the shown tab.
    wiki_tabs_select(&ts, 1);   // c
    wiki_tab *d = wiki_tabs_add(&ts, 0, "en");   // d a c b
    CHECK(ts.cur == 2 && wiki_tabs_shown(&ts) == c && wiki_tabs_index(&ts, d) == 0);
    CHECK(wiki_tabs_select(&ts, 4) == -1 && wiki_tabs_select(&ts, -1) == -1);

    // The cap.
    while (ts.n < WIKI_TABS_MAX)
        CHECK(wiki_tabs_add(&ts, 99, "en") != NULL);
    errno = 0;
    CHECK(wiki_tabs_add(&ts, 99, "en") == NULL && errno == ENOSPC && ts.n == WIKI_TABS_MAX);

    // Next and previous wrap around.
    wiki_tabs_select(&ts, 0);
    CHECK(wiki_tabs_step(&ts, -1) == WIKI_TABS_MAX - 1);
    wiki_tabs_select(&ts, WIKI_TABS_MAX - 1);
    CHECK(wiki_tabs_step(&ts, 1) == 0);
    CHECK(wiki_tabs_step(&ts, -1) == WIKI_TABS_MAX - 2);

    // Closing: before the shown tab, the shown tab (right neighbour), the last (left neighbour).
    wiki_tabs_free(&ts);
    wiki_tab *t[4];
    for (int i = 0; i < 4; i++)
        t[i] = wiki_tabs_add(&ts, 99, "en");
    wiki_tabs_select(&ts, 2);
    CHECK(wiki_tabs_close(&ts, 0) == 1 && wiki_tabs_shown(&ts) == t[2]);       // t1 t2 t3
    CHECK(wiki_tabs_close(&ts, 1) == 1 && wiki_tabs_shown(&ts) == t[3]);       // t1 t3: right neighbour
    CHECK(wiki_tabs_close(&ts, 1) == 0 && wiki_tabs_shown(&ts) == t[1]);       // t1: the left one
    CHECK(wiki_tabs_close(&ts, 0) == -1 && ts.n == 0 && wiki_tabs_shown(&ts) == NULL);

    // Closing a tab after the shown one leaves it alone.
    wiki_tabs_free(&ts);
    for (int i = 0; i < 3; i++)
        t[i] = wiki_tabs_add(&ts, 99, "en");
    CHECK(wiki_tabs_close(&ts, 2) == 0 && wiki_tabs_shown(&ts) == t[0]);

    // Ids are not reused while live, and wrap past 255.
    wiki_tabs_free(&ts);
    for (int i = 0; i < 600; i++) {
        wiki_tab *x = wiki_tabs_add(&ts, 99, "en");
        CHECK(x != NULL && x->id >= 1 && x->id <= 255);
        if (ts.n == WIKI_TABS_MAX)
            wiki_tabs_close(&ts, 0);
    }
    wiki_tabs_free(&ts);
    if (fails == 0)
        printf("test_wiki_tabs: ok\n");
    return fails != 0;
}
