// gopher: the page on screen: drawing it and moving through it.
#pragma once
#include "gopher_hist.h"
#include "gopher_menu.h"
#include "gopher_url.h"

typedef struct {
    gopher_url_t url;
    gopher_page_t *page;     // never NULL
    gopher_parse_t kind;     // GOPHER_PARSE_MENU or GOPHER_PARSE_TEXT
    int sel;                 // menu: the selected line, -1 for none
    gopher_pos_t pos;        // menu: pos.line is the top line; text: the top row
    int valid;               // a page was really fetched (not the empty start page)
} gopher_view_t;

// The cursor on the first item and the top of the page.
void view_home(gopher_view_t *v);
// Move by n lines (negative: up). A menu's cursor skips what cannot be opened.
void view_move(gopher_view_t *v, int n);
void view_page(gopher_view_t *v, int dir);      // one screen up (-1) or down (1)
void view_edge(gopher_view_t *v, int end);      // the top (0) or the bottom (1)
// Look for needle after the cursor (the top, in a text), wrapping around;
// 1 and the view moved when found.
int view_find(gopher_view_t *v, const char *needle);
// Draw the page rows (between the title and the status line).
void view_draw(const gopher_view_t *v);
