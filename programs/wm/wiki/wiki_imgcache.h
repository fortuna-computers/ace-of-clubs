// wiki_imgcache: the converted pictures (FVB files) of the articles seen lately, by URL, so Back,
// Forward and the other tabs show them again without a download. A byte cap; the oldest entry
// goes first. Pure.
#pragma once
#include <stddef.h>

#define WIKI_IMGCACHE_BYTES (512 * 1024)

typedef struct wiki_imgcache wiki_imgcache;

wiki_imgcache *wiki_imgcache_new(size_t max_bytes);
void wiki_imgcache_free(wiki_imgcache *c);   // NULL is a no-op
// The FVB for url and its size in *n; NULL when absent. Valid until the next put.
const void *wiki_imgcache_get(const wiki_imgcache *c, const char *url, size_t *n);
// Keep fvb (malloc'd, n bytes) under url, replacing an older copy and evicting the oldest entries
// to stay within the cap. The cache takes fvb, also on failure. 0, or -1 and errno (ENOMEM; EFBIG
// when fvb alone is over the cap).
int wiki_imgcache_put(wiki_imgcache *c, const char *url, void *fvb, size_t n);
// Bytes held.
size_t wiki_imgcache_bytes(const wiki_imgcache *c);
