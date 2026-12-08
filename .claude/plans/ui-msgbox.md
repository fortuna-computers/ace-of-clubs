# Plan: task 9.2.12b, message box and input box

Ready-made dialogs on top of 9.2.12a's `ui_dialog_*`: a message box (text,
icon, OK / OK-Cancel / Yes-No / Yes-No-Cancel) and an input box (prompt,
text field, OK/Cancel), each asynchronous with a blocking `_run` form.
**Needs 9.2.12a (`ui-dialog.md`): develop it first.** Read first: DECISIONS
"Dialogs (9.2.12)", "Basic widgets (9.2.2-9.2.5)"; `sdk/ui/ui.h` (dialogs,
label, button, field); `sdk/ui/ui_dialog.c`, `ui_text.c`, `ui_paint.c`,
`ui_backend.h`.

## Decisions taken (Andre, 2026-12-07)

1. Message box buttons: OK, OK/Cancel, Yes/No, Yes/No/Cancel. Results
   `UI_ID_OK`, `UI_ID_CANCEL`, `UI_ID_YES`, `UI_ID_NO` (9.2.12a). Esc and
   the close box give Cancel, or No when there is no Cancel button (so
   OK alone gives OK). A flag picks the default button (else the first).
2. Icons: none, info, warning, error, question, drawn with the card's
   shapes (no images).
3. Text: `\n` breaks lines; long lines wrap at words, at most about 2/3 of
   the screen's width; the box fits its contents.
4. Input box: prompt label, a text field holding `initial` all selected,
   OK/Cancel; a password flag; no validation hook. The async form gives
   the text during the done callback only (the library's copy); the
   blocking form copies it into the caller's buffer.
5. Both are built on `ui_dialog_new` / `ui_dialog_end` (one mechanism).

## API (`sdk/ui/ui.h`)

```c
// Message box flags: one button set | one icon | one default.
#define UI_MB_OK            0x000
#define UI_MB_OK_CANCEL     0x001
#define UI_MB_YES_NO        0x002
#define UI_MB_YES_NO_CANCEL 0x003
#define UI_MB_INFO          0x010
#define UI_MB_WARNING       0x020
#define UI_MB_ERROR         0x030
#define UI_MB_QUESTION      0x040
#define UI_MB_DEFAULT2      0x100   // the second button is the default
#define UI_MB_DEFAULT3      0x200   // the third

// A message box over owner (NULL: centered on the screen). cb (may be NULL)
// is set as the box's UI_DIALOG_DONE callback. Returns the box (a dialog:
// ui_dialog_end closes it), or NULL and errno (EINVAL: unknown flags, a
// default past the last button, NULL text).
ui_window *ui_message_box(ui_window *owner, const char *title, const char *text,
                          unsigned flags, ui_cb cb, void *user);
// Blocking: the result, or -1 and errno (ui_dialog_run's).
int ui_message_box_run(ui_window *owner, const char *title, const char *text, unsigned flags);

#define UI_IB_PASSWORD 0x01

ui_window *ui_input_box(ui_window *owner, const char *title, const char *prompt,
                        const char *initial, unsigned flags, ui_cb cb, void *user);
// The box's text, valid until its UI_DIALOG_DONE callback returns; NULL
// (EINVAL) for anything but an input box.
const char *ui_input_box_text(ui_window *box);
// Blocking: copies the text into buf (NUL-ended, the field's limit is
// size - 1 bytes, so nothing is cut) when the result is UI_ID_OK; buf is
// untouched otherwise. size < 2: EINVAL.
int ui_input_box_run(ui_window *owner, const char *title, const char *prompt,
                     const char *initial, unsigned flags, char *buf, size_t size);
```

`initial` NULL means empty; `prompt` NULL means no prompt line. Async input
boxes keep the field's default limit (255 bytes).

## Layout (provisional numbers, Andre checks on the board)

- Margins 12 px, gaps 8 px, the window's font (0 by default).
- **Message box:** icon 32x32 at the top left (when set), the text to its
  right (12 px gap), top-aligned; the buttons in one row below, centered,
  all the width of the widest (min 64, the button's own fit), 8 px apart.
  Text width: its widest wrapped line, at most `2 * screen_w / 3` less the
  margins and icon. Box width = max(content, buttons row) + margins (the
  title is the WM's and is cut there if longer).
- Buttons Yes/No/Cancel, OK/Cancel: labels "OK", "Cancel", "Yes", "No"
  (English, no translation layer). Default button = the window's default
  (Enter); Cancel (or No, or OK when alone) = the window's cancel (Esc).
  The default button gets the focus.
- **Input box:** the prompt (wrapped as the message box's text) above the
  field; the field as wide as the prompt, at least 30 cells, at most the
  same 2/3 limit; OK/Cancel below, right-aligned. OK is the default, Cancel
  the cancel; the field has the focus with all its text selected.
- The screen width: from the backend (the WM's WELCOME); add a
  `uib_screen(int *w, int *h)` if the backend has none.

## Text wrap

A pure helper in `ui_text.c`: `char *ui__wrap(const char *text, int width,
int (*measure)(void *ctx, const char *s, size_t n), void *ctx)` returns a
malloc'd copy with `\n` where lines break: at spaces (the space dropped),
keeping the program's own `\n`s; a word wider than the line breaks between
code points; trailing spaces of a line dropped. The label then shows it
(labels already do `\n`).

## Icons

A small private widget proc in the new `ui_msgbox.c` draws the icon:
- info: filled circle, palette blue, white "i";
- question: filled circle, blue, white "?";
- warning: filled triangle (yellow, black edge), black "!";
- error: filled circle, red, white "x" (two thick lines).
The triangle needs a filled polygon: a private `ui__draw_polygon` in
`ui_paint.c` over `fc_polyline(..., filled)` (public only when a second
user needs it). Fixed palette colors, not theme roles (provisional).

## Steps

1. `ui__wrap` + host tests.
2. `ui__draw_polygon` (private), `uib_screen` if needed.
3. `sdk/ui/ui_msgbox.c`: message box (layout, buttons, icon widget,
   result mapping through each button's `UI_CLICKED` → `ui_dialog_end`).
4. `sdk/ui/ui_inputbox.c`: input box (text copy kept until after the DONE
   callback, then freed with the dialog).
5. The `_run` forms: `ui_dialog_run` on the box; the input box copies the
   text from inside its own DONE hook (before the program's callback,
   which the blocking form doesn't set).
6. Touch `kernel/main/rom.cmake`; add both files to the Code map in
   `.claude/modules/apps/ui.md`.
7. `uidemo` "Dialogs" window: buttons for each button set and icon, an
   input box and a password input box, the result shown in a label.
8. `uitest` checks and `.claude/COVERAGE.md`.

## Tests

Host (`sdk/ui/test/test_ui_msgbox.c`, fake backend, a measure of 7 px per
code point):
- Wrap: short text unchanged; a break at the last space that fits; the
  program's `\n` kept (and `\n\n` an empty line); a word longer than the
  width cut between code points (UTF-8 multi-byte not split); trailing and
  doubled spaces at a break; empty text; width smaller than one character
  (one per line, never an empty loop).
- Message box: each button set creates the right buttons in order; each
  button's click gives its result; Esc gives Cancel (OK/Cancel,
  Yes/No/Cancel), No (Yes/No), OK (OK); the close box the same as Esc;
  `UI_MB_DEFAULT2` makes the second button default and focused;
  `UI_MB_DEFAULT3` with two buttons → NULL/EINVAL; unknown flag bits →
  EINVAL; NULL text → EINVAL; the box size grows with the text and stops
  at the 2/3 limit (then wraps); with an icon the box is wider by icon +
  gap; NULL owner passes owner 0.
- Input box: initial text in the field, all selected, field focused;
  Enter → OK and `ui_input_box_text` gives the typed text inside the
  callback; Esc → Cancel; password flag sets the field's password mode;
  `ui_input_box_text` on a message box → NULL/EINVAL; `_run` with a timer
  that types and clicks OK: buf filled; Cancel: buf untouched; size 1 →
  EINVAL; the field's limit is size - 1.

Board (`uitest`): a message box over a window has the expected size range
and is centered (GEOMETRY); `ui_message_box_run` ended by a timer calling
`ui_dialog_end(box, UI_ID_YES)` returns `UI_ID_YES`; the same for an input
box ended with OK: `buf` holds `initial`.

Manual (`uidemo`, Andre): looks of the icons and layout, Enter/Esc/Tab,
password box, long text wrapping.

## Open (provisional, record in OPEN_QUESTIONS)

- Layout numbers and the 2/3 width limit; icon colors from the fixed
  palette (no theme roles); English button labels.
- No validation hook in the input box; no multi-line input; no "don't ask
  again" check box; no custom button labels (use `ui_dialog_new`).
