// web_cache.c: see web_cache.h.
#include "web_cache.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    char *url;                  // NULL: the slot is free
    int w, h;
    void *data;
    size_t n;
    unsigned long used;         // the clock at the last get or put
} entry;

struct web_cache {
    entry e[WEB_CACHE_ENTRIES];
    size_t budget, bytes;
    unsigned long clock;
};

web_cache *web_cache_new(size_t budget)
{
    web_cache *c = calloc(1, sizeof *c);
    if (c == NULL)
        return NULL;
    c->budget = budget;
    return c;
}

static void drop(web_cache *c, entry *e)
{
    c->bytes -= e->n;
    free(e->url);
    free(e->data);
    memset(e, 0, sizeof *e);
}

void web_cache_free(web_cache *c)
{
    if (c == NULL)
        return;
    for (int i = 0; i < WEB_CACHE_ENTRIES; i++)
        if (c->e[i].url != NULL)
            drop(c, &c->e[i]);
    free(c);
}

static entry *find(web_cache *c, const char *url, int w, int h)
{
    for (int i = 0; i < WEB_CACHE_ENTRIES; i++)
        if (c->e[i].url != NULL && c->e[i].w == w && c->e[i].h == h && strcmp(c->e[i].url, url) == 0)
            return &c->e[i];
    return NULL;
}

const void *web_cache_get(web_cache *c, const char *url, int w, int h, size_t *n)
{
    entry *e = find(c, url, w, h);
    if (e == NULL)
        return NULL;
    e->used = ++c->clock;
    *n = e->n;
    return e->data;
}

// The least recently used entry, or NULL when the cache is empty.
static entry *oldest(web_cache *c)
{
    entry *o = NULL;
    for (int i = 0; i < WEB_CACHE_ENTRIES; i++)
        if (c->e[i].url != NULL && (o == NULL || c->e[i].used < o->used))
            o = &c->e[i];
    return o;
}

static entry *free_slot(web_cache *c)
{
    for (int i = 0; i < WEB_CACHE_ENTRIES; i++)
        if (c->e[i].url == NULL)
            return &c->e[i];
    return NULL;
}

int web_cache_put(web_cache *c, const char *url, int w, int h, const void *data, size_t n)
{
    if (n > c->budget) {
        errno = EFBIG;
        return -1;
    }
    char *u = strdup(url);
    void *d = malloc(n != 0 ? n : 1);
    if (u == NULL || d == NULL) {
        free(u);
        free(d);
        errno = ENOMEM;
        return -1;
    }
    memcpy(d, data, n);
    entry *same = find(c, url, w, h);
    if (same != NULL)
        drop(c, same);
    while (c->bytes + n > c->budget)
        drop(c, oldest(c));         // not empty: bytes > 0 here
    entry *e = free_slot(c);
    if (e == NULL) {
        e = oldest(c);
        drop(c, e);
    }
    *e = (entry){ .url = u, .w = w, .h = h, .data = d, .n = n, .used = ++c->clock };
    c->bytes += n;
    return 0;
}

size_t web_cache_bytes(const web_cache *c)
{
    return c->bytes;
}
