# Plan: task 9.2.5, text field

A single-line text field for the widget library (`sdk/ui/`): cursor,
selection, password mode. **Needs 9.2.1 and 9.2.2/9.2.3 built** (generic
text, `UI_MSG_SET_TEXT`/`UI_MSG_FIT`, `UI_CHANGED`/`UI_ACTIVATE`,
`ui_emit`'s return value, `ui_utf8.c`; `.claude/plans/ui-label-button.md`
until developed, then its commit and `.claude/modules/apps/ui.md`). Read
DECISIONS "Basic widgets (9.2.2-9.2.5)". Clipboard (copy/cut/paste) is
9.2.13; double-click to select a word is 9.2.15.

## Decisions taken (Andre, 2026-12-07)

1. **Enter:** if the program set a `UI_ACTIVATE` callback on the field,
   Enter calls it and stops; otherwise Enter bubbles to the default button.
2. **Editing:** the base set plus word moves (below). No double-click yet:
   it needs click counts from the graphics card (task 9.2.15).
3. **Blinking cursor.**
4. **Max length 255 by default**, changed with `ui_field_set_max_length`.
5. **`UI_CHANGED` for user edits only.** `ui_widget_set_text` is silent.

## API

```c
ui_widget *ui_field_new(ui_widget *parent, int x, int y, int w, int h);
int ui_field_set_password(ui_widget *w, bool on);      // shows one '*' per code point
int ui_field_set_max_length(ui_widget *w, size_t bytes);   // 0: no limit; default 255
int ui_field_select(ui_widget *w, size_t start, size_t end);  // byte offsets; cursor at end
int ui_field_selection(ui_widget *w, size_t *start, size_t *end);  // equal = no selection
// text: ui_widget_set_text / ui_widget_text (9.2.2)
// UI_CHANGED (arg NULL) after each user edit; UI_ACTIVATE (arg NULL) on Enter
```
- Length is in **bytes** of UTF-8 (what a C buffer needs), never splitting a
  code point. `ui_widget_set_text` longer than the max: refused, `EINVAL`,
  logged (old text kept). Lowering the max below the current text: the text
  is cut at the last whole code point that fits (silent: the program asked).
- Offsets in `ui_field_select` are clamped to the text and moved back to a
  code point start. `ui_widget_set_text` puts the cursor at the end, no
  selection.

## Behavior

Cursor and selection: a cursor offset and an anchor (byte offsets); the
selection is between them. Positions move by code point; one code point =
one font cell (font 0 is fixed width).

- Typing (`UI_MSG_CHAR`): code points < 0x20 and 0x7F ignored; replaces the
  selection; past the max length: the char is dropped (nothing else).
- Keys: Left/Right (with a selection and no Shift: collapse to that side),
  Home/End, Shift+any of these extends; Backspace/Delete (the selection, or
  one code point); Ctrl+Left/Right: start of the previous / next word;
  Ctrl+Backspace / Ctrl+Delete: delete to there; Ctrl+A selects all.
  A word is a run of letters, digits, `_` or any non-ASCII code point. In
  password mode word moves treat the whole text as one word (no hints).
- Enter / keypad Enter: `ui_emit(w, UI_ACTIVATE)`; if it returns 0, bubble.
  Tab, Esc, Up/Down and the rest bubble.
- Mouse: press places the cursor at the nearest cell boundary (Shift+press
  extends); drag extends the selection; dragging past an edge scrolls the
  text by one cell per motion event.
- Focus: by Tab, select all; by click, the click's position. Focus out:
  cursor and selection drawing hidden (the selection is kept).
- Scroll: a horizontal offset (in cells) keeps the cursor visible, moved
  only as much as needed; End shows the text's end; Home returns to 0.
- Blink: while the field has the focus and its window has the keyboard, a
  `ui_timer` of 500 ms toggles the cursor (constant `UI_CURSOR_BLINK_MS` in
  the library); any key or click shows it and restarts the period; the
  timer is cancelled on focus out and destroy. Only the field is
  invalidated per tick.
- Disabled: FACE background, TEXT_DISABLED text, not focusable.

## Look (`ui_field.c`; editing logic in `ui_edit.c`, pure and host-tested)

Sunken bevel, FIELD inside, text in FIELD_TEXT at 3 px padding, selection
as a HIGHLIGHT rectangle with HIGHLIGHT_TEXT text, cursor as a 1 px
vertical line in FIELD_TEXT. Fit: w 0 = 20 cells + 6, h 0 = font height + 6.
`ui_edit.c` holds the buffer operations (insert, delete range, word bounds,
cursor moves) on a byte buffer with no drawing, so most tests need no
backend.

## Programs

- `uidemo`: a name field (activate prints it), a password field, a field
  with max length 5, a disabled field with text.
- `uitest`: a mode that creates fields, sets text, selects, flushes against
  the real WM; checks the max-length refusal.

## Tests (host, `sdk/ui/test/`)

- `ui_edit.c`: insert ASCII and multibyte; replace a selection; Backspace
  and Delete at both ends and on multibyte chars; word bounds (spaces,
  punctuation, `_`, non-ASCII, start/end of text); Ctrl+Backspace/Delete;
  max length: insert dropped at the limit, a multibyte char that would
  pass it dropped whole.
- Field: CHANGED once per edit and never on `ui_widget_set_text`;
  set_text over the max refused (EINVAL, text kept); lowering the max cuts
  at a code point; `ui_field_select` clamps and snaps to code points;
  Enter with ACTIVATE callback -> callback, default button not clicked;
  without -> default button's CLICKED; Shift+arrows/Home/End select; Ctrl+A;
  control chars ignored; password draws `*` per code point and word moves
  jump to the ends; Tab focus selects all, click focus doesn't; click
  places the cursor (x to cell rounding); drag selects; drag past the right
  edge scrolls; scroll keeps the cursor visible (long text, End, Home).
- Blink: the timer runs only while focused with the window's keyboard;
  toggles the cursor line in the batch; a key restarts it; focus out
  cancels it (`ui_next_timeout` back to -1 when nothing else is armed).
- Disabled: no focus by Tab or click, disabled colors.

Board: `ui.t` runs the new uitest mode.

## Steps

1. `ui_edit.c` with its host tests.
2. `ui_field.c` (keys, mouse, scroll, blink, drawing), host tests.
3. `uidemo`, `uitest` mode, `ui.t`; board run of `ui.t`.
4. Docs: `.claude/modules/apps/ui.md` (the field, `ui_edit.c`), COVERAGE.md.

## Open (record in OPEN_QUESTIONS if still open after building)

- Blink period is a library constant (500 ms), not a `[ui]` key: the theme
  table from `THEME_GET` carries only colors. Making it configurable needs
  a protocol change (Andre's call).
- No read-only mode, no input filter (digits only), no undo: add when an
  app needs them.
- Password fields and the clipboard (9.2.13): copy/cut must be refused there.
