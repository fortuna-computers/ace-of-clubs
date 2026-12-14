# 9.2.18d2 Markdown view: selection in the widget, mdview and Help menus

Needs 9.2.18d1 (`md_select.c`: `ui__md_pos_at`, `ui__md_word_at`, `ui__md_frag_sel`, `ui__md_sel_text`).

## Goal
Make the Markdown view (`sdk/ui/md/ui_md.c`) selectable with the mouse, add copy and select-all by key and context menu, and give mdview and Help an Edit menu.

## Decisions
See `modules/apps/markdown.md` "Selection and copy (9.2.18d)". It sets the mouse rules (drag, link press with a 4 px threshold, double-click word, Shift+click, 50 ms autoscroll), the keys, the look, the lifetime, the 64 KB `EFBIG` limit, the context menu, the absence of new public API and the program menus. What the code also needs:
- Widget state added to `md` in `ui_md.c`:
  - `uint32_t anchor, end` (the selection is `[min, max)`; `anchor == end`: none)
  - `bool dragging`, `bool by_word`, `uint32_t word_from, word_to` (the double-clicked word)
  - `int press_x, press_y` (for the 4 px threshold on links)
  - `int scroll_timer` (-1: none)
  - `bool own_menu` (as `ui_hex.c`)
- Copy uses `ui__md_sel_text` then `ui_clip_set_text`. On `EFBIG` or `ENOMEM`, log with `ui__fail` and return -1 from `UI_MSG_EDIT`.
- `UI_MSG_EDIT`: COPY gives 1, or 0 with no selection, or -1. SELECT_ALL gives 1 (it selects `[0, text_len)` and repaints). CUT and PASTE give 0.
- Keys go through `ui__clip_key` (COPY only) plus Ctrl+A (`HID_A`, as `ui_hex.c` does). They are handled before the scrolling keys in `key_down`.
- Context: copy `ui_hex.c`'s `context()` / `UI_MSG_MENU` / `UI_MSG_MENU_CLOSED` pattern, with `ui__clip_menu(w, c, false, has_sel, false)`.
- Autoscroll: while dragging with the pointer above the view or below it, a repeating `ui_timer(50 ms)` scrolls one line toward it and moves the end to `ui__md_pos_at` at the last pointer point. Cancel the timer on release, focus out, disable and destroy. The terminal's `AUTOSCROLL_MS` in `sdk/ui/term/ui_term.c` is the model.
- Mouse coordinates to page coordinates: subtract `BORDER`, add `scroll` (as `link_at` does).

## Steps
1. Mouse in `md_proc`:
   - **DOWN (left)**: Shift held: keep the anchor, set the end, start dragging. Double-click: select the word with `ui__md_word_at`, set `by_word`, start dragging. Otherwise remember `press_link` (as today) and `press_x/y`, put the anchor and end at the press point, and start dragging. Take the focus as today.
   - **MOVE with the left button**: while the pointer hasn't moved 4 px from the press over a link, do nothing (the link may still be clicked). After that, clear `press_link` and set the end. With `by_word`, extend to whole words: the union with the original word, like `ui_area.c`'s `by_word`. Then repaint and run the autoscroll check.
   - **UP**: stop dragging and the timer. If `press_link >= 0` and the release lands on the same link, emit the link (as today). A release without moving, not on a link and without Shift, clears the selection.
2. Paint: in `paint_frag`, use `ui__md_frag_sel`. Draw the selected cells' background in `HIGHLIGHT` and their text in `HIGHLIGHT_TEXT`, which overrides link and dim colors and the code `BOX` background for those cells. The underline and strike keep the text's color. Unselected parts draw as today. Decorations are unchanged.
3. Lifetime: `ui_md_set_text` clears the selection. Resize and font change keep it (offsets), and so does focus out (only the timer stops).
4. Keys and edit commands, context menu (as Decisions).
5. Header `sdk/ui/ui_md.h`: add one paragraph on selection and copy to the top comment (mouse, Ctrl+C/Ctrl+A, right-click menu, `ui_widget_edit`).
6. mdview (`programs/mdview/mdview.c`): rename File > "Edit" to "Open in Editor" (Ctrl+E stays). Add an "Edit" menu between File and Help with Copy (Ctrl+C) and Select All (Ctrl+A), which call `ui_widget_edit(view, UI_EDIT_COPY / UI_EDIT_SELECT_ALL)`. Copy is greyed when nothing is selected, if the program can know that cheaply. Otherwise leave it always enabled: `ui_widget_edit` returns 0, which is harmless.
7. Help (`programs/help/help.c`): the same Edit menu, before its navigation menu.
8. Tests (below), docs (below), Code map line for `ui_md.c` in `modules/apps/markdown.md` ("selection: anchor/end offsets, drag, autoscroll timer, built-in edit menu").
9. `make test`, build, `make board-test BOARD_TEST_ARGS="ui"` (or the file holding `uitest`), then commit `9.2.18d2: ...`, delete this plan, and set the `TASKS.md` row to d ✅ (move it to Part 2 per the wrap-up rule if that's how rows end).

## Tests
Host, in `sdk/ui/test/test_ui_md.c` with the fake backend:
- drag from a word in paragraph 1 to paragraph 2, then `ui_widget_edit(COPY)` returns 1 and the fake clipboard holds the expected text (check how `test_ui_hex.c` reads the clipboard)
- a still click clears the selection, so COPY returns 0
- a press on a link, a move of 2 px and a release sends `UI_LINK`. A move of 10 px sends no `UI_LINK` and leaves a selection.
- a double-click selects the word, and a drag after it extends by words
- Shift+click extends from the anchor
- Ctrl+A then Ctrl+C copies the whole text, and Ctrl+Ins copies too
- CUT and PASTE return 0
- `ui_md_set_text` clears the selection. A resize keeps it (COPY gives the same text).
- the paint of a selected fragment uses `HIGHLIGHT` / `HIGHLIGHT_TEXT` (the fake backend records draw colors, as `test_styles` checks)
- the right-click menu: a `UI_MSG_CONTEXT` opens the popup with Copy disabled when there's no selection. A pick of Copy copies.
- autoscroll: a drag below the view and a fake timer tick advance the scroll (if the fake clock and timers allow it, see `fake_backend.c` and 16.3's `--wrap=poll`; otherwise test the step function directly)
- a selection over 64 KB of text: COPY returns -1, `errno` `EFBIG`

Board: `programs/tests/uitest` `test_md` gets a select-all and copy check through `ui_widget_edit`, then `ui_clip_text` equals the expected plain text. Add a line to `COVERAGE.md` for it, and add "dragging a selection in mdview/Help, highlight look" to "Checks by hand".

## Docs (DEVELOP updates)
- `doc/developer/gui/ui-md.md`: a **Selection** paragraph covering the mouse, the keys, what Copy puts on the clipboard (the plain-text rules in short), the right-click menu, and `ui_widget_edit` (COPY / SELECT_ALL; CUT / PASTE give 0).
- `doc/user/apps/gui/mdview.md`: the menu table gets "File > Open in Editor" (renamed) and the Edit menu, plus a line on selecting with the mouse.
- `doc/user/apps/gui/help.md`: the Edit menu and selecting text.

## Open
OPEN_QUESTIONS "Markdown view (9.2.18 ...)": no "Copy link address", no triple-click.
