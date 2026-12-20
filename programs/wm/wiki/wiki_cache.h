// wiki_cache: the last few articles' cleaned HTML, by (language, title), so Back, Forward and
// opening a title seen lately show at once. The newest entry always stays; older ones go when
// there are more than WIKI_CACHE_ENTRIES or they hold more than WIKI_CACHE_BYTES. Pure.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#include "wiki_api.h"
#include "wiki_sections.h"

#define WIKI_CACHE_ENTRIES 5
#define WIKI_CACHE_BYTES (1 << 20)

typedef struct {
    char lang[WIKI_LANG_MAX];
    char title[WIKI_TITLE_MAX];
    char display[WIKI_TITLE_MAX];   // the title as shown (displaytitle as plain text)
    char other[WIKI_TITLE_MAX];     // the title in the other language, "" when there is none
    char *html;                     // owned; NULL for an article loaded section by section
    size_t len;                     // bytes held (html, or the loaded parts)
    wiki_sections *secs;            // owned; NULL for a whole article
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

// A section-by-section article (17.15f): the cache takes ws (also freed on failure) and holds the
// parts loaded so far; as they arrive, call wiki_cache_grown. Same replacing and eviction as put.
wiki_cached *wiki_cache_put_sections(wiki_cache *c, const char *lang, const char *title, const char *display,
                                     const char *other, wiki_sections *ws);
// Update e's byte count after its parts changed.
void wiki_cache_grown(wiki_cached *e);
// The entry for (lang, title) without making it newest; NULL when absent.
wiki_cached *wiki_cache_peek(wiki_cache *c, const char *lang, const char *title);
// Forget the entry for (lang, title), if there is one.
void wiki_cache_remove(wiki_cache *c, const char *lang, const char *title);
