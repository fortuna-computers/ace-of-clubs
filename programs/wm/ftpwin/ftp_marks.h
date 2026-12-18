// ftp_marks.h: the Bookmarks menu of the FTP window (17.2e2): the list in $HOME/.ftp-bookmarks
// and the dialogs around it. The window keeps the menu ids and what a pick does.
#ifndef FTP_MARKS_H
#define FTP_MARKS_H

#include <stdbool.h>
#include <stddef.h>

#include "ftp_url.h"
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

// Asks for a title (initial from the URL) and saves the bookmark for u. Shows its own errors.
void marks_add(ui_window *owner, const ftp_url_t *u);

// The Organize dialog: the index to open, or -1.
int marks_organize(ui_window *owner);

#endif
