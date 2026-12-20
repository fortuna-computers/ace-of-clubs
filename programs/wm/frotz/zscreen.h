// zscreen: the widget that draws a Z-machine screen (14.28c). The lower window is text that
// rewraps with history and a scrollbar; the upper window is a grid of cells over the top rows.
// Program-private: the OS layer of `frotz` (14.28d) is its only user. The text model is in
// zscreen_text.h (host-tested); this file is the ui side.
#ifndef ZSCREEN_H
#define ZSCREEN_H

#include <stddef.h>

#include "ui.h"
#include "ui_theme.h"
#include "zscreen_text.h"

// A screen at x, y of parent, w x h pixels, in a built-in font 0-4. The widget takes the
// keyboard focus (UI_FOCUSABLE) and handles PgUp and PgDn; other keys bubble up. NULL and
// errno on failure. UI_CHANGED (arg NULL) is emitted when rows or columns change (resize or
// font), so the OS layer can update the Z header.
ui_widget *zs_new(ui_widget *parent, int x, int y, int w, int h, int font);

// Every key press the widget does not use itself (Page Up and Down scroll) goes to cb first;
// it returns nonzero when it took the key. cb NULL removes it.
typedef int (*zs_key_cb)(const ui_key *k, void *user);
void zs_on_key(ui_widget *z, zs_key_cb cb, void *user);

// The whole screen in cells (the lower window's scrollbar column excluded).
void zs_size(ui_widget *z, int *rows, int *cols);
// 0, or -1 and errno (EINVAL: not a font 0-4). Rewraps.
int zs_set_font(ui_widget *z, int font);

// Draws with a text theme (ui_theme.h): the default text and background colors, the selection
// colors, the font, the margin around the text, spacing under every row, and the colors for the
// bold and italic styles (when the theme has them; a color the story set stays). Rewraps; emits
// UI_CHANGED when the rows or columns change. 0, or -1 with EINVAL.
int zs_set_theme(ui_widget *z, const ui_text_theme *t);

// The upper window: its height in rows (0: none), drawn over the top of the screen; the lower
// window is the rows below it. The grid keeps what overlaps when the height changes. Asking for
// more rows than the screen has draws only those that fit.
void zs_set_upper(ui_widget *z, int rows);
// UTF-8 at (row, col) rightward, one cell a character, clipped at the edge.
void zs_upper_put(ui_widget *z, int row, int col, const char *utf8, zs_pen pen);
void zs_upper_clear(ui_widget *z, zs_pen pen);

// Text for the lower window; '\n' ends a paragraph. Batch the calls (a word or a string, not a
// character at a time): each one rewraps the open paragraph. The view stays at the bottom when
// it was there, and does not move when the user has scrolled back.
void zs_lower_print(ui_widget *z, const char *utf8, size_t len, zs_pen pen);
// Clears the screen, not the history: the old text stays above and can be scrolled back to.
// The pen's background fills the lower window.
void zs_lower_clear(ui_widget *z, zs_pen pen);
// The line being typed, shown after the last text, with a caret at byte offset `caret`.
// "" is an empty line being read: no text, only the caret. NULL removes the line and the caret.
// The caret is an underline that blinks while the widget has the focus. A non-empty line brings
// the view to the bottom.
void zs_set_input(ui_widget *z, const char *utf8, int caret);
void zs_to_bottom(ui_widget *z);

// Selection (14.28f): drag in the lower window, double-click a word. The selected text goes to
// the window manager's clipboard when the mouse is released. This copies it again (Edit > Copy);
// nonzero when there was a selection and it was copied. The upper window is not selectable.
int zs_copy(ui_widget *z);

#endif
