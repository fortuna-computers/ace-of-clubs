// The terminal widget (task 9.3a): libvterm in a widget. The program feeds it
// what a terminal receives (ui_term_write) and sends on what it asks to
// transmit (UI_TERM_INPUT): the keys typed, and replies such as the cursor
// position report. The widget knows nothing of ptys: programs/wm/term/ glues it
// to one; an IDE console or an SSH window can use it the same way.
//
// Compiled apart from the ui_*.c files (ACE_UI_TERM in the SDK's recipes:
// these sources, libvterm and the widget library), so programs without a
// terminal don't carry libvterm.
//
// Colors are the card's, as its own terminal mode: the 16 ANSI colors on the
// 16-color palette (bold as bright), 256 colors and RGB to the nearest.
// The mouse selects (a drag, or a double-click on a word; releasing copies to
// the clipboard), the middle button and Ctrl+Shift+V paste, Ctrl+Shift+C
// copies, and the right button opens a Copy / Paste / Select All / Clear
// Scrollback menu (UI_MSG_EDIT, ui_widget_edit, work as in a text area). When
// the program asks for mouse reports the mouse goes to it instead, except with
// Shift held.
// The widget takes every key (Tab, Enter, Esc, Shift+F10 too) and focuses on a
// click. Its font is the widget's (ui_widget_set_font); after changing it,
// resize the widget to ui_term_pixels so rows and columns follow.
#pragma once

#include "ui.h"

typedef struct {
    const char *bytes;
    size_t len;
} ui_term_data;

// UI_TERM_CLICK: a Ctrl+left-click on a cell (Ctrl+Shift while the program has the
// mouse). line is the clicked row's text as UTF-8, trailing blanks dropped (a row of
// the scrollback when scrolled back); col is the clicked cell's byte offset in it
// (len when the click is past the text). Valid only during the callback. The click
// starts no selection.
typedef struct {
    const char *line;
    size_t len;
    int col;
} ui_term_click;

// A terminal of rows x cols cells in the widget's font (0: 25 x 80), at x, y
// in parent. NULL and errno on failure (logged).
ui_widget *ui_term_new(ui_widget *parent, int x, int y, int rows, int cols);

// Feed bytes from the program (escape sequences and text). 0, or -1 and errno.
int ui_term_write(ui_widget *t, const void *bytes, size_t len);

// Rows and columns now: they follow the widget's size less the scrollbar and
// the inset (whole cells; the strip left over is painted in the background color), and
// UI_TERM_RESIZED says when they change.
void ui_term_size(ui_widget *t, int *rows, int *cols);

// Pixel size of rows x cols cells in t's font, the inset and the scrollbar (to
// size a window or the widget).
ui_size ui_term_pixels(ui_widget *t, int rows, int cols);

// Empty space between the text and the widget's edges: h pixels at the left and
// at the right (inside the scroll bar), v at the top and the bottom (0-255 each,
// 0 until set). Rows and columns follow, as after a resize. 0, or -1 with EINVAL.
int ui_term_set_inset(ui_widget *t, int h, int v);

// Scrollback: the rows that scrolled off the top of the main screen (not the
// alternate screen's), up to lines of them (default 1000, 0 keeps none, at
// most 100000). The widget's right edge is a scrollbar of UI_SCROLL_SIZE
// pixels; Shift+PgUp/PgDn/Up/Down and the wheel scroll, and any output or key
// sent to the program snaps back to the bottom. Shrinking drops the oldest.
int ui_term_set_scrollback(ui_widget *t, int lines);
// Throws the scrollback away.
void ui_term_clear_scrollback(ui_widget *t);

// The default foreground and background, card palette numbers 0-15 (white on
// black until set).
int ui_term_set_colors(ui_widget *t, int fg, int bg);

// Draws with a text theme (ui_theme.h): default text and background colors (set_colors), the
// selection colors, the font, the margin as the inset (px, all four sides), spacing as extra
// pixels under every row (the grid follows, as after a resize), and bold text on the default
// foreground in the theme's bold color when it has one (else the usual bright variant). The ANSI
// colors, the cursor and italic stay as they are. The widget copies what it needs. NULL: the
// selection inverts again and rows have no spacing (colors, font and inset stay as set). 0, or
// -1 with EINVAL.
int ui_term_set_theme(ui_widget *t, const ui_text_theme *th);

enum { UI_TERM_CURSOR_BLOCK, UI_TERM_CURSOR_UNDERLINE, UI_TERM_CURSOR_BAR };
// The default cursor: color 0-15 (lime, 6, until set), shape UI_TERM_CURSOR_*
// and blink (block, blinking). A program can still change the shape and blink
// with DECSCUSR. Returns 0, or -1 with EINVAL.
int ui_term_set_cursor(ui_widget *t, int color, int shape, bool blink);
