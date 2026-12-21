// rss_images: the picture requests of the item page and the cache of converted pictures
// (17.14e). Pure bookkeeping: no UI, no I/O. rss.c feeds it the view's UI_IMAGE requests, takes
// the next URL to fetch, and stores what came back.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#define RI_MAX_REQUESTS 40            // requests of one page; the rest fail
#define RI_CACHE_BYTES (512 * 1024)   // converted pictures kept (FVB bytes)

typedef struct rss_images rss_images;

typedef struct {
    int index;        // the view's request id
    char *url;        // absolute http(s) URL (valid until the next call that changes the queue)
    int max_w, max_h; // the box the view allows
} ri_req;

typedef enum { RI_QUEUED, RI_HIT, RI_FAIL } ri_result;

rss_images *rss_images_new(void);
void rss_images_free(rss_images *ri);

// A new page: forget the queue and the request in flight (the caller cancels its job).
void rss_images_reset(rss_images *ri);

// A request of the view. src is resolved against base (the item's link; may be ""). RI_HIT: the
// picture is cached, *fvb and *n point at it (valid until the next store). RI_QUEUED: it waits
// for rss_images_next. RI_FAIL: not http(s), cannot be resolved, over the 40 of the page, or
// out of memory; *why says in a few words.
ri_result rss_images_request(rss_images *ri, int index, const char *base, const char *src, int max_w, int max_h,
                             const void **fvb, size_t *n, const char **why);

// The next queued request, which then counts as in flight; false when none is queued or one is
// already in flight. *out stays valid until rss_images_done.
bool rss_images_next(rss_images *ri, ri_req *out);

// The download in flight ended (the queue may move on). converting: the bytes went to
// ui_view_set_image_data, so the request waits in a "converting" list for rss_images_converted;
// false when the picture failed before that (no event will come).
void rss_images_done(rss_images *ri, bool converting);

// The view's UI_IMAGE_DONE for a converting request. When fvb is not NULL the picture goes to the
// cache (copied; pictures over the cache size are not kept); least recently used ones are dropped
// to fit. An index not converting (dropped by a page change) is ignored.
void rss_images_converted(rss_images *ri, int index, const void *fvb, size_t n);

// The request in flight, or NULL.
const ri_req *rss_images_running(const rss_images *ri);

// Of this page's queued requests, how many ended and how many there are ("Images 3/12");
// false when none was queued.
bool rss_images_progress(const rss_images *ri, int *done, int *total);

// Bytes in the cache (for tests and the log).
size_t rss_images_cache_bytes(const rss_images *ri);
