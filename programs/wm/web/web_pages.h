// web_pages: the pages the history can show again at once (task 17.5e1). Each entry is tied to
// a history entry by its id and holds the page as it arrived (inflated body, type, charset,
// final URL), so Back and Forward lay it out without the network. Least recently used goes
// first, by count and by bytes. Pure: no I/O, host-tested (test/test_web_pages.c).
#pragma once
#include <stddef.h>

#define WEB_PAGES_ENTRIES 10

typedef struct {
    int id;
    const char *url;            // the final URL, after redirects
    const char *type;           // lower-case media type ("" when none)
    const char *charset;        // "" when none
    const char *body;           // NUL-terminated
    size_t len;
} web_page;

typedef struct web_pages web_pages;

// Keeps at most WEB_PAGES_ENTRIES pages and budget bytes of bodies. NULL and ENOMEM on failure.
web_pages *web_pages_new(size_t budget);
void web_pages_free(web_pages *p);

// Keeps a copy of the page under id (replacing the one there), dropping the least recently used
// until it fits. 0, or -1 and errno: EFBIG (over the whole budget: not kept, and the old page
// of that id goes, as it is stale), ENOMEM.
int web_pages_put(web_pages *p, int id, const char *url, const char *type, const char *charset,
                  const char *body, size_t len);

// The page of id, or NULL. It counts as used now. Valid until the next put, drop or retain.
const web_page *web_pages_get(web_pages *p, int id);

// Drops every page whose id is not among ids[0..n) (the history's live entries).
void web_pages_retain(web_pages *p, const int *ids, int n);

// Bytes of bodies held now.
size_t web_pages_bytes(const web_pages *p);
