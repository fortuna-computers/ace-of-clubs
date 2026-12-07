// gopher: the history stack.
#include "gopher_hist.h"

#include <string.h>

void gopher_hist_init(gopher_hist_t *h, size_t cap)
{
    memset(h, 0, sizeof *h);
    h->cap = cap;
}

static size_t held(const gopher_hist_t *h)
{
    size_t total = 0;
    for (int i = 0; i < h->n; i++)
        if (h->e[i].page != NULL)
            total += gopher_page_bytes(h->e[i].page);
    return total;
}

void gopher_hist_push(gopher_hist_t *h, const gopher_url_t *url, int sel, gopher_pos_t pos, gopher_page_t *page)
{
    if (h->n == GOPHER_HIST_MAX) {
        gopher_page_free(h->e[0].page);
        memmove(&h->e[0], &h->e[1], (GOPHER_HIST_MAX - 1) * sizeof h->e[0]);
        h->n--;
    }
    h->e[h->n++] = (gopher_entry_t){ .url = *url, .sel = sel, .pos = pos, .page = page };
    size_t total = held(h);
    for (int i = 0; i < h->n && total > h->cap; i++) {
        if (h->e[i].page != NULL) {
            total -= gopher_page_bytes(h->e[i].page);
            gopher_page_free(h->e[i].page);
            h->e[i].page = NULL;
        }
    }
}

int gopher_hist_pop(gopher_hist_t *h, gopher_entry_t *out)
{
    if (h->n == 0)
        return -1;
    *out = h->e[--h->n];
    return 0;
}

void gopher_hist_clear(gopher_hist_t *h)
{
    for (int i = 0; i < h->n; i++)
        gopher_page_free(h->e[i].page);
    h->n = 0;
}
