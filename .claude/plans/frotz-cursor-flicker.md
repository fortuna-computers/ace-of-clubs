# Plan: Frotz shows a cursor and stops flickering (18.9.1, 18.9.2)

Two tasks, each its own commit. Delete this file with the second.

## Facts (checked)

- The window is `programs/wm/frotz/`: `zui.c` (window, menus), `zscreen.c` / `zscreen_text.c`
  (the screen model and the widget that draws it), `zos_input.c` (the Frotz OS input calls).
- `os_read_key(int timeout, int cursor)` ignores `cursor` (`zos_input.c:135-137`); no code
  draws a cursor.
- `invalidate_lower` (`zscreen.c:60-64`) invalidates the whole lower window, from the first
  lower row to the bottom; it is called on every change (`zscreen.c:78,289,301,346,361,378`),
  so each typed key repaints the whole story text. App windows are single-buffered
  (OPEN_QUESTIONS "GUI flicker (16.28)"): a full repaint shows as flicker.
- `sdk/ui` scrolls by moving pixels (`ui__scroll_area`, STATUS 16.28) and repaints less;
  the `ui_view` and `ui_area` code show how they limit invalidation.

## 18.9.1 A cursor

1. While Frotz waits for input (`os_read_line`, and `os_read_key` when `cursor` is true), the
   widget draws a cursor at the input position: a block (or underline) one cell wide in the
   text color, blinking with the same period as `ui_area`'s caret (grep its timer), hidden while
   not focused. The screen model keeps the input column/row; the widget invalidates only the
   cursor cell when it blinks or moves.
2. Host test: the model reports the cursor cell after text output and after a line is entered;
   no cursor when not reading.
3. Docs: none (behavior expected). Hand check (COVERAGE): the cursor shows and blinks at the
   prompt, moves with typing and Backspace.

## 18.9.2 Flicker while typing and selecting

1. Measure first: count the invalidated area per key press (a debug log behind an
   environment variable, removed after) to confirm the whole lower window repaints.
2. Typing: invalidate only the cells that changed (the edited input line from the edit point
   to its end); new output: invalidate the new lines; scrolling: `ui__scroll_area` (move the
   pixels, paint the uncovered rows) instead of a full invalidate.
3. Selecting: on a drag, invalidate only the rows whose selection state changed (old range
   XOR new range), as `ui_view` does.
4. Keep `invalidate_lower` for real full changes (window resize, erase window, theme change).
5. Host test: the pure part that turns (old state, new state) into dirty rows: one key ->
   one row; a scroll -> the scroll plus the new row; selection growing by one row -> that row.
6. Hand check (COVERAGE): typing a long command and dragging a selection over a full screen
   show no visible flicker.
