// rss_images.c: see rss_images.h.
#include "rss_images.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "url.h"

#define URL_MAX 1024

typedef struct {
    char *url;       // the key: URL ...
    int w, h;        // ... and box
    void *fvb;
    size_t n;
    unsigned long used;   // tick of the last use
} entry;

struct rss_images {
    ri_req q[RI_MAX_REQUESTS];   // queued, in order; q[0..nq)
    int nq;
    ri_req conv[RI_MAX_REQUESTS];   // downloaded, converting on the view's worker; conv[0..nconv)
    int nconv;
    ri_req run;                  // in flight when has_run
    bool has_run;
    int requests;                // of this page, hits included
    int total, done;             // of this page's queued ones
    entry *cache;
    int ncache, capcache;
    size_t bytes;
    unsigned long tick;
};

rss_images *rss_images_new(void)
{
    return calloc(1, sizeof(rss_images));
}

static void free_req(ri_req *r)
{
    free(r->url);
    r->url = NULL;
}

void rss_images_reset(rss_images *ri)
{
    for (int i = 0; i < ri->nq; i++)
        free_req(&ri->q[i]);
    ri->nq = 0;
    for (int i = 0; i < ri->nconv; i++)
        free_req(&ri->conv[i]);
    ri->nconv = 0;
    if (ri->has_run)
        free_req(&ri->run);
    ri->has_run = false;
    ri->requests = ri->total = ri->done = 0;
}

void rss_images_free(rss_images *ri)
{
    if (ri == NULL)
        return;
    rss_images_reset(ri);
    for (int i = 0; i < ri->ncache; i++) {
        free(ri->cache[i].url);
        free(ri->cache[i].fvb);
    }
    free(ri->cache);
    free(ri);
}

static entry *find(rss_images *ri, const char *url, int w, int h)
{
    for (int i = 0; i < ri->ncache; i++)
        if (ri->cache[i].w == w && ri->cache[i].h == h && strcmp(ri->cache[i].url, url) == 0)
            return &ri->cache[i];
    return NULL;
}

ri_result rss_images_request(rss_images *ri, int index, const char *base, const char *src, int max_w, int max_h,
                             const void **fvb, size_t *n, const char **why)
{
    char abs[URL_MAX];
    url_t b, u;
    if (ri->requests >= RI_MAX_REQUESTS) {
        *why = "too many pictures in this item";
        return RI_FAIL;
    }
    ri->requests++;
    if (strncmp(src, "http://", 7) == 0 || strncmp(src, "https://", 8) == 0) {
        if (snprintf(abs, sizeof abs, "%s", src) >= (int)sizeof abs) {
            *why = "address too long";
            return RI_FAIL;
        }
    } else if (strstr(src, "://") != NULL || strncmp(src, "data:", 5) == 0) {
        *why = "not an http(s) address";
        return RI_FAIL;
    } else if (base == NULL || base[0] == '\0' || url_parse(base, &b) != URL_OK || url_resolve(&b, src, &u) != 0
               || url_format(&u, abs, sizeof abs) != 0) {
        *why = "can't resolve the address";
        return RI_FAIL;
    }
    entry *e = find(ri, abs, max_w, max_h);
    if (e != NULL) {
        e->used = ++ri->tick;
        *fvb = e->fvb;
        *n = e->n;
        return RI_HIT;
    }
    char *copy = strdup(abs);
    if (copy == NULL) {
        *why = "out of memory";
        return RI_FAIL;
    }
    ri->q[ri->nq++] = (ri_req){ .index = index, .url = copy, .max_w = max_w, .max_h = max_h };
    ri->total++;
    return RI_QUEUED;
}

bool rss_images_next(rss_images *ri, ri_req *out)
{
    if (ri->has_run || ri->nq == 0)
        return false;
    ri->run = ri->q[0];
    memmove(&ri->q[0], &ri->q[1], (size_t)(ri->nq - 1) * sizeof ri->q[0]);
    ri->nq--;
    ri->has_run = true;
    *out = ri->run;
    return true;
}

const ri_req *rss_images_running(const rss_images *ri)
{
    return ri->has_run ? &ri->run : NULL;
}

static void drop_entry(rss_images *ri, int i)
{
    ri->bytes -= ri->cache[i].n;
    free(ri->cache[i].url);
    free(ri->cache[i].fvb);
    ri->cache[i] = ri->cache[--ri->ncache];
}

static void store(rss_images *ri, const ri_req *r, const void *fvb, size_t n)
{
    if (n > RI_CACHE_BYTES)
        return;
    entry *old = find(ri, r->url, r->max_w, r->max_h);
    if (old != NULL)
        drop_entry(ri, (int)(old - ri->cache));
    while (ri->bytes + n > RI_CACHE_BYTES && ri->ncache > 0) {
        int lru = 0;
        for (int i = 1; i < ri->ncache; i++)
            if (ri->cache[i].used < ri->cache[lru].used)
                lru = i;
        drop_entry(ri, lru);
    }
    if (ri->ncache == ri->capcache) {
        int cap = ri->capcache != 0 ? ri->capcache * 2 : 16;
        entry *c = realloc(ri->cache, (size_t)cap * sizeof *c);
        if (c == NULL)
            return;
        ri->cache = c;
        ri->capcache = cap;
    }
    entry e = { .url = strdup(r->url), .w = r->max_w, .h = r->max_h, .fvb = malloc(n), .n = n, .used = ++ri->tick };
    if (e.url == NULL || e.fvb == NULL) {
        free(e.url);
        free(e.fvb);
        return;
    }
    memcpy(e.fvb, fvb, n);
    ri->cache[ri->ncache++] = e;
    ri->bytes += n;
}

void rss_images_done(rss_images *ri, bool converting)
{
    if (!ri->has_run)
        return;
    if (converting && ri->nconv < RI_MAX_REQUESTS)
        ri->conv[ri->nconv++] = ri->run;   // keeps the url
    else
        free_req(&ri->run);
    ri->has_run = false;
    ri->done++;
}

void rss_images_converted(rss_images *ri, int index, const void *fvb, size_t n)
{
    for (int i = 0; i < ri->nconv; i++) {
        if (ri->conv[i].index != index)
            continue;
        if (fvb != NULL)
            store(ri, &ri->conv[i], fvb, n);
        free_req(&ri->conv[i]);
        ri->conv[i] = ri->conv[--ri->nconv];
        return;
    }
}

bool rss_images_progress(const rss_images *ri, int *done, int *total)
{
    *done = ri->done;
    *total = ri->total;
    return ri->total > 0;
}

size_t rss_images_cache_bytes(const rss_images *ri)
{
    return ri->bytes;
}
