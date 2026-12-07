// gopher: the pages one can go back to, pure.
#pragma once
#include <stddef.h>

#include "gopher_menu.h"
#include "gopher_url.h"

#define GOPHER_HIST_MAX 32
#define GOPHER_HIST_MEM (2 * 1024 * 1024)

typedef struct {
    int line;       // menu: first line shown; text: the line at the top
    size_t off;     // text: byte offset of the row at the top
} gopher_pos_t;

typedef struct {
    gopher_url_t url;
    int sel;                // selected line, -1 for none
    gopher_pos_t pos;
    gopher_page_t *page;    // NULL once dropped for memory: fetch the URL again
} gopher_entry_t;

typedef struct {
    gopher_entry_t e[GOPHER_HIST_MAX];   // oldest first
    int n;
    size_t cap;                          // bytes of pages kept
} gopher_hist_t;

void gopher_hist_init(gopher_hist_t *h, size_t cap);
// Keep a page one leaves (the history owns page from now on; may be NULL).
// The oldest entry goes when there are GOPHER_HIST_MAX, and the oldest
// pages lose their content while the total is over the cap.
void gopher_hist_push(gopher_hist_t *h, const gopher_url_t *url, int sel, gopher_pos_t pos, gopher_page_t *page);
// The latest entry (the caller owns its page); -1 when empty.
int gopher_hist_pop(gopher_hist_t *h, gopher_entry_t *out);
void gopher_hist_clear(gopher_hist_t *h);
