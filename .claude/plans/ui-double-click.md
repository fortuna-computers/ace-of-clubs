# Plan: 9.2.15a Double-click in the widgets (text field, text area, list box)

## Goal
A double-click selects a word in the text field and the text area, and activates a
list box row. Widget behavior only, in `sdk/ui/`. The title bar (maximize) is task
9.2.15b (`plans/wm-title-double-click.md`), which waits for a card change.

## What already exists (don't rebuild)
- The card marks the second press of a double click (card task 17.13, protocol 3,
  flags bit 5): 400 ms, 4 px, same button, window and part. A triple click reads as
  double then single.
- `sdk/fortuna_client/fortuna_client.c:502` decodes it into
  `mouse_button.double_click`; `sdk/wm/wm_proto.c:554` forwards it to clients
  (tested in `sdk/wm/test/test_wm_proto.c:170`); `sdk/ui/ui_input.c:244,259` fills
  `ui_mouse.double_click` (`sdk/ui/ui.h:284`). No widget reads it yet.

## Decisions (Andre, 2026-12-08)
1. Field and area: a double-click selects the word under the pointer; a drag with
   the button still held **extends by whole words**, keeping that word selected.
2. On blanks or punctuation, the **run of that class** is selected. A newline is
   never selected. Password field: the whole text (it is one word already).
3. List box: a double-click on a row emits **UI_ACTIVATE**, as Enter does (the
   first click already selected the row).
4. `ui_mouse` keeps `bool double_click` (no click count: the card can't report
   triples). No interface change.

## Steps
1. **`sdk/ui/ui_edit.c`**, prototype in `sdk/ui/ui_internal.h` next to
   `ui__edit_word_prev/next`:
   `void ui__edit_word_at(const ui_edit *e, size_t i, size_t *from, size_t *to)`:
   the run around the character starting at byte `i`, of one class: word (reuse
   `is_word`: alnum, `_`, bytes >= 0x80, so UTF-8 stays whole), blank (space, tab),
   other (any other byte except `'\n'`). `i == len`: use the character before.
   A `'\n'` at `i`: use the character before if it exists and isn't `'\n'`,
   else the empty range at `i`. Empty text: `from = to = i`. `one_word`: `0..len`.
2. **Hit test without rounding.** Field `cell_at` and area `mouse` round to the
   nearest boundary (`+ cw / 2`) to place a cursor; the word needs the character
   *under* the pointer. Add a floor variant in each (a `bool round` argument or a
   small helper); keep the edge rules (past an edge = one cell beyond the view,
   so a drag still scrolls).
3. **`sdk/ui/ui_field.c`**: new fields `bool by_word; size_t word_from, word_to;`.
   - `UI_MSG_MOUSE_DOWN`, left button, `m->double_click`: `ui__edit_word_at` on the
     char under the pointer; select it (cursor at the end); remember the range; set
     `dragging` and `by_word`; `done(w, f, false)`. Shift+double-click = plain
     double-click.
   - `UI_MSG_MOUSE_MOVE` with `by_word`: `p` = char under the pointer, `[a, b)` its
     run. `p < word_from`: anchor `word_to`, cursor `a`. `p >= word_to`: anchor
     `word_from`, cursor `b`. Else the original word. Check `ui__edit_select`'s
     argument order (start = anchor, end = cursor?) in `ui_edit.c`.
   - `MOUSE_UP`, `FOCUS_OUT`, `ENABLE`: clear `by_word` with `dragging`.
4. **`sdk/ui/ui_area.c`**: the same, with the row/col from `mouse()` and
   `ui__rows_byte`; afterwards `at_row_end = false`, `goal = -1`,
   `done(w, a, false)`. Below the last row: the last character's run (empty at the
   end after a `'\n'`).
5. **`sdk/ui/ui_list.c`** `mouse_down`: after `click_row`, if `m->double_click`,
   mods without Shift/Ctrl, and the row is valid: `ui_emit(w, UI_ACTIVATE, NULL)`.
   Popup lists (the drop-down) are unchanged: they already activate on release.
6. **`sdk/ui/ui.h`**: the field, area and list comments say what a double-click
   does ("UI_ACTIVATE on Enter or a double-click" for the list).
7. **`programs/tests/uidemo`**: if its list box has no UI_ACTIVATE callback, add
   one that shows the activated item (for the hand check). No `uitest` or board
   test change: the battery can't make a card double-click; this is host-tested
   like the rest of `sdk/ui`.
8. `.claude/modules/apps/ui.md`: no new files, so the Code map stays.
9. TASKS.md 9.2.15a: Implemented ✅ and "plan developed and deleted"; delete this
   file in the same commit; commit message with `Decisions:` and `Open questions:`.

## Tests (host, `make test`)
Add `fake_double(...)` to `sdk/ui/test/fake_backend.c/.h`: like `fake_press`, with
`.double_click = true` (see `test_ui_field.c:468` for the event layout).
- `ui__edit_word_at` (in `test_ui_field.c` or its own small test): each class,
  `i == len`, `'\n'` cases, empty text, `one_word`, a UTF-8 word.
- `test_ui_field.c`, text "foo bar_baz qux": double-click in "bar_baz" -> it;
  on the space -> the space; "a...b" on a dot -> "..."; past the text's end -> the
  last word; empty text -> nothing, no crash; password -> all; double-click + drag
  into "qux" -> "bar_baz qux"; drag into "foo" -> "foo bar_baz", cursor at 0; back
  inside the word -> just the word; release, then move -> unchanged; "ação x" ->
  "ação" whole; drag past the right edge scrolls and extends by words; a plain
  single click after a double-click places the cursor (no `by_word` left over).
- `test_ui_area.c`: a word on a middle row of wrapped text; on an empty line ->
  empty selection, cursor there; at a line's end, the `'\n'` not taken; below the
  last row; word drag across rows; `at_row_end` false afterwards.
- `test_ui_list.c`: single click -> no UI_ACTIVATE; double-click on a row ->
  selected and one UI_ACTIVATE; below the last row -> none; Ctrl+double-click in a
  multi list -> none; right-button double -> none.

## Open (in OPEN_QUESTIONS "Double-click")
- Triple-click line select: the card reports a triple as double then single; none.
- Shift+double-click: provisional = plain double-click.

## Verification
`make test`; `BOARD_TEST_ARGS="ui" make board-test` (uitest unchanged, still
passes). By hand (Andre): uidemo field and area double-click and word drag, list
double-click.
