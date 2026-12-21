// wiki_imgcache.c: see wiki_imgcache.h.
#include "wiki_imgcache.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

typedef struct entry {
    struct entry *next;   // towards the newest
    char *url;
    void *fvb;
    size_t n;
} entry;

struct wiki_imgcache {
    entry *oldest, *newest;
    size_t bytes, max;
};

wiki_imgcache *wiki_imgcache_new(size_t max_bytes)
{
    wiki_imgcache *c = calloc(1, sizeof *c);
    if (c != NULL)
        c->max = max_bytes;
    return c;
}

static void drop_oldest(wiki_imgcache *c)
{
    entry *e = c->oldest;
    c->oldest = e->next;
    if (c->oldest == NULL)
        c->newest = NULL;
    c->bytes -= e->n;
    free(e->url);
    free(e->fvb);
    free(e);
}

void wiki_imgcache_free(wiki_imgcache *c)
{
    if (c == NULL)
        return;
    while (c->oldest != NULL)
        drop_oldest(c);
    free(c);
}

const void *wiki_imgcache_get(const wiki_imgcache *c, const char *url, size_t *n)
{
    for (const entry *e = c->oldest; e != NULL; e = e->next)
        if (strcmp(e->url, url) == 0) {
            *n = e->n;
            return e->fvb;
        }
    return NULL;
}

// Unlink and free the entry for url, if any.
static void remove_url(wiki_imgcache *c, const char *url)
{
    entry *prev = NULL;
    for (entry *e = c->oldest; e != NULL; prev = e, e = e->next) {
        if (strcmp(e->url, url) != 0)
            continue;
        if (prev != NULL)
            prev->next = e->next;
        else
            c->oldest = e->next;
        if (c->newest == e)
            c->newest = prev;
        c->bytes -= e->n;
        free(e->url);
        free(e->fvb);
        free(e);
        return;
    }
}

int wiki_imgcache_put(wiki_imgcache *c, const char *url, void *fvb, size_t n)
{
    if (n > c->max) {
        free(fvb);
        errno = EFBIG;
        return -1;
    }
    entry *e = malloc(sizeof *e);
    char *u = strdup(url);
    if (e == NULL || u == NULL) {
        free(e);
        free(u);
        free(fvb);
        errno = ENOMEM;
        return -1;
    }
    remove_url(c, url);
    while (c->oldest != NULL && c->bytes + n > c->max)
        drop_oldest(c);
    e->next = NULL;
    e->url = u;
    e->fvb = fvb;
    e->n = n;
    if (c->newest != NULL)
        c->newest->next = e;
    else
        c->oldest = e;
    c->newest = e;
    c->bytes += n;
    return 0;
}

size_t wiki_imgcache_bytes(const wiki_imgcache *c)
{
    return c->bytes;
}
