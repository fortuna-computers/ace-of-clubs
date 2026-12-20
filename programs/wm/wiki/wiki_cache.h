// wiki_cache: the last few articles' cleaned HTML, by (language, title), so Back, Forward and
// opening a title seen lately show at once. The newest entry always stays; older ones go when
// there are more than WIKI_CACHE_ENTRIES or they hold more than WIKI_CACHE_BYTES. Pure.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#include "wiki_api.h"

#define WIKI_CACHE_ENTRIES 5
#define WIKI_CACHE_BYTES (1 << 20)

typedef struct {
    char lang[WIKI_LANG_MAX];
    char title[WIKI_TITLE_MAX];
    char display[WIKI_TITLE_MAX];   // the title as shown (displaytitle as plain text)
    char other[WIKI_TITLE_MAX];     // the title in the other language, "" when there is none
    char *html;                     // owned
    size_t len;
} wiki_cached;

typedef struct {
    wiki_cached e[WIKI_CACHE_ENTRIES];   // oldest first
    int n;
} wiki_cache;

void wiki_cache_init(wiki_cache *c);
void wiki_cache_free(wiki_cache *c);
// The entry for (lang, title), moved to newest; NULL when absent. Valid until the next put.
wiki_cached *wiki_cache_get(wiki_cache *c, const char *lang, const char *title);
// Add an article under (lang, title); the cache takes html (also freed on failure). A copy under
// the same key is replaced. Returns the new entry (valid until the next put), NULL on failure.
wiki_cached *wiki_cache_put(wiki_cache *c, const char *lang, const char *title, const char *display,
                            const char *other, char *html, size_t len);
// Free the oldest entry to make room (a view that ran out of memory); the newest one stays.
// True when one was freed.
bool wiki_cache_shrink(wiki_cache *c);
