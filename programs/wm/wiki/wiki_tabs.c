// wiki_tabs: see the header.
#include "wiki_tabs.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void wiki_tabs_init(wiki_tabs *ts)
{
    memset(ts, 0, sizeof *ts);
    ts->cur = -1;
}

void wiki_tabs_free(wiki_tabs *ts)
{
    for (int i = 0; i < ts->n; i++)
        free(ts->t[i]);
    wiki_tabs_init(ts);
}

static bool id_used(const wiki_tabs *ts, int id)
{
    for (int i = 0; i < ts->n; i++)
        if (ts->t[i]->id == id)
            return true;
    return false;
}

wiki_tab *wiki_tabs_add(wiki_tabs *ts, int index, const char *lang)
{
    if (ts->n >= WIKI_TABS_MAX) {
        errno = ENOSPC;
        return NULL;
    }
    wiki_tab *t = calloc(1, sizeof *t);
    if (t == NULL)
        return NULL;
    do {
        ts->last_id = ts->last_id % 255 + 1;
    } while (id_used(ts, ts->last_id));
    t->id = ts->last_id;
    snprintf(t->lang, sizeof t->lang, "%s", lang);
    wiki_hist_init(&t->hist);
    if (index < 0 || index > ts->n)
        index = ts->n;
    memmove(&ts->t[index + 1], &ts->t[index], (size_t)(ts->n - index) * sizeof ts->t[0]);
    ts->t[index] = t;
    ts->n++;
    if (ts->cur < 0)
        ts->cur = index;
    else if (index <= ts->cur)
        ts->cur++;   // the shown tab moved right
    return t;
}

wiki_tab *wiki_tabs_shown(wiki_tabs *ts)
{
    return ts->cur >= 0 ? ts->t[ts->cur] : NULL;
}

int wiki_tabs_select(wiki_tabs *ts, int index)
{
    if (index < 0 || index >= ts->n)
        return -1;
    ts->cur = index;
    return 0;
}

int wiki_tabs_index(const wiki_tabs *ts, const wiki_tab *t)
{
    for (int i = 0; i < ts->n; i++)
        if (ts->t[i] == t)
            return i;
    return -1;
}

wiki_tab *wiki_tabs_find(wiki_tabs *ts, int id)
{
    for (int i = 0; i < ts->n; i++)
        if (ts->t[i]->id == id)
            return ts->t[i];
    return NULL;
}

int wiki_tabs_close(wiki_tabs *ts, int index)
{
    if (index < 0 || index >= ts->n)
        return -2;
    free(ts->t[index]);
    memmove(&ts->t[index], &ts->t[index + 1], (size_t)(ts->n - index - 1) * sizeof ts->t[0]);
    ts->n--;
    if (ts->n == 0) {
        ts->cur = -1;
    } else if (index < ts->cur) {
        ts->cur--;
    } else if (index == ts->cur && ts->cur >= ts->n) {
        ts->cur = ts->n - 1;   // it was the last: the left neighbour
    }
    return ts->cur;
}

int wiki_tabs_step(const wiki_tabs *ts, int delta)
{
    if (ts->n == 0)
        return -1;
    return ((ts->cur + delta) % ts->n + ts->n) % ts->n;
}
