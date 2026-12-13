# Plan: 9.16a1 Hex view widget, the view part (`ui_hex`)

## Goal
A new library widget `ui_hex` in `sdk/ui/`: shows a byte buffer it owns as
offset | 16 hex bytes | ASCII, with a cursor in two panes, a selection, a
vertical scrollbar, mouse, Copy and Select All. No editing yet (9.16a2).
One layer (the library), one tested commit. Effort M.

No dependency: it builds on what exists today.

## Decisions
See `modules/apps/hexedit.md`, Decisions, "Hex editor (9.16)" (look, panes,
keys, clipboard). What the code needs beyond it:

```c
// ---- Hex view (task 9.16) ---------------------------------------------------
// Bytes as rows of 16: "%08X:" offset, two groups of 8 hex bytes, the ASCII
// column between '|' (0x20-0x7E, others '.'). The widget owns a copy of
// the data. One cursor, a position 0..length (length = past the last byte,
// drawn as an empty cell), in the hex or the ASCII pane (Tab switches; the
// other pane outlines the cursor's byte). Keys: arrows, PgUp/PgDn,
// Home/End (row), Ctrl+Home/End (data), Shift extends the selection,
// Ctrl+A, Ctrl+C / Ctrl+Ins, Ctrl+Tab and Ctrl+Shift+Tab move the focus.
// Mouse: a click puts the cursor in the clicked pane, a drag selects, the
// wheel scrolls. UI_HEX_CURSOR (arg NULL) when the user moves the cursor or
// the selection or switches pane. A width of 0 fits a row (79 cells) and
// the scrollbar; a height of 0 fits 8 rows. A narrower widget clips the
// right part (no horizontal scroll).
ui_widget *ui_hex_new(ui_widget *parent, int x, int y, int w, int h);
// Replace the data with a copy of n bytes (bytes may be NULL when n is 0):
// cursor and view to 0, no selection, the hex pane. -1 and errno (EINVAL:
// not a hex view; EFBIG: over the limit; ENOMEM).
int ui_hex_set_data(ui_widget *w, const void *bytes, size_t n);
// The data, borrowed (valid until the next change), never NULL for a hex
// view (a 0-length one gives a pointer to nothing); *n its length. NULL and
// errno EINVAL for another widget.
const uint8_t *ui_hex_data(ui_widget *w, size_t *n);
// The limit in bytes (default 0: none). Lower than the length: EINVAL.
int ui_hex_set_max_length(ui_widget *w, size_t bytes);
// Select start..end (clamped to 0..length); the cursor goes to end, the
// view scrolls to show it. start == end: no selection.
int ui_hex_select(ui_widget *w, size_t start, size_t end);
// The selection as set: *start the anchor, *end the cursor (not ordered);
// start == end when there is none. Either pointer may be NULL.
int ui_hex_selection(ui_widget *w, size_t *start, size_t *end);
// Window events: new, at the end of the enum
UI_HEX_CURSOR,   // hex view: the user moved the cursor/selection or switched pane
```

- Copy (UI_MSG_EDIT `UI_EDIT_COPY`, needs a selection): hex pane
  `"7F 45 4C"` (upper case, single spaces, no trailing space); ASCII pane the
  ASCII column's characters. Through `ui_clip_set_text`. 1 done, 0 no
  selection. `UI_EDIT_SELECT_ALL`: 0..length, emits `UI_HEX_CURSOR`. Cut and
  Paste: 0 (not applicable) until 9.16a2.
- Right-click: `ui__clip_menu(w, c, false, has_sel, false)` (`sdk/ui/ui_clip.c:105`)
  and `ui__clip_menu_cmd` for the pick (as `ui_area.c`'s `UI_MSG_CONTEXT` /
  `UI_MSG_MENU`, `ui_area.c:728-737`).
- Selection range of bytes: from min(anchor, cursor) to max (exclusive);
  a drag from byte a to byte b selects a..b+1 (the byte under the pointer
  included), and the cursor lands on b + 1 when dragging forward.
- Pure helpers in `ui_hex.c`, `static` but reachable from the host test by
  including the `.c` or through `ui_internal.h` declarations (pick what
  `test_ui_area.c` does): `ui__hex_row_text(char out[80], const uint8_t *b,
  size_t n, size_t off)` formats one row (n <= 16, short last row padded);
  `ui__hex_hit(int cell_x, int *pane)` maps a cell column to a byte in the row
  (0-15, or 16 past the ASCII column's end) and a pane (-1 on the offset).
  Column layout constants: offset 0-8, hex byte i at `11 + 3*i + (i >= 8)`,
  '|' at 60, ASCII byte i at `61 + i`, '|' at 77.
- Colors: like `ui_area.c:327-356`: `UI_COLOR_FIELD` background,
  `UI_COLOR_FIELD_TEXT`; selection `UI_COLOR_HIGHLIGHT` /
  `UI_COLOR_HIGHLIGHT_TEXT`; the offset column in `UI_COLOR_TEXT_DISABLED`.
  Cursor: the active pane's cell inverted (or the area's line caret on its
  left edge, whichever is simpler), the other pane's byte outlined.
- Paint only the visible rows. The scrollbar's model is in rows
  (`ui_scroll_set(bar, 0, rows, visible_rows, top)`, int range,
  `sdk/ui/ui.h:524`); a 1 MB buffer is 65536 rows, well inside it.

## Steps
1. `sdk/ui/ui_hex.c` (follow `ui_area.c` for structure: `ui__text_widget_new`
   or `ui_widget_new`, `UI_FOCUSABLE`, the child scrollbar hidden when all
   rows fit, `ui__fail` errors, kind checks); declarations in `ui.h` (a new
   "Hex view (task 9.16)" section after the text area) and `ui_internal.h`
   (its file list at the top). Touch `kernel/main/rom.cmake` (the `ui_*.c`
   glob is read at configure time).
2. Host tests `sdk/ui/test/test_ui_hex.c` on the fake backend; add
   `test_ui_hex` to `kernel/Makefile`'s list (`:292`).
3. `programs/tests/uitest/uitest.c`: `test_hex()` (create, set 40 bytes,
   select 3..7, selection reads back, Copy puts "03 04 05 06" in the
   clipboard, set_data over the limit fails EFBIG). `uidemo`: a "hex" window
   showing its own first 4 KB (`/sys/uidemo` read with `open`/`read`).
4. Docs: `doc/developer/gui/ui-widgets.md` (a hex view section, like the
   text area's; the widget list in `doc/developer/gui/widgets.md`); `modules/apps/ui.md` Code map: `ui_hex.c`, `test_ui_hex.c`.
5. Build, `make test`, `make board-test BOARD_TEST_ARGS="ui"`, commit, delete
   this plan, update the TASKS.md row.

## Tests (host)
- Row text: offset `00000010:`; 16 bytes with the group gap; a short row
  (3 bytes) padded so `|` is at column 60 and the ASCII part is 3 chars;
  0x00, 0x1F, 0x7F, 0x80, 0xFF show `.`; 0x20 and 0x7E show themselves.
- Hit test: columns of byte 0, 7, 8 (after the gap), 15 in both panes; the
  gap and the `|` columns; the offset column (-1).
- `ui_hex_set_data`: 0 bytes (cursor 0, data non-NULL, n 0); over the max
  length: EFBIG, data unchanged; a label: EINVAL.
- Keys: Right at the end stops at length; Down from the last row goes to
  length; Up on row 0 stays; PgDn moves one page of rows; Home/End within
  the row; Ctrl+End -> length; Shift+Right x3 -> selection 0..3; Tab switches
  pane (a `UI_HEX_CURSOR`); Ctrl+Tab leaves the focus.
- Mouse: click on the ASCII byte 5 of row 2 -> cursor 37, ASCII pane;
  drag from byte 2 to byte 5 -> selection 2..6; wheel scrolls the view.
- Scrollbar: hidden with 8 rows of data in an 8-row view, shown with 9;
  cursor moves keep it in view.
- Copy: hex pane "02 03 04"; ASCII pane ".AB"; no selection: 0, clipboard
  untouched; Select All then Copy of 0 bytes: 0.
- Context menu: Cut and Paste disabled, Copy enabled only with a selection.
- `ui_hex_select` clamps past length; `ui_hex_selection` returns the anchor
  and cursor unordered (select(7, 3) reads back 7, 3).

## Open
- Cursor drawing (inverted cell vs caret) left to DEVELOP; 9.16a2 needs the
  low-nibble position visible in the hex pane (e.g. the caret before the
  second digit).
