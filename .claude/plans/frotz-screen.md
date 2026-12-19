# Plan: Z-machine screen widget (14.28c)

## Goal

The widget that draws a Z-machine screen in a window: lower window as rewrappable
paragraphs with history, upper window as a cell grid, styles and colors, scrollbar.
No Frotz yet: driven by a demo `main` and host tests. After 14.28b.

## Decisions

modules/apps/frotz.md "Frotz (14.28)". Exact choices:
- Files: `programs/wm/frotz/zscreen.h/.c` (widget proc, painting, scroll), and the pure
  model `zscreen_text.h/.c` (no ui calls: paragraphs, wrap, history cap, grid),
  host-tested in `programs/wm/frotz/test/test_zscreen_text.c` (pattern:
  `programs/wm/player/test/`).
- Custom widget as a message proc: "Adding a widget" in `.claude/modules/apps/ui.md`.
  Theme colors for the defaults; built-in fonts 0-4 only (`ui__font_cell`).
- API (program-private; the OS layer of 14.28d is its only user):
  ```c
  typedef struct { uint8_t style; uint8_t fg, bg; } zs_pen;  // style: ZS_BOLD|ZS_ITALIC|ZS_REVERSE|ZS_FIXED; fg/bg: palette index, ZS_DEFAULT = 255
  ui_widget *zs_new(ui_widget *parent, int x, int y, int w, int h, int font);
  void zs_size(ui_widget *z, int *rows, int *cols);          // in cells, for the Z header
  int  zs_set_font(ui_widget *z, int font);                  // rewraps
  void zs_set_upper(ui_widget *z, int rows);                 // split; 0 = none
  void zs_upper_put(ui_widget *z, int row, int col, const char *utf8, zs_pen pen);
  void zs_upper_clear(ui_widget *z, zs_pen pen);
  void zs_lower_print(ui_widget *z, const char *utf8, size_t len, zs_pen pen); // '\n' ends a paragraph
  void zs_lower_clear(ui_widget *z, zs_pen pen);             // screen only: history kept above a mark
  void zs_set_input(ui_widget *z, const char *utf8, int caret); // the line being typed, after the last text; NULL = none
  void zs_to_bottom(ui_widget *z);
  ```
  Events: `UI_TERM_RESIZED`-style is not reused; emit `UI_CHANGED` when rows/cols
  change (resize or font), so the OS layer updates the header.
- Model: paragraphs are UTF-8 runs with a pen each; wrapping is at spaces (a word longer
  than the line breaks at the character); history is counted in wrapped lines at the
  current width, cap 2000: the oldest paragraphs drop when over. Rewrap on width
  change. The upper window covers the top rows of the lower window's screen area (the
  Z-machine spec: it overlays, the lower window text under it is hidden, not moved).
- Painting: one draw per run of equal pen; bold and italic as `ui_view`
  (`sdk/ui/view/ui_view.c:394`, copy the technique, the helper is private); reverse
  swaps fg/bg; `ZS_FIXED` draws as normal. Colors: the pen's palette index, or the theme's
  text/background for `ZS_DEFAULT`.
- Scrolling: a `ui_scroll` bar on the right of the lower part (fixed width, always
  shown), wheel 3 lines, PgUp/PgDn a page (keys only when not consumed by input: the
  widget handles PgUp/PgDn itself and passes others up); `zs_to_bottom` and any
  `zs_lower_print` while at the bottom keep it there; printing while scrolled back
  does not move the view.
- v3 status line: the OS layer draws it as upper row 0 with `ZS_REVERSE`; nothing
  special in the widget.

## Steps

1. `zscreen_text.[ch]` + host test (below).
2. `zscreen.[ch]`: proc, paint, scrollbar, keys, resize.
3. A temporary demo: `frotz` built as a window that fills both windows with sample
   text (styles, colors, a long paragraph, 3000 lines to hit the cap), resizable,
   View > Font. 14.28d replaces its `main`. Build entry in `kernel/main/rom.cmake` if
   the default glob does not cover it (it should: `programs/wm/frotz/*.c`).
4. Board: `frotz &` with the WM opens a window titled "Frotz" (`frotz.t`, the WM part of
   the battery; pattern: an existing window test such as `imgview.t`).
5. Module file: Code map gets `zscreen*`, the demo. COVERAGE: "Checks by hand": styles,
   rewrap on resize, scrollbar at 2000 lines.

## Tests

`test_zscreen_text.c`: a short paragraph wraps at the last space; a word longer than
the width breaks at the character; UTF-8 not split inside a character; pens kept across
the wrap; rewrap at a smaller and larger width gives the same text; the 2001st line
drops the oldest paragraph (whole paragraphs only; a single paragraph longer than the
cap keeps its last 2000 lines); `zs_lower_clear` keeps history; width 1 and empty text
do not crash. Board: `frotz.t` (window opens).

## Docs

None yet (the page comes with 14.28d/e); the Code map.

## Open

OPEN_QUESTIONS "Frotz (14.28)" (history cap in lines).
