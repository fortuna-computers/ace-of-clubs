// Parallel GETs into memory on worker threads (17.15b): the fetcher the Wikipedia, news and
// weather programs share. Add URLs; watch msg_fd (ui_watch_fd) and take one finished
// result per http_fetch_next. Everything except the workers runs on the thread that owns
// the fetcher (the UI thread): the calls are not safe to make from two threads.
// Each request is http_run (http_client.h) with GET, up to 5 redirects, gzip, the fetcher's
// pool and User-Agent, no cookie jar. Host-tested.
#pragma once
#include <stddef.h>

#include "http_pool.h"

typedef struct http_fetcher http_fetcher;

typedef struct {
    int tag;            // as given to http_fetch_add
    int status;         // the final HTTP status; 0 when the request failed
    char *body;         // malloc'd, NUL-terminated (not counted in len); caller frees; NULL if none
    size_t len;
    int truncated;      // the body was cut at max_bytes
    char err[96];       // "" on success, else http_run's message ("HOST: reason")
} http_fetch_result;

// parallel: requests running at once (1-4); max_bytes: body cap per request (after inflating);
// user_agent: sent on every request (copied; NULL sends none). pool may be NULL.
// *msg_fd: watch it for POLLIN. NULL and errno (EINVAL, ENOMEM, or pipe's error).
http_fetcher *http_fetcher_new(http_pool *pool, int parallel, size_t max_bytes,
                               const char *user_agent, int *msg_fd);

// Queue a GET of url (copied), FIFO. 0, or -1 and errno (EINVAL, ENOMEM).
int http_fetch_add(http_fetcher *f, const char *url, int tag);

// After msg_fd is readable: 1 and *r filled (one finished request), 0 none left now.
// Call it until it returns 0.
int http_fetch_next(http_fetcher *f, http_fetch_result *r);

// Drop the queue and cancel the running requests; no results come for any of them
// (results already finished but not taken are dropped too).
void http_fetch_clear(http_fetcher *f);

// http_fetch_clear, join every thread, close the pipe, free. NULL is a no-op. May wait for a
// host lookup that cannot be cancelled.
void http_fetcher_free(http_fetcher *f);
