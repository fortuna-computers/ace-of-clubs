// The terminal widget (task 9.3a): libvterm in a widget. The program feeds it
// what a terminal receives (ui_term_write) and sends on what it asks to
// transmit (UI_TERM_INPUT): the keys typed, and replies such as the cursor
// position report. The widget knows nothing of ptys: programs/term/ glues it
// to one; an IDE console or an SSH window can use it the same way.
//
// Compiled apart from the ui_*.c files (ACE_UI_TERM in the SDK's recipes:
// these sources, libvterm and the widget library), so programs without a
// terminal don't carry libvterm.
//
// Colors are the card's, as its own terminal mode: the 16 ANSI colors on the
// 16-color palette (bold as bright), 256 colors and RGB to the nearest.
// The widget takes every key (Tab, Enter, Esc, Shift+F10 too) and focuses on a
// click. Its font is the widget's (ui_widget_set_font); after changing it,
// resize the widget to ui_term_pixels so rows and columns follow.
#pragma once

#include "ui.h"

typedef struct {
    const char *bytes;
    size_t len;
} ui_term_data;

// A terminal of rows x cols cells in the widget's font (0: 25 x 80), at x, y
// in parent. NULL and errno on failure (logged).
ui_widget *ui_term_new(ui_widget *parent, int x, int y, int rows, int cols);

// Feed bytes from the program (escape sequences and text). 0, or -1 and errno.
int ui_term_write(ui_widget *t, const void *bytes, size_t len);

// Rows and columns now: they follow the widget's size (whole cells; the
// strip left over is painted in the background color), and
// UI_TERM_RESIZED says when they change.
void ui_term_size(ui_widget *t, int *rows, int *cols);

// Pixel size of rows x cols cells in t's font (to size a window or the widget).
ui_size ui_term_pixels(ui_widget *t, int rows, int cols);

// The default foreground and background, card palette numbers 0-15 (white on
// black until set).
int ui_term_set_colors(ui_widget *t, int fg, int bg);
