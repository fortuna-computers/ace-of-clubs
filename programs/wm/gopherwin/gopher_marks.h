// gopher_marks.h: the Bookmarks menu of the Gopher window (17.1f): the list in $HOME/.gopher-bookmarks
// and the dialogs around it. The window keeps the menu ids and what a pick does.
#ifndef GOPHER_MARKS_H
#define GOPHER_MARKS_H

#include <stdbool.h>
#include <stddef.h>

#include "bookmarks.h"
#include "ui.h"
#include "wm_proto.h"

#define MARKS_MENU_MAX 30   // bookmarks listed in the menu

// Loads the file once. false (and one line on stderr) without a usable HOME: the bookmark
// items stay dim. A load error is logged and leaves an empty list.
bool marks_load(void);
bool marks_usable(void);

// Appends the menu's bookmark items (at most MARKS_MENU_MAX, then "More..." with id more_id)
// to out, ids first_id + i; labels live in marks' own buffers until the next call. Returns
// how many items were written (out holds MARKS_MENU_MAX + 1).
int marks_menu_items(wm_menu_item *out, int first_id, int more_id);

// The URL of bookmark i, or NULL.
const char *marks_url(int i);

// Asks for a title (initial: the default one, see marks_default_title) and saves the bookmark for
// url. Shows its own errors.
void marks_add(ui_window *owner, const char *url, const char *initial);

// The default title for url: link_text when it is not empty, else url without "gopher://";
// cut at BM_TITLE_MAX at a UTF-8 boundary. Pure.
void marks_default_title(const char *url, const char *link_text, char *out, size_t size);

// The Organize dialog: the index to open, or -1.
int marks_organize(ui_window *owner);

#endif
