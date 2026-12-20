// wiki_hist: the articles a tab has shown, with a cursor on the current one. Pure.
#pragma once
#include <stdbool.h>

#include "wiki_api.h"

#define WIKI_HIST_MAX 50

typedef struct {
    char lang[WIKI_LANG_MAX];
    char title[WIKI_TITLE_MAX];
    char anchor[WIKI_TITLE_MAX];   // scrolled to after layout when set
    int scroll;                    // where the article was left (pixels)
    bool search;                   // a results page: title is the query, not an article
} wiki_entry;

typedef struct {
    wiki_entry e[WIKI_HIST_MAX];   // oldest first
    int n;
    int cur;                       // index of the current entry; -1 when empty
} wiki_hist;

void wiki_hist_init(wiki_hist *h);
// A new article after the current one: the forward part is dropped, and with WIKI_HIST_MAX
// entries the oldest goes. Becomes the current entry.
void wiki_hist_push(wiki_hist *h, const char *lang, const char *title, const char *anchor);
// The current entry, NULL when empty.
wiki_entry *wiki_hist_cur(wiki_hist *h);
// The entry delta places away from the current one (-1 back, 1 forward), NULL when none.
wiki_entry *wiki_hist_peek(wiki_hist *h, int delta);
// Move the cursor by delta; 0, or -1 when there is no such entry.
int wiki_hist_go(wiki_hist *h, int delta);
