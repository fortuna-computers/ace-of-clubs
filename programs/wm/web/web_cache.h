// web_cache: the converted pictures of the pages seen (task 17.5d), so Back and a reload show
// them again without the network. Key: the absolute URL and the box it was converted for.
// Least recently used goes first, by bytes. Pure: no I/O, host-tested (test/test_web_cache.c).
#pragma once
#include <stddef.h>

#define WEB_CACHE_ENTRIES 64     // at most this many pictures, whatever their size

typedef struct web_cache web_cache;

// A cache that keeps at most budget bytes of picture data. NULL and ENOMEM on failure.
web_cache *web_cache_new(size_t budget);
void web_cache_free(web_cache *c);

// The picture for url converted to fit w x h, or NULL when there is none. It counts as used
// now. The data stays valid until the next web_cache_put or web_cache_free.
const void *web_cache_get(web_cache *c, const char *url, int w, int h, size_t *n);

// Keeps a copy of the picture (replacing the same key), dropping the least recently used until
// it fits. 0, or -1 and errno: EFBIG (over the whole budget: not kept, nothing dropped),
// ENOMEM.
int web_cache_put(web_cache *c, const char *url, int w, int h, const void *data, size_t n);

// Bytes of picture data held now (for the tests and the log).
size_t web_cache_bytes(const web_cache *c);
