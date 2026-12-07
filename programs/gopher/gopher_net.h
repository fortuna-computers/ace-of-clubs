// gopher: the network side: look up, connect, send the request, read the
// answer into a sink.
#pragma once
#include <stddef.h>

#include "gopher_url.h"

#define GOPHER_ITEM_MAX (1024 * 1024)   // a menu or text kept in memory

// Called with each piece of the answer. Returns 0 to go on, 1 to stop reading
// and count it a success, -1 for an error (errno set).
typedef int (*gopher_sink_t)(void *ctx, const char *data, size_t n);

// Fetch u. With cancel_fd >= 0 a byte that arrives there (the keyboard)
// cancels: it is read and dropped, along with whatever else is waiting.
// Returns 0 done, 1 cancelled; -1 failed, with a message ("HOST: reason") in err.
int gopher_fetch(const gopher_url_t *u, int cancel_fd, gopher_sink_t sink, void *ctx, char *err, size_t err_size);

// A sink that keeps the answer in memory, up to GOPHER_ITEM_MAX.
typedef struct {
    char *p;
    size_t len, cap;
    int truncated;
    void (*progress)(void *ctx, size_t total);   // optional, after each piece
    void *progress_ctx;
} gopher_mem_t;

int gopher_mem_sink(void *ctx, const char *data, size_t n);
