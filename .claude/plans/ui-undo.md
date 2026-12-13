# Plan: 9.4d1 Undo and text area additions (`sdk/ui/`)

## Goal
Undo/redo in the text field and text area, a way for programs to ask what an
editing command can do now, and three text area additions Notepad (9.4d3) needs:
replace a range, toggle wrap, a cursor-moved event. One layer (the widget
library), one tested commit. Effort M.

## Decisions
See `modules/apps/notepad.md`, Decisions, "Notepad (9.4d)" (undo model, area
additions). What the code needs beyond it:

```c
// ui.h, Editing commands: append (ids of the built-in menu are cmd + 1, keep the order)
typedef enum { UI_EDIT_CUT, UI_EDIT_COPY, UI_EDIT_PASTE, UI_EDIT_SELECT_ALL,
               UI_EDIT_UNDO, UI_EDIT_REDO } ui_edit_cmd;
// Whether cmd would do something on w now (an Edit menu's greying): 1 yes,
// 0 no (nothing to undo, no selection, read-only, another kind of widget),
// -1 and errno (EINVAL: a bad widget or command). Paste: 1 when w takes
// text (the clipboard isn't asked: it may be empty).
int ui_widget_can_edit(ui_widget *w, ui_edit_cmd cmd);

// Messages to procs: new, after UI_MSG_MENU
UI_MSG_CAN_EDIT,   // ui_edit_cmd *: return 1 if the command applies now, else 0

// Widget events: new, after the last one
UI_AREA_CURSOR,    // text area: the user moved the cursor or the selection (arg NULL)

// Text area
// Replace bytes [start, end) with utf8 (start, end clamped and snapped to
// code points; start > end: EINVAL), one undo step; the cursor goes after the new text, the view
// follows it. Silent (no UI_CHANGED). EINVAL (invalid UTF-8), EFBIG (past
// the length limit: nothing changes), ENOMEM.
int ui_area_replace(ui_widget *w, size_t start, size_t end, const char *utf8);
// Word wrap on or off (the UI_AREA_NOWRAP flag at run time); the cursor
// and selection stay, the view follows the cursor.
int ui_area_set_wrap(ui_widget *w, bool on);
```

- Keys (in `ui__clip_key`, so both widgets): Ctrl+Z and Alt+Backspace = undo,
  Ctrl+Y = redo. Undo/redo change the text like a user edit: `UI_CHANGED`.
- Undo restores the text and the selection as they were before the step;
  redo puts the cursor after the redone text.
- `ui_widget_set_text`, `ui_area_set_max_length` (when it cuts) and
  `ui__edit_append` (the log: offsets shift) clear the history.
- History cap: `UI_UNDO_MAX` 32768 bytes of stored text (removed + inserted)
  per widget; oldest steps go first; the newest step is kept even if bigger.
- Password fields keep no history (undo would show nothing, but nothing
  typed should linger in memory either).
- `UI_AREA_CURSOR`: emitted after a key or mouse action that changed `cur`
  or `anchor` (including edits: the app's status bar then needs one event),
  at most once per message; never for the program's calls.

## What exists (don't rebuild)
- `sdk/ui/ui_edit.c`: the buffer the field and area share; every change goes
  through `splice()` (`ui_edit.c:54`), the place to record steps. Its struct is
  `ui_internal.h:276-281`. `ui__edit_set` (`:73`), `ui__edit_insert`
  (`:98`, replaces the selection), `ui__edit_delete` (`:134`),
  `ui__edit_append` (`:163`).
- `sdk/ui/ui_clip.c`: `ui_widget_edit` (`:45`, checks the command range: widen
  it to `UI_EDIT_REDO`), `ui__clip_key` (`:53`), the built-in menu
  `ui__clip_menu` (`:103`, add an Undo item first, then a separator; it takes
  a `can_undo` flag) and `ui__clip_menu_cmd` (`:121`, widen the range).
- `sdk/ui/ui_area.c`: `edit_cmd` (`:453`, add undo/redo), the key handler
  (`:505` takes `ui__clip_key`), `UI_MSG_EDIT` in the proc (`:726`),
  `ui_area_select` (`:832`, the model for `ui_area_replace`: edit, then
  `relayout_and_show`). The `UI_AREA_NOWRAP` flag is read at creation
  (`ui_area_new`, `:757` area); wrap lives in the area struct's layout
  parameters (`ui_rows.c`).
- `sdk/ui/ui_field.c`: the same `UI_MSG_EDIT` and key paths for the field.
- Host tests: `sdk/ui/test/test_ui_area.c`, `test_ui_field.c`,
  `test_ui_clip.c`; the list at `kernel/Makefile:285`.

## Steps
1. **`sdk/ui/ui_undo.c`** (new, pure, ~200 lines) and its section in
   `ui_internal.h`: a history of steps `{pos, removed text, inserted text,
   cur/anchor before, kind}` with `ui__undo_record` (called from `splice`,
   which merges into the last step when the run rules allow),
   `ui__undo_seal` (cursor jumps, a non-edit message), `ui__undo_undo`,
   `ui__undo_redo` (apply through a callback or directly on `ui_edit`),
   `ui__undo_clear`, `ui__undo_can`. The run rules: a typed insertion right
   after the last typed insertion joins it, except that a blank typed after a
   non-blank ends the run (the blank starts the next one); a delete adjacent
   to the last delete (Backspace or Delete) joins it; anything else
   (paste, cut, `ui_area_replace`, a different kind, a different place) is a
   new step. `ui_edit` gets a history pointer and a "recording kind" set by
   the caller before the edit (typing, deleting, other).
2. **`ui_edit.c`**: record in `splice`; `ui__edit_set`, the cutting
   `ui__edit_set_max` and `ui__edit_append` clear; password (`one_word`)
   records nothing; free the history with the buffer.
3. **`ui.h` / `ui_clip.c`**: the enum, `ui_widget_can_edit` (sends
   `UI_MSG_CAN_EDIT`; `ui_default_proc` answers 0), keys, menu item, ranges.
4. **`ui_area.c` and `ui_field.c`**: undo/redo in their edit commands
   (`UI_CHANGED` when something changed), `UI_MSG_CAN_EDIT`, seal on cursor
   moves and clicks; the area's `ui_area_replace`, `ui_area_set_wrap`,
   `UI_AREA_CURSOR`.
5. **Host tests** (new `sdk/ui/test/test_ui_undo.c` for the pure history,
   in the Makefile list; the rest in `test_ui_area.c`, `test_ui_field.c`,
   `test_ui_clip.c`): see Tests.
6. **Board measurement** (not a pass/fail check): a mode `uitest areabench`
   (`programs/tests/uitest/`) that fills an area with 64 KB of text (80-byte
   lines), then times 20 `ui_area_replace` calls inserting one character in
   the middle, each followed by a dispatch that flushes the paint, and prints
   `areabench: N ms per edit (wrap on|off)`. Run it on the board with the WM
   up; write the numbers in the commit message and in
   OPEN_QUESTIONS "Notepad (9.4d)". Above ~50 ms, say so to Andre (Notepad's
   cap then drops to 32 KB, a constant in 9.4d3).
7. **Docs** (`doc/developer/gui/`): `ui.md` (Editing commands: undo/redo,
   keys, `ui_widget_can_edit`, `UI_MSG_CAN_EDIT`; the events table:
   `UI_AREA_CURSOR`), `ui-widgets.md` (Text area: `ui_area_replace`,
   `ui_area_set_wrap`, undo; Text field: undo). `modules/apps/ui.md` Code map:
   `ui_undo.c`; strike "undo" from its Open questions line on text fields.
8. Build (`make`), `make test`, `make board-test BOARD_TEST_ARGS="ui"`, commit,
   delete this plan in the same commit, update the TASKS.md row.

## Tests (host)
- Typing "hello world": two steps by the run rule, "hello" and " world";
  undo removes " world", a second undo removes "hello".
- Typing, then a click elsewhere, then typing: two steps.
- Backspace x3 then Delete x2 at the same place: one step (adjacent
  deletes join); typing "ab" then Backspace: two steps (typing and deleting
  don't join). Undo restores the text and the selection as before.
- Paste over a selection: one step; undo restores the old text and selects
  it again.
- Redo after undo; a new edit after undo drops the redo (can_edit REDO = 0).
- Cap: steps totalling > 32 KB drop the oldest; one 40 KB paste is kept and
  undoable alone.
- `ui_widget_set_text` clears (can_edit UNDO = 0); `ui_area_append` clears.
- Password field: typing, Ctrl+Z does nothing, can_edit UNDO = 0.
- Read-only area: can_edit CUT/PASTE/UNDO = 0, COPY = 1 with a selection.
- `ui_widget_can_edit` on a label: 0; bad command: -1 EINVAL.
- Built-in menu: Undo item first, disabled with nothing to undo; picking it
  undoes.
- `ui_area_replace`: middle, at the ends, start > end (EINVAL), past the limit (EFBIG, unchanged),
  invalid UTF-8 (EINVAL); undo of it; no `UI_CHANGED`.
- `ui_area_set_wrap`: rows change, the text and the cursor don't.
- `UI_AREA_CURSOR`: arrow key, click, typing, Shift+arrow emit once each;
  `ui_area_select` emits none; a key that doesn't move (Left at 0) emits none.
- Undo/redo emit `UI_CHANGED`.

## Open
- Alt+Backspace may be taken by the WM: check on the board; drop it if so.
- No Lua binding of `ui_widget_can_edit`/`ui_area_replace`/`set_wrap` yet
  (add to `ui.so` when a Lua program needs them).
