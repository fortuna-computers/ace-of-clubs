# 16.42 The terminal's inset stays inside the scroll bar

## Goal
With an inset set in `term` (Settings, `inset_h` / `inset_v`), the scroll bar now
moves left with the text, because `term` makes the inset by shrinking and moving the
whole `ui_term` widget (`programs/wm/term/term.c:270-277`), and the bar is a child at the
widget's right edge (`sdk/ui/term/ui_term.c:1035-1037`). After this task the widget
draws the inset itself, and the bar stays on the window's right edge at full height.

## Decisions
See `modules/apps/ui.md`, decision "Terminal inset in the widget (16.42)". What the
code needs beyond that entry:

- New in `sdk/ui/ui_term.h` (next to `ui_term_pixels`):
  ```c
  // Empty space between the text and the widget's edges: h pixels at the left and
  // at the right (inside the scroll bar), v at the top and the bottom (0-255 each,
  // 0 until set). Rows and columns follow, as after a resize. 0, or -1 with EINVAL.
  int ui_term_set_inset(ui_widget *t, int h, int v);
  ```
- Bad values (negative, > 255, or `t` not a terminal) return -1 with EINVAL through
  `ui__fail` and keep the old inset.
- `ui_term_pixels(t, rows, cols)` = `{ cols*cw + 2*h + UI_SCROLL_SIZE, rows*ch + 2*v }`.
- Rows = `(widget h - 2*v) / ch`, cols = `(widget w - UI_SCROLL_SIZE - 2*h) / cw`, both
  clamped to 1..MAX_CELLS as today.

## Steps
1. **Widget (`sdk/ui/term/ui_term.c`).** Add `int inset_h, inset_v` to `term`.
   - Put the grid's origin in one place: a helper (e.g. `origin(t, &x0, &y0)`) or the
     two fields, used by everything that turns cells into pixels or back. Grep
     `\* cw`, `\* ch`, `/ cw`, `/ ch` (about 20 places): `invalidate_cells`,
     `invalidate_text`, the cursor invalidation, `paint` (its damage rect `p` is
     in widget pixels: subtract the origin before dividing), `paint_row`, the cursor
     drawing, `cell_at` (subtract the origin first; it already clamps, so a click in
     the inset counts as the nearest cell, and the mouse reports use the same function).
   - `paint`'s strips: fill the whole area outside the cell grid and left of the bar
     (left inset, top inset, right of the cells including the right inset, below the
     cells including the bottom inset) in `bg` (`t->fg` while flashing, as now).
   - `text_width` stays "widget width less the bar"; `invalidate_text` keeps covering it
     all (the inset too).
   - Move the rows/cols computation out of `UI_MSG_RESIZE` into a helper taking the
     widget's size, so `ui_term_set_inset` can rerun it with the current size (emit
     `UI_TERM_RESIZED` when rows or cols change, and invalidate the widget either way).
   - The bar's placement does not change (right edge, full height).
   - `ui_term_pixels` adds the inset.
2. **Header and docs.** Declare `ui_term_set_inset` in `sdk/ui/ui_term.h`, and update the
   header comments of `ui_term_size` and `ui_term_pixels` ("less the scroll bar and the
   inset"). `doc/developer/gui/ui-term.md`: add the function to the block and give it a
   bullet, and update the `ui_term_size` / `ui_term_pixels` bullets. If the SDK
   keeps an ABI/symbol list for the ui library, add the symbol (grep
   `ui_term_set_scrollback` across `sdk/` and `kernel/` to find each list that names it).
3. **term (`programs/wm/term/term.c`).** Remove `app.back` and `back_proc`. `layout(w, h)`
   moves the terminal to `0, 0, w, h`. `inset_px` stays (cells to pixels in the
   configured font). Call `ui_term_set_inset(app.term, ix, iy)` at startup, right after
   the font is set (before `ui_term_pixels`), and in `apply_settings` before the size
   is computed. Then the non-maximized branch resizes the window to
   `ui_term_pixels(app.term, rows, cols)` with no `2 * ix` added (the widget includes the
   inset now). The initial `ui_window_new` size formula keeps its `2 * ix` (the widget
   doesn't exist yet). `ui_widget_invalidate(app.back)` goes away (`ui_term_set_colors`
   repaints). `doc/user/apps/gui/term.md`: the inset text (line ~31) can say the scroll
   bar stays at the window's edge. Only that.
4. **Module file.** `modules/apps/ui.md`'s Code map needs no new file. Nothing else.

## Tests
Host tests in `sdk/ui/test/test_ui_term.c` (`make test` in `kernel/`), alongside
`test_size` and `test_strips`. They use the 7x14 font and the paint log (`log_has`):
- `ui_term_pixels` with an inset of 5, 3: `{ 80*7 + 10 + UI_SCROLL_SIZE, 25*14 + 6 }`.
- Setting an inset on a widget of fixed size: rows and cols shrink, `UI_TERM_RESIZED` is
  sent once. Setting the same inset again sends nothing.
- The bar is at `x = widget w - UI_SCROLL_SIZE`, `y = 0`, with height = widget h,
  with and without an inset (`ui_widget_rect` on the bar: reach it as the widget's
  child, or check that the paint log has no text drawn over its column).
- Text "hello" written with inset 5, 3 is painted at `5,3` (`text 5,3 ...`).
- The strips: left (`rect 0,0 5x...`), top, and right/bottom fills in `c0`, and in
  the fg color while a visual bell flashes, if the existing tests already drive a flash.
- A left press at `(1, 1)` (inside the inset) then a release at the first cell of
  row 0 selects from cell 0,0. A press right of the last cell (in the right inset)
  counts as the last column.
- With mouse reports on, a press in the left inset reports column 1 (the nearest cell).
- `ui_term_set_inset(t, -1, 0)`, `(t, 0, 256)` and a non-terminal widget: -1 and EINVAL.
  The inset is unchanged afterwards (rows/cols the same).
- The existing tests still pass unchanged (default inset 0).

Board: `make board-test BOARD_TEST_ARGS="term"` (in `kernel/`, after `source load-esp32.sh`)
if a `term.t` exists. Its look is Andre's check by hand: add to `.claude/COVERAGE.md`
"Checks by hand": "term with Side inset 2 and Top inset 1: the scroll bar stays at the
window's right edge, full height; empty space on all four sides of the text."

## Docs changed
- `doc/developer/gui/ui-term.md` (new function, size rules).
- `doc/user/apps/gui/term.md` (one line on the inset).

## Open
Nothing.
