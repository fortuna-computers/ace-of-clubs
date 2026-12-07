# Plan: tasks 9.2.2 and 9.2.3, label and button

The first real widgets of the widget library (`sdk/ui/`), and the
conventions every later widget follows: the generic text, auto-size,
`UI_CHANGED`/`UI_CLICKED`. **Needs 9.2.1 built** (`.claude/plans/ui-core.md`
until it is developed; afterwards its commit message and
`.claude/modules/apps/ui.md`). Read DECISIONS "Widget library (9.2)",
"Widget library core (9.2.1)" and "Basic widgets (9.2.2-9.2.5)" first.
Check box/radio (`ui-check-radio.md`) and the text field (`ui-field.md`)
build on what this plan adds.

## Decisions taken (Andre, 2026-12-07)

1. **Generic text.** Every widget with a text (caption or contents) uses
   `ui_widget_set_text` / `ui_widget_text`; typed functions only for state
   that belongs to one widget kind. Custom widgets can take part.
2. **Size 0 = fit the text.** A width or height of 0 in a constructor is
   computed from the text and the widget's font; explicit sizes win. An
   auto dimension is recomputed on `ui_widget_set_text` (and
   `ui_widget_set_font`); once `ui_widget_move` sets a size, it is no longer
   auto.
3. **Callbacks fire for user actions only.** `ui_widget_set_text`,
   `ui_check_set`, `ui_radio_set` never call the program's callbacks (no
   feedback loops).
4. Label: lines split on `\n`, left/center/right alignment, no word wrap,
   text past the width is clipped (by the card's clip).

## Core additions (`sdk/ui/`, small, inside 9.2.1's shape)

```c
int ui_widget_set_text(ui_widget *w, const char *utf8);  // copied; sends UI_MSG_SET_TEXT
const char *ui_widget_text(ui_widget *w);   // never NULL ("" if none); valid until the next change
int ui_draw_circle(ui_widget *w, int cx, int cy, int r, int color, bool fill);  // card 0x26, for radios
enum { UI_CLICKED = UI_EVENT_WIDGET, UI_CHANGED, UI_ACTIVATE };  // UI_EVENT_WIDGET = 100
```
- The text is stored by the core in every widget (`char *text`, NULL = "").
  `UI_MSG_SET_TEXT` (arg: `ui_set_text *` = `{ const char *text; int error; }`):
  `ui_default_proc` replaces the copy, recomputes auto sizes (through
  `UI_MSG_FIT`, below) and invalidates. A proc that needs to check or react
  (the field: max length, cursor) handles it, then calls `ui_default_proc`.
  To refuse, it sets `error` (an errno value) and returns 1 without calling
  the default; `ui_widget_set_text` then returns -1 with that errno, logged.
- `UI_MSG_FIT` (arg `ui_size *`, in/out): the proc fills the size it wants
  for its text; the default proc leaves it. The core calls it at creation
  and on text/font changes, and applies only the dimensions still auto.
  Constructors keep "auto" bits per dimension in the widget.
- `ui_emit` returns 1 if a callback ran, 0 if none was set (the field's
  Enter uses it; say so in `ui.h`).
- Invalid UTF-8 in a text: logged (`ui: ui_widget_set_text: invalid UTF-8`),
  `EINVAL`. Helpers for UTF-8 (next/previous code point, count, validate) go
  in `ui_utf8.c` (host-tested); the field and the label use them.

## Label (9.2.2), `ui_label.c`

```c
ui_widget *ui_label_new(ui_widget *parent, int x, int y, int w, int h, const char *text);
#define UI_ALIGN_LEFT 0
#define UI_ALIGN_CENTER 1
#define UI_ALIGN_RIGHT 2
int ui_label_set_align(ui_widget *w, int align);  // bad value: EINVAL, logged
```
- Not focusable. Draws each line at `y = i * font height`, aligned in the
  widget's width; transparent background (the parent painted FACE). Color
  TEXT, TEXT_DISABLED when not enabled.
- Fit: width = longest line, height = lines * font height. Empty text: 0x0
  is legal (nothing drawn).
- Mouse and keys: not handled (they bubble, so a label on a clickable
  parent doesn't eat clicks).

## Button (9.2.3), `ui_button.c`

```c
ui_widget *ui_button_new(ui_widget *parent, int x, int y, int w, int h, const char *text);
// UI_CLICKED, arg NULL
```
- Focusable. Look (Win95-like, matching 9.1.1's frames): FACE background, raised
  bevel (`ui_draw_bevel`), text centered (lines split on `\n` like the label,
  centered as a block). Pressed: sunken bevel, text moved 1,1. Disabled:
  TEXT_DISABLED, no pressed look. Focus: `ui_draw_focus` 3 px inside the
  bevel. Default button (the window's `ui_window_set_default`): one more EDGE
  outline around the bevel (add `ui_widget *ui_window_default(ui_window *)`
  to the core to ask).
- Fit: width = text width + 24, at least 64; height = lines * font height + 8.
- Mouse: press (left button) -> pressed look; while captured, the look
  follows `inside` on MOUSE_MOVE; release inside -> `UI_CLICKED`; outside ->
  nothing. Other buttons: not handled.
- Keys when focused: Space down -> pressed look, Space up -> `UI_CLICKED`
  (a focus change in between cancels it); Enter (and keypad Enter) ->
  `UI_CLICKED` right away (a focused button wins over the default button).
  Esc and the rest bubble.
- `UI_MSG_DEFAULT_KEY` (Enter/Esc reaching the window's default/cancel
  button) -> `UI_CLICKED`.
- A button destroyed or disabled by its own `UI_CLICKED` callback is safe
  (deferred destroy, 9.2.1).

## Programs

- `uidemo`: a label (two lines, centered), "OK" (default) and "Cancel"
  (cancel) buttons that print to stdout, a disabled button, one auto-sized
  button whose text changes on each click.
- `uitest`: a mode that creates a label and buttons and flushes them against
  the real WM (no WM error after `wm_sync`), including a circle.

## Tests

Host (`sdk/ui/test/`, the fake backend's decoded lines):
- Text: set/get, copy (the caller's buffer may change), "" when unset,
  invalid UTF-8 refused, set_text invalidates; a proc refusing SET_TEXT
  leaves the old text; `ui_emit` returns 1/0.
- Fit: label with one and three lines; button minimum width 64; size 0 only
  in one dimension; set_text recomputes an auto size and not an explicit
  one; after `ui_widget_move` no more auto; font change refits.
- Label: alignment left/center/right (x of each text line); bad align
  EINVAL; disabled color; a click on a label over a custom widget reaches
  the custom widget.
- Button: press+release inside -> one CLICKED; release outside -> none; drag
  out and back in -> CLICKED; pressed look follows the pointer (bevel line
  in the batch); right button -> nothing; Space down/up -> CLICKED; Space
  down, Tab away, Space up -> none; Enter on a focused button -> CLICKED
  (not the default button); Enter elsewhere -> the default button's
  CLICKED; Esc -> the cancel button's; disabled -> no CLICKED by mouse, key
  or DEFAULT_KEY; default button has the extra outline; destroy inside its
  own CLICKED callback; `ui_widget_set_text` doesn't emit anything.
- `ui_utf8.c`: next/prev/count on ASCII, 2-, 3- and 4-byte sequences,
  invalid sequences.

Board: `ui.t` runs the new uitest mode.

## Steps

1. Core additions (text, FIT, `ui_emit`'s return, `ui_draw_circle`,
   `ui_window_default`, `ui_utf8.c`), host tests.
2. Label, host tests; commit 9.2.2.
3. Button, host tests; commit 9.2.3.
4. `uidemo`, `uitest` mode, `ui.t`; board run of `ui.t` (and `wm.t` if the
   WM was touched).
5. Docs: widget section in `.claude/modules/apps/ui.md` (the conventions
   above, one paragraph per widget); COVERAGE.md for the new `ui.t` line.

## Open (record in OPEN_QUESTIONS if still open after building)

- Button minimum width 64 and padding: chosen to look like the card demo;
  Andre checks on screen.
- No mnemonics (reserved flag in 9.2.1); no button image/icon.
