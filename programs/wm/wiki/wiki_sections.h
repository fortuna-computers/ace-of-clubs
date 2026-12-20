// wiki_sections: an article loaded section by section (17.15f). The outline from the API's
// section list gives the parts: the lead (part 0) and each level-2 section, whose HTML arrives
// when it is asked for. The page the view shows is built from the parts loaded so far, with a
// placeholder paragraph (a link "#wiki-load-N") for each missing one. Pure: no I/O.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#include "wiki_api.h"

typedef struct {
    char *heading;     // the level-2 heading's text (NULL for the lead)
    char *anchor;      // its id (NULL for the lead)
    int index;         // the API's section number, for `section=N` (0 for the lead)
    char *html;        // cleaned HTML, NULL while not loaded (owned)
    size_t len;
    bool failed;       // the last try to load it failed: not retried by scrolling
} wiki_part;

typedef struct {
    int level;         // 2 and up
    char *text;
    char *anchor;
    int part;          // the part that holds the heading
} wiki_outline_entry;

typedef struct {
    wiki_part *part;           // [0] is the lead
    int nparts;
    wiki_outline_entry *outline;
    int noutline;
} wiki_sections;

// The parts and the outline from an article's API sections: only level-2 entries (with an
// index above 0, i.e. of the article itself) make parts; sections that wiki_clean drops
// (References, ...) and their subsections are left out of both. NULL on out of memory.
wiki_sections *wiki_sections_new(const wiki_section *s, int n, const char *lang);
void wiki_sections_free(wiki_sections *ws);

// Part i's HTML (the cache hands over ownership; replaces a copy loaded before). 0, or -1 for a
// bad i.
int wiki_sections_set(wiki_sections *ws, int i, char *html, size_t len);

bool wiki_sections_loaded(const wiki_sections *ws, int i);
// How many parts are not loaded; the first one that is not (-1 when all are) in *first.
int wiki_sections_missing(const wiki_sections *ws, int *first);
// Bytes of HTML held (the cache's accounting).
size_t wiki_sections_bytes(const wiki_sections *ws);

// The page: the lead, then for each section its HTML, or its heading with a "Load section" link
// while missing. malloc'd, NUL-terminated; NULL on out of memory.
char *wiki_sections_html(const wiki_sections *ws, size_t *len);

// "#wiki-load-N" (a placeholder's link) -> N; -1 for any other text.
int wiki_sections_link(const char *href);
// The part that owns the heading with this anchor (an outline entry's); -1 when none.
int wiki_sections_part_of(const wiki_sections *ws, const char *anchor);
