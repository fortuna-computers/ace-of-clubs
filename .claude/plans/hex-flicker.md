# Plan 16.47: the hex view stops flickering while selecting

## Goal
Dragging a selection (and moving the cursor) in the hex view (`sdk/ui/ui_hex.c`, used by
`hexedit`, `i2cgui`, the IDE's hex tabs, `uidemo`) no longer flickers on the card's screen,
and neither does `hexedit`'s status bar. One layer: `sdk/ui`. Effort S.

## Decisions
- `.claude/modules/apps/ui.md` "Hex view flicker (16.47)" (why and what), building on
  "GUI flicker (16.28)" and "Scroll helper and list header (16.28e, 16.38a)".
- No API change. `ui_widget_set_text` gains one documented behavior: the same text as now
  is a no-op (no `UI_MSG_SET_TEXT`, no repaint), returns 0.

## Where the flicker comes from (checked in the code)
- `ui_hex.c` `mouse_drag` (~line 743) and `move_to` (~line 277) end in
  `ui_widget_invalidate(w)`: the whole view, on every mouse move, even when the byte under the
  pointer did not change.
- `paint` (~line 261) fills the whole widget, then `paint_row` draws the highlight rects and
  then text with background -1 (transparent): fill-then-draw shows a blank frame, since app
  windows have no back buffer (OPEN_QUESTIONS "GUI flicker (16.28)").
- `show_cursor` (~line 138) changes `h->top` directly (drag auto-scroll, keys) without
  `scrolled()`, so those scrolls repaint everything.
- `programs/wm/hexedit/hexedit.c` `refresh()` -> `update_status()` sets the status label's
  text on every `UI_HEX_CURSOR`; `ui_label.c:29` answers `UI_MSG_SET_TEXT` with
  `ui__invalidate_behind`, repainting the window behind the label even for the same text.

## Steps
1. **Same text is a no-op.** In `sdk/ui/ui_text.c` `ui_widget_set_text`, after the
   validity checks: if `w->text` is non-NULL and `strcmp(w->text, utf8) == 0`, return 0
   without sending `UI_MSG_SET_TEXT`. Check first that no widget relies on SET_TEXT with the
   same text to reset state (grep `UI_MSG_SET_TEXT` in `sdk/ui/`: e.g. a field resetting its
   caret, a text area resetting undo or scroll). If one does, note it in the commit and keep
   its behavior (do the comparison only where it is safe, e.g. in `ui_label.c`'s
   `UI_MSG_SET_TEXT`, and say so in the commit message).
2. **Row signatures in the hex view.** Copy `ui_area.c`'s `invalidate_changes` pattern
   (~line 213): `hexv` gets a small array of per-visible-row signatures plus the `top`, size
   and focus they were taken at (`sig`, `sig_n`, `sig_top`, `sig_w`, `sig_h`, `sig_shown`).
   A row's signature hashes what `paint_row` depends on besides the data: the part of
   `[lo,hi)` on that row (clamped start and end within the row, or none), whether the
   cursor is on it and its column, `h->ascii`, `h->low`, focus. Data edits keep invalidating
   the whole view or the edited rows as today (`edited()`), and must reset `sig_shown` or
   update the sigs so a later diff is right. `paint` records the signatures of the rows it
   painted (only when it painted all visible rows; a partial paint updates the rows it drew).
3. **`invalidate_changes(w, h)`** replaces `ui_widget_invalidate(w)` in `move_to` and
   `mouse_drag`: if the size or view changed in a way the sigs can't follow, repaint all;
   if `top` moved, `scrolled(w, sig_top, top)` (shift the sigs as `ui_area` does, mark the
   rows that came in as unknown); then invalidate only the rows (`BORDER, PAD + i * fh`,
   text width, `fh`) whose signature changed. A drag move on the same byte invalidates
   nothing. `mouse_drag` should also skip `ui_emit(UI_HEX_CURSOR)` when `cur`/`anchor` did
   not change.
4. **Paint without fill-first.** `paint_row` draws each run of text with an opaque
   background: normal runs with the field (or face, when disabled) color, selected cells
   with the highlight color and highlight-text color, the cursor cells as today. Gaps
   between runs, the part of the row right of the text and the area below the last data row
   are filled with plain rects that touch no text. `paint` no longer fills the whole widget
   first; it draws the bevel and the rows (and fills the empty area below the last row and
   the padding). The visible result must be pixel-identical to today's except for no blank
   frame.
5. **Every `top` change scrolls by pixels.** `show_cursor` callers go through the diff of
   step 3 (which calls `scrolled`), so the drag's auto-scroll one row past the edge and
   cursor keys at the edge move pixels and paint one row.
6. **Docs.** `doc/developer/gui/ui.md`, the `ui_widget_set_text` entry (~line 426): setting
   the text the widget already has does nothing. `.claude/modules/apps/ui.md` Code map:
   only if a new file appears (not expected). COVERAGE "Checks by hand": add "hex view and
   `hexedit` status bar: no flicker while dragging a selection and moving with the keys
   (16.47)" next to the 16.28 entries.

## Tests (host, `make test` in `kernel/`; style of `test_ui_area.c` `test_less_repaint`)
In `sdk/ui/test/test_ui_hex.c` (helpers `setup`, `press`, `move`, `release`, `key`,
`fake_count`, `px`/`py` exist):
- Drag from byte 0 to byte 1 on row 0, `fake_clear()`, move to byte 2: exactly one row
  clip (`clip ` count 1), no clip of the whole view.
- Move again within byte 2: no `clip ` at all, and no extra `UI_HEX_CURSOR` event
  (`cursors` counter).
- Drag from row 0 down to row 2: the clips are rows 1 and 2 only (row 0 unchanged once
  selected).
- Shift+Right from a selection: one row; Right across a row boundary: two rows.
- Drag below the view's last row (auto-scroll): one `scroll 0,` command and one row painted
  (no whole-view clip).
- Paint check: after a full repaint, no fill rect covering the whole widget is sent before
  the text (the fake backend's `rect`/`fill` line for the whole widget size count 0), and
  `test_paint`'s text lines still appear. Selected cells' text is drawn with the highlight
  background (look at the fake backend's `text ... bgN` format in `test_ui_area.c`).
- Existing tests (`test_mouse`, `test_select`, `test_paging_and_scroll`, `test_wheel`,
  editing) still pass unchanged.
In `sdk/ui/test/test_ui.c` (or the label tests): a label whose text is set to the same
string sends no clip and no paint on the next dispatch; a different string still repaints
behind it (16.2's bug stays fixed).

## Open
- Whether anything relied on same-text SET_TEXT side effects (step 1 says how to handle it).
- Board check by Andre: drag in `hexedit` on a 4 KB file, watch the view and the status bar.
