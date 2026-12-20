// wiki_tabs: the window's tabs. Each tab has its own language, history and page; the list keeps
// them in order with one shown. Pure: the window (wiki.c) owns the view and the fetches.
#pragma once
#include <stdbool.h>

#include "wiki_hist.h"

#define WIKI_TABS_MAX 8

// What a tab's page is.
typedef enum { K_NONE, K_ARTICLE, K_SEARCH } wiki_page_kind;

// How an article that arrives joins the history; NAV_SHOW leaves it alone (the tab is being
// shown again, from the cache or the network).
typedef enum { NAV_NEW, NAV_BACK, NAV_FORWARD, NAV_SHOW } wiki_nav;

typedef struct {
    int id;                       // 1..255, never two live tabs with the same one (it rides in fetch tags)
    char lang[WIKI_LANG_MAX];
    wiki_hist hist;
    wiki_page_kind kind;
    char title[WIKI_TITLE_MAX];   // the page shown, or the one being opened ("" for an empty tab)
    char other[WIKI_TITLE_MAX];   // the article's title in the other language, "" when none
    // The page being fetched for this tab, if loading.
    bool loading;
    unsigned seq;                 // bumped for each ask; an answer with another seq is stale
    wiki_entry want;
    wiki_nav nav;
    long long t_start;            // ms, when it was asked for
    // Section-by-section loading (17.15f): the article in the cache (language, title) whose parts
    // this tab loads; the part being fetched and the part asked for next (both part + 1, 0: none);
    // the heading to scroll to when that part arrives.
    char sec_lang[WIKI_LANG_MAX];
    char sec_title[WIKI_TITLE_MAX];
    int sec_busy, sec_want;
    char sec_anchor[WIKI_TITLE_MAX];
    struct {                      // the last article's timing line
        long long fetch, json, clean;
        size_t raw, cleaned;
        bool cached;
    } tm;
} wiki_tab;

typedef struct {
    wiki_tab *t[WIKI_TABS_MAX];   // left to right
    int n;
    int cur;                      // the shown one; -1 when empty
    int last_id;
} wiki_tabs;

void wiki_tabs_init(wiki_tabs *ts);
void wiki_tabs_free(wiki_tabs *ts);
// A new empty tab at index (0..n; the end when out of range) with language lang; it does not
// become the shown one unless the list was empty. NULL and ENOSPC at WIKI_TABS_MAX tabs.
wiki_tab *wiki_tabs_add(wiki_tabs *ts, int index, const char *lang);
// The shown tab, NULL when empty.
wiki_tab *wiki_tabs_shown(wiki_tabs *ts);
// Make index the shown one; 0, or -1 for a bad index.
int wiki_tabs_select(wiki_tabs *ts, int index);
int wiki_tabs_index(const wiki_tabs *ts, const wiki_tab *t);   // -1 when not in the list
wiki_tab *wiki_tabs_find(wiki_tabs *ts, int id);               // NULL when none (a closed tab)
// Close the tab at index. When it was the shown one, its right neighbour becomes shown, else
// its left. Returns the index now shown, -1 when no tab is left, -2 for a bad index.
int wiki_tabs_close(wiki_tabs *ts, int index);
// The index delta places from the shown one, wrapping around (-1 previous, 1 next); -1 when empty.
int wiki_tabs_step(const wiki_tabs *ts, int delta);
