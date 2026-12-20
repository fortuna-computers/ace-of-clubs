// gemini_hist.c: see gemini_hist.h.
#include "gemini_hist.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void gemini_hist_init(gemini_hist_t *h, size_t cap)
{
    memset(h, 0, sizeof *h);
    h->cap = cap;
}

static size_t held(const gemini_hist_t *h)
{
    size_t total = 0;
    for (int i = 0; i < h->n; i++)
        if (h->e[i].md != NULL)
            total += h->e[i].md_len;
    return total;
}

void gemini_hist_push(gemini_hist_t *h, const char *url, int scroll, char *md, size_t md_len,
                      const gemini_pageinfo_t *info)
{
    if (h->n == GEMINI_HIST_MAX) {
        free(h->e[0].md);
        memmove(&h->e[0], &h->e[1], (GEMINI_HIST_MAX - 1) * sizeof h->e[0]);
        h->n--;
    }
    gemini_entry_t *e = &h->e[h->n++];
    snprintf(e->url, sizeof e->url, "%s", url);
    e->scroll = scroll;
    e->md = md;
    e->md_len = md_len;
    if (info != NULL)
        e->info = *info;
    else
        memset(&e->info, 0, sizeof e->info);
    size_t total = held(h);
    for (int i = 0; i < h->n && total > h->cap; i++) {
        if (h->e[i].md != NULL) {
            total -= h->e[i].md_len;
            free(h->e[i].md);
            h->e[i].md = NULL;
            h->e[i].md_len = 0;
        }
    }
}

int gemini_hist_pop(gemini_hist_t *h, gemini_entry_t *out)
{
    if (h->n == 0)
        return -1;
    *out = h->e[--h->n];
    return 0;
}

void gemini_hist_clear(gemini_hist_t *h)
{
    for (int i = 0; i < h->n; i++)
        free(h->e[i].md);
    h->n = 0;
}
