// wiki_hist.c: see wiki_hist.h.
#include "wiki_hist.h"

#include <stdio.h>
#include <string.h>

void wiki_hist_init(wiki_hist *h)
{
    memset(h, 0, sizeof *h);
    h->cur = -1;
}

void wiki_hist_push(wiki_hist *h, const char *lang, const char *title, const char *anchor)
{
    h->n = h->cur + 1;   // the forward part goes
    if (h->n == WIKI_HIST_MAX) {
        memmove(&h->e[0], &h->e[1], (WIKI_HIST_MAX - 1) * sizeof h->e[0]);
        h->n--;
    }
    wiki_entry *e = &h->e[h->n];
    memset(e, 0, sizeof *e);
    snprintf(e->lang, sizeof e->lang, "%s", lang);
    snprintf(e->title, sizeof e->title, "%s", title);
    snprintf(e->anchor, sizeof e->anchor, "%s", anchor != NULL ? anchor : "");
    h->cur = h->n++;
}

wiki_entry *wiki_hist_cur(wiki_hist *h)
{
    return h->cur >= 0 ? &h->e[h->cur] : NULL;
}

wiki_entry *wiki_hist_peek(wiki_hist *h, int delta)
{
    int i = h->cur + delta;
    return h->cur >= 0 && i >= 0 && i < h->n ? &h->e[i] : NULL;
}

int wiki_hist_go(wiki_hist *h, int delta)
{
    if (wiki_hist_peek(h, delta) == NULL)
        return -1;
    h->cur += delta;
    return 0;
}
