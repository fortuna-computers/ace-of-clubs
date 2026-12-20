// web_pages.c: see web_pages.h.
#include "web_pages.h"

#include <errno.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int id;                     // 0: the slot is free (history ids start at 1)
    char *url, *type, *charset, *body;
    size_t len;
    unsigned long used;
} slot;

struct web_pages {
    slot s[WEB_PAGES_ENTRIES];
    size_t budget, bytes;
    unsigned long clock;
};

web_pages *web_pages_new(size_t budget)
{
    web_pages *p = calloc(1, sizeof *p);
    if (p != NULL)
        p->budget = budget;
    return p;
}

static void drop(web_pages *p, slot *e)
{
    p->bytes -= e->len;
    free(e->url);
    free(e->type);
    free(e->charset);
    free(e->body);
    memset(e, 0, sizeof *e);
}

void web_pages_free(web_pages *p)
{
    if (p == NULL)
        return;
    for (int i = 0; i < WEB_PAGES_ENTRIES; i++)
        if (p->s[i].id != 0)
            drop(p, &p->s[i]);
    free(p);
}

static slot *find(web_pages *p, int id)
{
    for (int i = 0; i < WEB_PAGES_ENTRIES; i++)
        if (p->s[i].id == id && id != 0)
            return &p->s[i];
    return NULL;
}

// The least recently used page, or NULL when there is none.
static slot *oldest(web_pages *p)
{
    slot *o = NULL;
    for (int i = 0; i < WEB_PAGES_ENTRIES; i++)
        if (p->s[i].id != 0 && (o == NULL || p->s[i].used < o->used))
            o = &p->s[i];
    return o;
}

static char *dup(const char *s, size_t n)
{
    char *c = malloc(n + 1);
    if (c != NULL) {
        memcpy(c, s, n);
        c[n] = '\0';
    }
    return c;
}

int web_pages_put(web_pages *p, int id, const char *url, const char *type, const char *charset,
                  const char *body, size_t len)
{
    slot *old = find(p, id);
    if (old != NULL)
        drop(p, old);
    if (len > p->budget) {
        errno = EFBIG;
        return -1;
    }
    while (p->bytes + len > p->budget)
        drop(p, oldest(p));
    slot *e = NULL;
    for (int i = 0; i < WEB_PAGES_ENTRIES && e == NULL; i++)
        if (p->s[i].id == 0)
            e = &p->s[i];
    if (e == NULL) {
        e = oldest(p);
        drop(p, e);
    }
    e->url = dup(url, strlen(url));
    e->type = dup(type, strlen(type));
    e->charset = dup(charset, strlen(charset));
    e->body = dup(body, len);
    if (e->url == NULL || e->type == NULL || e->charset == NULL || e->body == NULL) {
        e->len = 0;
        drop(p, e);
        errno = ENOMEM;
        return -1;
    }
    e->id = id;
    e->len = len;
    e->used = ++p->clock;
    p->bytes += len;
    return 0;
}

const web_page *web_pages_get(web_pages *p, int id)
{
    slot *e = find(p, id);
    if (e == NULL)
        return NULL;
    e->used = ++p->clock;
    static web_page pg;         // one UI thread: the view of the last get
    pg = (web_page){ e->id, e->url, e->type, e->charset, e->body, e->len };
    return &pg;
}

void web_pages_retain(web_pages *p, const int *ids, int n)
{
    for (int i = 0; i < WEB_PAGES_ENTRIES; i++) {
        slot *e = &p->s[i];
        bool keep = false;
        for (int k = 0; k < n && e->id != 0; k++)
            keep = keep || ids[k] == e->id;
        if (e->id != 0 && !keep)
            drop(p, e);
    }
}

size_t web_pages_bytes(const web_pages *p)
{
    return p->bytes;
}
