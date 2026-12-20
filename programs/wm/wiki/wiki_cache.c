// wiki_cache.c: see wiki_cache.h.
#include "wiki_cache.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void wiki_cache_init(wiki_cache *c)
{
    memset(c, 0, sizeof *c);
}

void wiki_cache_free(wiki_cache *c)
{
    for (int i = 0; i < c->n; i++) {
        free(c->e[i].html);
        wiki_sections_free(c->e[i].secs);
    }
    c->n = 0;
}

static void drop(wiki_cache *c, int i)
{
    free(c->e[i].html);
    wiki_sections_free(c->e[i].secs);
    memmove(&c->e[i], &c->e[i + 1], (size_t)(c->n - i - 1) * sizeof c->e[0]);
    c->n--;
}

static int find(const wiki_cache *c, const char *lang, const char *title)
{
    for (int i = 0; i < c->n; i++)
        if (strcmp(c->e[i].lang, lang) == 0 && strcmp(c->e[i].title, title) == 0)
            return i;
    return -1;
}

wiki_cached *wiki_cache_get(wiki_cache *c, const char *lang, const char *title)
{
    int i = find(c, lang, title);
    if (i < 0)
        return NULL;
    wiki_cached tmp = c->e[i];
    memmove(&c->e[i], &c->e[i + 1], (size_t)(c->n - i - 1) * sizeof c->e[0]);
    c->e[c->n - 1] = tmp;
    return &c->e[c->n - 1];
}

static wiki_cached *put(wiki_cache *c, const char *lang, const char *title, const char *display,
                        const char *other, char *html, size_t len, wiki_sections *secs)
{
    int i = find(c, lang, title);
    if (i >= 0)
        drop(c, i);
    size_t total = len;
    for (int k = 0; k < c->n; k++)
        total += c->e[k].len;
    while (c->n > 0 && (c->n >= WIKI_CACHE_ENTRIES || total > WIKI_CACHE_BYTES)) {
        total -= c->e[0].len;
        drop(c, 0);
    }
    wiki_cached *e = &c->e[c->n++];
    snprintf(e->lang, sizeof e->lang, "%s", lang);
    snprintf(e->title, sizeof e->title, "%s", title);
    snprintf(e->display, sizeof e->display, "%s", display);
    snprintf(e->other, sizeof e->other, "%s", other);
    e->html = html;
    e->len = len;
    e->secs = secs;
    return e;
}

wiki_cached *wiki_cache_put(wiki_cache *c, const char *lang, const char *title, const char *display,
                            const char *other, char *html, size_t len)
{
    if (html == NULL)
        return NULL;
    return put(c, lang, title, display, other, html, len, NULL);
}

wiki_cached *wiki_cache_put_sections(wiki_cache *c, const char *lang, const char *title, const char *display,
                                     const char *other, wiki_sections *ws)
{
    if (ws == NULL)
        return NULL;
    return put(c, lang, title, display, other, NULL, wiki_sections_bytes(ws), ws);
}

void wiki_cache_grown(wiki_cached *e)
{
    if (e->secs != NULL)
        e->len = wiki_sections_bytes(e->secs);
}

wiki_cached *wiki_cache_peek(wiki_cache *c, const char *lang, const char *title)
{
    int i = find(c, lang, title);
    return i < 0 ? NULL : &c->e[i];
}

void wiki_cache_remove(wiki_cache *c, const char *lang, const char *title)
{
    int i = find(c, lang, title);
    if (i >= 0)
        drop(c, i);
}

bool wiki_cache_shrink(wiki_cache *c)
{
    if (c->n < 2)
        return false;
    drop(c, 0);
    return true;
}
