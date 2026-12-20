# ui_term.h

The terminal widget: libvterm (Paul Evans, MIT; in `sdk/vterm/`) in a widget. The program
feeds it what a terminal receives (`ui_term_write`: text and escape sequences),
and it sends on what the terminal asks to transmit (the `UI_TERM_INPUT` event:
the keys typed, and replies such as the cursor position report). The widget knows
nothing about pseudo-terminals: the `term` program
([term](../../user/apps/gui/term.md)) glues it to a pty; an IDE console or an SSH
window can use it the same way.

It is apart from the other widgets: use the [shared library](../shared-libraries.md)
`uiterm` (`/sys/lib/libuiterm.so.1`, with libvterm; `USES uiterm`), or build it
in with `$(ACE_UI_TERM)` (make) or `${ACE_UI_TERM}` (CMake), which bring
libvterm and the widget library, so
programs without a terminal do not carry libvterm. Build such a program with `-w`
(libvterm's code warns under `-Wall -Wextra`). libvterm allocates with the
program's `malloc`, about 75 bytes a cell (both screens): a 25 x 80 terminal costs
about 147 KB, and 50 x 160 about 583 KB.

Colors are the card's, as in its own terminal mode: the 16 ANSI colors on the
16-color palette (bold as bright); 256 colors and RGB go to the nearest. The
widget takes every key (Tab, Enter, Esc, Shift+F10 too) and focuses on a click.
Its font is the widget's (`ui_widget_set_font`); after changing it, resize the
widget to `ui_term_pixels` so rows and columns follow.

**Mouse and clipboard.** A drag, or a double-click on a word, selects, and
releasing copies to the clipboard. The middle button and Ctrl+Shift+V paste,
Ctrl+Shift+C copies, and the right button opens a menu: Copy, Paste, Select All,
Clear Scrollback. When the program asks for mouse reports the mouse goes to it
instead, except with Shift held.

## Functions

```c fragment
typedef struct { const char *bytes; size_t len; } ui_term_data;

ui_widget *ui_term_new(ui_widget *parent, int x, int y, int rows, int cols);
int ui_term_write(ui_widget *t, const void *bytes, size_t len);
void ui_term_size(ui_widget *t, int *rows, int *cols);
ui_size ui_term_pixels(ui_widget *t, int rows, int cols);
int ui_term_set_inset(ui_widget *t, int h, int v);
int ui_term_set_scrollback(ui_widget *t, int lines);
void ui_term_clear_scrollback(ui_widget *t);
int ui_term_set_colors(ui_widget *t, int fg, int bg);
int ui_term_set_theme(ui_widget *t, const ui_text_theme *th);
int ui_term_set_cursor(ui_widget *t, int color, int shape, bool blink);
```

- `ui_term_new` makes a terminal of `rows` x `cols` cells in the widget's font
  (0: 25 x 80). `NULL` and `errno` on failure (logged).
- `ui_term_write` feeds bytes from the program. 0, or -1 with `errno`.
- `ui_term_size` gives the rows and columns now. They follow the widget's size
  less the scroll bar and the inset (whole cells; the strip left over is painted in the
  background color), and `UI_TERM_RESIZED` says when they change.
- `ui_term_pixels` gives the pixel size of `rows` x `cols` cells in the widget's
  font plus the inset and the scroll bar, to size a window or the widget.
- `ui_term_set_inset` sets empty space around the text: `h` pixels at the left and at
  the right (inside the scroll bar, which stays on the widget's right edge at full
  height) and `v` at the top and the bottom, 0 to 255 each (0 until set), painted in
  the background color. Rows and columns follow. A click in the inset counts as the
  nearest cell. 0, or -1 with `EINVAL` (the old inset stays).
- `ui_term_set_scrollback` sets how many lines that scrolled off the top of the main
  screen are kept (default 1000; 0 keeps none; at most 100000). The widget's right
  edge is a scroll bar; Shift+PgUp, Shift+PgDn, Shift+Up, Shift+Down and the wheel
  scroll, and any output or key sent to the program snaps back to the bottom.
- `ui_term_clear_scrollback` throws it away.
- `ui_term_set_colors` sets the default foreground and background (palette
  numbers 0 to 15; white on black until set).
- `ui_term_set_theme` draws with a [text theme](ui-theme.md): `fg` and `bg` as
  `ui_term_set_colors`, `sel_fg` and `sel_bg` for the selection (instead of inverting), `font`,
  `margin` as the inset on all four sides, `spacing` as extra pixels under every row (the grid
  of rows and columns follows, as after a resize), and, when `bold` is a color, bold text on
  the default foreground in that color (not the bright variant; an ANSI color the program
  chose stays as it is). The ANSI colors, the cursor and italic are not themed. `NULL` turns
  the selection and spacing back to the defaults; colors, font and inset stay as they were.
  0, or -1 with `EINVAL`.
- `ui_term_set_cursor(t, color, shape, blink)` sets the default cursor: color 0 to 15
  (lime, 6, until set), shape `UI_TERM_CURSOR_BLOCK`, `_UNDERLINE` or `_BAR`, and
  blink. A program can still change the shape and blink (DECSCUSR). Returns 0, or -1
  with `EINVAL`.

## Events

| Event | When (`arg`) |
|---|---|
| `UI_TERM_INPUT` | bytes for the program (`ui_term_data *`) |
| `UI_TERM_RESIZED` | rows or columns changed (read `ui_term_size`) |
| `UI_TERM_TITLE` | the program set a title (`const char *`, UTF-8) |
| `UI_TERM_CLICK` | Ctrl+left-click on a cell (Ctrl+Shift while the program has the mouse): `const ui_term_click *` with `line` (the clicked row as UTF-8, trailing blanks dropped; a scrollback row when scrolled back), `len` and `col` (the cell's byte offset in `line`, `len` past the text). Valid during the callback; no selection starts |
| `UI_TERM_BELL` | a BEL arrived (the widget flashes the screen; the sound is the program's: [`term`](../../user/apps/gui/term.md) calls `ace_beep`) |

## Example

A terminal window that echoes what is typed:

```c
#include <string.h>
#include <ui_term.h>

static void on_input(ui_widget *t, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    const ui_term_data *d = arg;
    for (size_t i = 0; i < d->len; i++) {
        char c = d->bytes[i];
        if (c == '\r')
            ui_term_write(t, "\r\n", 2);
        else
            ui_term_write(t, &c, 1);
    }
}

int main(void)
{
    if (ui_init() < 0)
        return 1;
    ui_window *win = ui_window_new("Echo", 100, 100, 0);
    ui_widget *t = ui_term_new(win, 0, 0, 10, 40);
    ui_size px = ui_term_pixels(t, 10, 40);
    ui_widget_move(t, 0, 0, px.w, px.h);
    ui_on(t, UI_TERM_INPUT, on_input, NULL);
    ui_term_write(t, "Type something:\r\n", 17);
    ui_run();
    ui_exit();
    return 0;
}
```
