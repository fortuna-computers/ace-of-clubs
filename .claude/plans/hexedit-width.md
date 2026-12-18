# 16.48 hexedit opens wide enough for a full row

## Goal
`hexedit` opens its window at a fixed 520x360 (`programs/wm/hexedit/hexedit.c:382`).
A full row of the hex view needs 79 character cells. With the default font (0,
7x14) that is 79*7 + PAD 3 + BORDER 2 + UI_SCROLL_SIZE 16 = 574 px
(`sdk/ui/ui_hex.c:877`, `UI_MSG_FIT`; `ui_hex_new` uses the same width when
given w <= 0, `ui_hex.c:951-952`). So every row is cut on the right: the end of
the ASCII column and the scrollbar. Fix: open the window as wide as the view's
natural width.

## Decisions
Module entry: `modules/apps/hexedit.md` "Window width (16.48)". What the code needs:
- No new API. Measure, don't hard-code 574.

## Steps
1. In `main()` (`hexedit.c`), create the view with `w = 0`
   (`ui_hex_new(app.win, 0, 0, 0, 100)` already does), then read its width with
   `ui_widget_rect(app.view, ...)`. If that width differs from the window's
   client width, call `ui_window_resize(app.win, view_w, 360)`, before
   `relayout()`. Give the window's initial size as named constants (`WIN_W 520`
   is now only the first guess; `WIN_H 360`).
   - `ui_window_resize` asks; the size takes effect when `UI_RESIZED` comes
     (`ui.h:99-103`). `on_resized` (`hexedit.c:363`) already calls `layout`.
     `relayout()` right after still sees the old 520 width; the `UI_RESIZED`
     that follows corrects it.
   - If `ui_window_resize` fails, log it to stderr (name the size) and go on
     at the old size: the window still works.
2. Board test `test/board/hexedit.t`, "Untitled" case: also match the size on the
   `wm list` window line (`window N: client N, X,Y WxH ... "Untitled - Hex Editor"`,
   printed at `programs/wm/wm/wm.c:929`). First check whether `r.w` is the client or
   the frame width, then match the exact width (574 for the client at font 0, plus
   the frame if it is the frame). Keep the existing title regex.
3. `doc/user/apps/gui/hexedit.md`: one sentence saying the window opens wide enough
   to show a full row (offset, 16 bytes, ASCII column).
4. COVERAGE.md "Checks by hand": add "hexedit opens showing full rows and the
   scrollbar; any flash at the old width is brief".
5. Delete this plan, move 16.48 to Part 2 of `TASKS.md`.

## Tests
- `make` builds; `make test` (host) still passes (no host test for `main()`).
- Board: `BOARD_TEST_ARGS="hexedit"`; the new size check passes.

## Open
- The window may show at 520 for a moment before it grows. If that is visible, a later
  fix is to create it at the right size (a way to measure the font before a window
  exists); not done now.
