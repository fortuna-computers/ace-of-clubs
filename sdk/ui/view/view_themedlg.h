// The text theme dialog's private declarations (ui_view.h has the public ui_theme_dialog_run).
#pragma once

#include "ui.h"
#include "ui_theme.h"

// ---- view_themedlg.c / view_themeedit.c (task 18.7.1c): the text theme dialog and its editor ----
// A preview ui_view (a short Markdown sample) at x, y in parent; NULL and errno on failure.
ui_widget *ui__theme_preview_new(ui_widget *parent, int x, int y, int w, int h);
// A whole decimal number lo..hi in text (blanks around it allowed): 0 and *out, or -1.
int ui__theme_int(const char *text, int lo, int hi, int *out);
// Asks for a name (an input box; a built-in theme's name is refused, an existing one of yours
// asks before it is replaced) and saves *t under it: *t's name becomes it. UI_ID_OK,
// UI_ID_CANCEL, or -1 and errno (also shown in a message box).
int ui__theme_save_as(ui_window *owner, ui_text_theme *t);
// The editor: colors, font, margin and spacing of *t with a live preview; Save writes *t (yours
// only), Save as... asks a name. UI_ID_OK: *t holds the saved theme; else *t is untouched.
int ui__theme_edit_run(ui_window *owner, ui_text_theme *t);
