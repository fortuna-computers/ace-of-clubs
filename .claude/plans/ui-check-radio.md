# Plan: task 9.2.4, check box and radio button

Two widgets of the widget library (`sdk/ui/`). **Needs 9.2.1 and 9.2.2/9.2.3
built**: this plan uses their generic text (`ui_widget_set_text`), size-0
fit (`UI_MSG_FIT`), `UI_CHANGED`, `ui_draw_circle` and `ui_utf8.c`
(`.claude/plans/ui-label-button.md` until developed; then its commit message
and `.claude/modules/apps/ui.md`). Read DECISIONS "Basic widgets
(9.2.2-9.2.5)" first.

## Decisions taken (Andre, 2026-12-07)

1. **Radio groups by parent:** the radios that share a parent form one group.
   A second group needs a second container (a plain `ui_widget_new` child
   today, the group box of 9.2.10 later). Other widgets under the same
   parent don't matter.
2. **A radio group is one Tab stop**: Tab lands on the selected radio (or
   the first one, when none is selected); the arrow keys move the selection.
3. **Two states** for check boxes (no "mixed").
4. **`UI_CHANGED` for user actions only**; `ui_check_set`/`ui_radio_set` are
   silent.

## API

```c
ui_widget *ui_check_new(ui_widget *parent, int x, int y, int w, int h, const char *text);
int  ui_check_set(ui_widget *w, bool on);
bool ui_check_get(ui_widget *w);
ui_widget *ui_radio_new(ui_widget *parent, int x, int y, int w, int h, const char *text);
int  ui_radio_set(ui_widget *w);          // selects w, clears its group
bool ui_radio_get(ui_widget *w);
ui_widget *ui_radio_selected(ui_widget *parent);   // NULL: none (or no radio there)
// UI_CHANGED, arg NULL: check box toggled by the user; radio selected by the user
// (emitted on the radio that became selected only)
```
A new radio starts unselected; a group may have none selected (the program
selects the initial one). `ui_check_get`/`ui_radio_*` on the wrong kind of
widget: `EINVAL`, logged (`false`/NULL for the bool/pointer ones, with
errno set).

## Core addition: Tab stops

`UI_MSG_TAB_STOP` (arg NULL): the core's Tab / Shift+Tab ask each focusable,
enabled, visible candidate; 1 = may take the focus by Tab, 0 = skip.
`ui_default_proc` answers 1. The radio answers 1 if it is selected, or if no
radio of its group is selected (enabled and visible ones counted) and it is
the first of them in tab order. Clicks and `ui_widget_focus` don't ask.

## Look (`ui_check.c`, `ui_radio.c`; shared bits in a private header)

- Box 13x13 at x 0, vertically centered: check box = sunken bevel with
  FIELD inside, check mark = two lines (3 px thick) in FIELD_TEXT; radio =
  circle r 6, FIELD filled, EDGE outline, dot r 2 in FIELD_TEXT when
  selected. Pressed (mouse held inside): inside drawn in FACE instead of
  FIELD.
- Text at x 18, TEXT (TEXT_DISABLED and the mark in TEXT_DISABLED when
  disabled); one line (`\n` not split).
- Focus: `ui_draw_focus` around the text (1 px margin).
- Fit: width = 18 + text width + 2; height = max(13, font height) + 4.

## Behavior

- Mouse: left press anywhere on the widget -> pressed look; release inside
  -> check box toggles, radio selects (nothing if already selected); emit
  `UI_CHANGED` when the state changed. Release outside: nothing.
- Keys (focused): Space down -> pressed look, Space up -> same as a click
  (a focus change in between cancels it). Enter bubbles (default button).
- Radio arrows: Up/Left -> previous, Down/Right -> next enabled, visible
  radio of the group in tab order, wrapping; it becomes selected and
  focused, `UI_CHANGED` on it. A single radio: arrows do nothing. Check
  box: arrows bubble.
- `ui_radio_set` on a disabled or hidden radio works (program's call). A
  selected radio that gets disabled stays selected.
- Destroying the selected radio leaves the group with none selected.
- Parent destroyed: radios go with it (9.2.1); `ui_radio_selected` on a
  parent without radios returns NULL, errno 0 (not an error).

## Programs

- `uidemo`: two check boxes (one disabled), two radio groups in two plain
  containers, a label showing the current choices (updated from
  `UI_CHANGED`).
- `uitest`: a mode that creates them and flushes against the real WM.

## Tests (host, `sdk/ui/test/`)

- Check box: click toggles and emits CHANGED once; release outside: no
  change; Space toggles; Space down + Tab away: no toggle; `ui_check_set`
  silent; disabled: no toggle by mouse or key; mark drawn only when on.
- Radio: click selects and clears the sibling radios, not radios under
  another parent; click on the selected radio: no CHANGED; `ui_radio_set`
  silent; `ui_radio_selected` before/after; arrows move and wrap, skipping
  disabled and hidden radios, emit CHANGED, move the focus; one radio:
  arrows nothing; destroy the selected one -> none selected.
- Tab stops: Tab lands on the selected radio, skips the others; with none
  selected, lands on the first; Shift+Tab into a group from below lands on
  the selected one too; two groups are two stops; a disabled selected radio:
  the group's first enabled radio is the stop.
- Wrong kind: `ui_check_get` on a button -> EINVAL, logged.
- Fit sizes; disabled colors.

Board: `ui.t` runs the new uitest mode.

## Steps

1. `UI_MSG_TAB_STOP` in the core's Tab code, host tests.
2. Check box, host tests.
3. Radio, host tests.
4. `uidemo`, `uitest` mode, `ui.t`; board run of `ui.t`.
5. Docs: `.claude/modules/apps/ui.md` (widgets section, Tab stops),
   COVERAGE.md.

## Open (record in OPEN_QUESTIONS if still open after building)

- Box size 13 and the check mark's shape: checked by Andre on screen.
- Radio `UI_CHANGED` only on the newly selected radio (programs wanting the
  group's value call `ui_radio_selected(parent)`).
