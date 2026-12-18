// The Organize Bookmarks dialog (task 17.2e1), over the bookmark list of <bookmarks.h>.
// Compiled apart from the ui_*.c files (ACE_UI_BM in the SDK's recipes: this dialog,
// bookmarks.c and the widget library), so a program without bookmarks doesn't link it.
#ifndef UI_BOOKMARKS_H
#define UI_BOOKMARKS_H

#include "bookmarks.h"
#include "ui.h"

// A modal "Organize Bookmarks" dialog over owner (title: NULL means "Organize Bookmarks").
// It lists the bookmarks' titles (the URL when a title is empty) with the buttons Open,
// Rename..., Move Up, Move Down, Delete and Close. It edits list in place and saves it to path
// after each change; a failed save shows an error box naming path and the error, and the
// change stays in memory. The owner can't tell whether anything changed: rebuild its menu after
// the call, whatever the result.
// Returns the index picked with Open (or by a double click or Enter on a row), -1 on Close or
// Esc, or -1 and errno when the dialog could not be built or the loop ended (ECANCELED).
int ui_bookmarks_run(ui_window *owner, const char *title, bm_list *list, const char *path);

#endif
