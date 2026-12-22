// web_img: the pictures of the page shown (task 17.5d). The view asks for each one (UI_IMAGE);
// this fetches them after the text is on screen, in page order, two at a time on the window's
// connection pool, converts each to fit its box, and keeps the converted ones in a cache so
// Back and Reload do not fetch them again. Only the UI thread calls these functions.
#pragma once
#include <stdbool.h>

#include <http_pool.h>

#include "ui_view.h"
#include "web_cache.h"

#define WEB_IMG_MAX 40              // pictures fetched per page; the rest stay "[alt]"
#define WEB_IMG_BYTES (1u << 20)    // the biggest file taken

typedef struct web_img web_img;

// status: called with a line for the status line ("Images 3/12"). pool and cache are the
// caller's and outlive this. NULL and errno on failure.
web_img *web_img_new(ui_widget *view, http_pool *pool, web_cache *cache, void (*status)(const char *text));
// Stops the jobs and frees everything.
void web_img_free(web_img *m);

// A new page is about to be laid out (or the load stopped): drops the queue and cancels the
// jobs. base: the page's URL, which the pictures' addresses are relative to. enabled false:
// every request is answered "no picture" (shows [alt]).
void web_img_page(web_img *m, const char *base, bool enabled);
// The page's own picture, already downloaded (the address is a picture): the view's request for
// url is answered from a copy of data instead of fetching it again. After web_img_page, which
// drops it. 0, or -1 and errno (the picture is then fetched).
int web_img_give(web_img *m, const char *url, const void *data, size_t n);
// The view's UI_IMAGE request. Answered at once from that copy or the cache, or queued.
void web_img_request(web_img *m, const ui_view_image_req *r);
// The layout is done: the requests are all in. Starts the fetching; writes the "web: images"
// line when nothing is left to fetch.
void web_img_settled(web_img *m);
// The view's UI_IMAGE_DONE: a picture handed to its worker is shown or failed. Counts it and keeps
// the converted picture in the cache. An index this does not know (an old page) is ignored.
void web_img_done(web_img *m, const ui_view_image_done *d);
