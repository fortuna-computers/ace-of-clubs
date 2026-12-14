# Plan: slider widget `ui_slider` (11.9a)

One DEVELOP session, one commit. Needs nothing beyond the widget library as
it is. Used next by the `synth` program (11.9b, [`synth-app.md`](synth-app.md)) and later by
the volume button (11.8).

## Goal

A horizontal slider in `sdk/ui/`: a track and a thumb, set by mouse or
keyboard, sending `UI_CHANGED` as the user moves it.

## Decisions

- `.claude/modules/apps/ui.md`: "Slider (11.9a)".
- What the code needs beyond the entry (in `sdk/ui/ui.h`, a new section
  `// ---- Slider (task 11.9a) ----` after the progress bar, modeled on it):
  ```c
  // A horizontal slider: a track and a thumb. Range default 0-100, value
  // the minimum, step 1. Focusable. Mouse: a click on the track moves the
  // thumb there and a drag follows the pointer; the wheel moves one step
  // (up = more). Keys: Left/Right one step, PgDn/PgUp a tenth of the range
  // (at least one step), Home/End the ends. UI_CHANGED (arg NULL) on every
  // change by the user (each drag step that changes the value); the calls
  // below are silent. No label: put a ui_label next to it.
  ui_widget *ui_slider_new(ui_widget *parent, int x, int y, int w, int h);
  // min < max (else EINVAL, nothing changes); the value is clamped.
  int ui_slider_set_range(ui_widget *w, int min, int max);
  int ui_slider_set(ui_widget *w, int value);     // clamped; same value: no repaint
  int ui_slider_value(ui_widget *w);              // -1 and EINVAL for another kind
  int ui_slider_set_step(ui_widget *w, int step); // EINVAL below 1
  ```
  w and h required (0 → EINVAL, like `ui_progress_new`). Unhandled keys
  (letters, Tab, Esc, Up/Down) are not consumed, so they bubble to the
  parent: `synth` relies on that.
- Look: a sunken 4 px track centered vertically, inset by half the thumb's
  width at each end; a raised thumb 10 px wide, the widget's full height
  minus 2; the dotted focus rectangle around the whole widget when focused;
  grayed when disabled. Value ↔ x: linear over the inset track, rounded to
  the nearest step from min.

## Steps

Read "Adding a widget" in `.claude/modules/apps/ui.md` first: it lists what a
widget task touches.

1. `sdk/ui/ui_slider.c` (state: min, max, value, step, dragging), the
   section in `ui.h` above, private declarations in `ui_internal.h` if any.
   Touch `kernel/main/rom.cmake` (the `ui_*.c` glob).
2. Host tests `sdk/ui/test/test_ui_slider.c` on the fake backend, a block in
   `test/host.mk` (`UI_TESTS`). Cases: defaults (0-100, 0, step 1); set
   clamps both ends and is silent (no `UI_CHANGED`); set_range with min >= max
   → EINVAL and nothing changes; range change clamps the value; step < 1 →
   EINVAL; another kind of widget → EINVAL on each call; Left at min and
   Right at max send no event; Right with step 5 from 0 → 5, one event;
   PgUp on 0-100 → 10, on 0-5 → 1 (at least one step); Home/End; a click at
   the track's far right → max, at its far left → min, mid → about half;
   drag from left to right sends several events, never two with the same
   value; wheel up/down; a letter key and Tab are not consumed (bubble to a
   parent proc that records them); disabled: mouse and keys ignored.
3. `programs/tests/uitest/uitest.c`: `test_slider()` (create, set, range,
   value, step, the EINVAL cases); `test/board/ui.t` already matches the
   total line, so only its count may change.
4. `programs/tests/uidemo/uidemo.c`: a "Slider" window: three sliders (0-100,
   0-10 step 1, -50..50) each with a label showing its value, updated on
   `UI_CHANGED`. Reachable as `uidemo slider` like the other windows.
5. Docs: `doc/developer/gui/ui-widgets.md` a "Slider" section (after
   "Progress bar"); `doc/developer/gui/widgets.md` a row in the table;
   `.claude/modules/apps/ui.md` Code map (`ui_slider.c`, the test);
   `.claude/COVERAGE.md` (`ui.t`'s new checks; "Checks by hand": the slider's
   look and drag in `uidemo slider`).
6. `make test`, build, `make board-test BOARD_TEST_ARGS="ui"`.
7. Commit (`git add -A`, "UI: 11.9a slider widget ui_slider"), delete this
   plan, mark 11.9a done in `TASKS.md`. Push.

## Open

- Vertical sliders, tick marks, a built-in value label: not needed now.
- No Lua binding in `ui.so` yet (add when a Lua program wants one).
