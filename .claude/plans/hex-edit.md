# Plan: 9.16a2 Hex view widget, editing (`ui_hex`)

## Goal
Editing in `ui_hex` (9.16a1): typing in both panes, overwrite and insert
modes, delete, cut, paste, undo/redo, read-only, and `ui_hex_replace` for
programs. One layer (the library), one tested commit. Effort M.

Needs 9.16a1 (`sdk/ui/ui_hex.c`) and 9.4d1 (`UI_EDIT_UNDO`, `UI_EDIT_REDO`,
`UI_MSG_CAN_EDIT`, `ui_widget_can_edit`, the Undo item in `ui__clip_menu`).
Check: `grep -n "ui_hex_new\|ui_widget_can_edit" sdk/ui/ui.h`; if either is
missing, stop and say so.

## Decisions
See `modules/apps/hexedit.md`, Decisions, "Hex editor (9.16)" (modes,
clipboard, undo). What the code needs beyond it:

```c
// Insert mode (default off: overwrite). The Ins key toggles it too
// (UI_HEX_CURSOR follows, so a program can update its status bar and menu).
int ui_hex_set_insert(ui_widget *w, bool on);
bool ui_hex_insert(ui_widget *w);            // false and EINVAL for another widget
// Read-only: no typing, cut, paste, delete, undo; the cursor and Copy work.
int ui_hex_set_readonly(ui_widget *w, bool on);
// Replace the bytes start..end (ordered, clamped) with n bytes (NULL when
// n is 0), whatever the mode: one undo step, silent (no UI_CHANGED, as
// ui_area_replace). The cursor goes after the new bytes, no selection.
// -1 and errno (EINVAL; EFBIG: the result would pass the limit; ENOMEM).
int ui_hex_replace(ui_widget *w, size_t start, size_t end, const void *bytes, size_t n);
```

- Hex pane typing (0-9, a-f, A-F; other characters ignored): the first digit
  sets the high nibble of the byte at the cursor and moves to its low nibble
  (a widget-private `low` flag, drawn so the user sees it); the second sets
  the low nibble and moves to the next byte. In INS, the first digit
  inserts a byte with that digit high and 0 low (`D` -> 0xD0) and the
  second fills in the low nibble. At the end (cursor == length), both modes append a byte. With
  a selection, a typed digit first deletes the selection in INS; in OVR it
  drops the selection and types at its start. Any cursor move clears `low`.
- ASCII pane typing: a character 0x20-0x7E writes (OVR) or inserts (INS)
  its byte; others are ignored. The cursor moves on.
- Backspace: INS deletes the byte before the cursor (or the selection);
  OVR moves left (with `low` set: back to the high nibble). Delete: INS
  deletes the byte at the cursor (or the selection); OVR nothing.
- Cut (INS, with a selection): Copy then delete. OVR: 0 (not applicable).
- Paste: hex pane parses the clipboard: hex digit pairs, blanks (space,
  tab, CR, LF) between them skipped; any other character or an odd digit
  count -> 0, nothing changes. ASCII pane: the text's bytes unchanged
  (`ui_clip_text`, no filter). INS: replaces the selection / inserts at
  the cursor. OVR: overwrites from the selection start (or cursor), cut at
  the data's end (no growth, except at length where nothing fits: 0).
  Past the max length: cut to what fits (INS), as the area does.
- Every user edit: one `UI_CHANGED` (arg NULL); `ui_hex_replace` and
  `ui_hex_set_data` none.
- `UI_MSG_CAN_EDIT`: UNDO/REDO by the history; CUT needs INS + selection +
  not read-only; COPY needs a selection; PASTE needs not read-only (it
  doesn't read the clipboard); SELECT_ALL always.
- Context menu: `ui__clip_menu` with the real can_* values (9.4d1's version
  has Undo too: follow its signature).
- Undo, in the widget (not 9.4d1's text undo code, which works on UTF-8
  strings; read `ui_undo.c` or wherever 9.4d1 put it and reuse its step
  struct if it takes bytes): a step = (offset, removed bytes, inserted
  bytes, cursor before); typing in a run extends the last step (a cursor
  jump, a switch typing/deleting, or a pane switch ends a run); total of
  saved bytes capped at 32768 (oldest steps dropped, the newest kept even
  if bigger); redo cleared by a new edit; `ui_hex_set_data` clears both.
  Undo restores the bytes and the cursor before the step, selects nothing.

## Steps
1. `sdk/ui/ui_hex.c`: modes, typing, Backspace/Delete, cut, paste,
   `UI_MSG_CAN_EDIT`, undo/redo, the three functions; `ui.h` declarations
   and comments (keys list gains Ins, Backspace, Delete, Ctrl+X / Shift+Del,
   Ctrl+V / Shift+Ins, Ctrl+Z / Alt+Backspace, Ctrl+Y). If `ui_hex.c` passes
   ~900 lines, move the undo to `ui_hex_undo.c` (touch `rom.cmake`).
2. Host tests in `sdk/ui/test/test_ui_hex.c`.
3. `uitest.c` `test_hex()`: INS on, `ui_hex_replace(1, 3, "\xAA", 1)` shrinks by
   one, undo through `ui_widget_edit(UI_EDIT_UNDO)` restores, can_edit CUT
   false in OVR.
4. Docs: `doc/developer/gui/ui-widgets.md`'s hex view section; `modules/apps/ui.md` Code map
   if a file was added.
5. Build, `make test`, `make board-test BOARD_TEST_ARGS="ui"`, commit, delete
   this plan, update the TASKS.md row.

## Tests (host)
- OVR hex: "4" "1" on byte 0 of `00 00` -> `41 00`, cursor 1; one digit
  then Right -> high nibble kept, `low` cleared; typing at length appends.
- INS hex: "4" at 1 of `00 00` -> `00 40 00` after one digit, `00 41 00`
  after two; with selection 0..2 replaced by the new byte.
- ASCII pane: "A" writes 0x41 (OVR), inserts (INS); a control char ignored.
- Backspace/Delete in both modes; Delete at length in INS: nothing.
- Cut in OVR: 0; in INS: clipboard "00 01", bytes gone, one `UI_CHANGED`.
- Paste hex: "de AD\nbe ef" -> 4 bytes; "DEA" (odd) -> 0; "DE XX" -> 0;
  "" -> 0. OVR at offset 2 of a 4-byte buffer pasting 4 bytes -> 2 written,
  length 4. INS past the max length: cut to fit.
- Paste ASCII pane: "é" -> two bytes C3 A9.
- Undo: three typed bytes = one step; a cursor jump between two typings =
  two steps; redo after undo; a new edit clears redo; set_data clears all;
  cap: a 40 KB paste (one step, kept though over the cap as the newest),
  then a typed byte: the paste's step is dropped, so undo works once,
  then `can_edit(UNDO)` is 0.
- Read-only: typing, paste, cut, undo do nothing; Copy works.
- `ui_hex_replace`: EFBIG past the limit (data unchanged), silent, undoable.
- `ui_widget_can_edit` for each command in OVR/INS, with/without selection.
- Ins key toggles and emits `UI_HEX_CURSOR`.

## Open
- The half byte in INS (one digit inserts 0xD0 for `D` until the second
  digit) is the usual hex-editor behavior; if a single
  digit then a move should leave `0x0D` instead, change it then.
