# Plan: task 9.2.10, group box, image, progress bar

Three small widgets of the widget library (`sdk/ui/`). **Needs 9.2.1
built** (`.claude/plans/ui-core.md` until it is developed; afterwards its
commit message and `.claude/modules/apps/ui.md`) and **9.2.2/9.2.3** (the
generic text `ui_widget_set_text`, `UI_MSG_FIT`, the conventions in
`.claude/plans/ui-label-button.md` or, once built, `ui.md`). Read DECISIONS
"Widget library (9.2)", "Widget library core (9.2.1)", "Basic widgets
(9.2.2-9.2.5)" and "Group box, image, progress bar (9.2.10)" first. The card's
image format (FVB) and commands: `~/prj/fortuna-graphics-card/doc/modules/images.md`.

## Decisions taken (Andre, 2026-12-07)

1. **Image: the program owns the slot.** The widget draws a card image slot
   the program allocated and uploaded itself (`wm_image_alloc`,
   `wm_upload`); it never uploads, frees or re-uploads. After kshell the
   program uploads again on `UI_LOST` (the library repaints anyway). Several
   widgets may show the same slot.
2. **Image: explicit size, centered.** The library can't ask the card an
   image's size, so width and height are required (0 = `EINVAL`, logged).
   The image is drawn centered in the widget (inside the frame, if any);
   what doesn't fit is clipped by the card. No scaling (the card has none).
   Optional sunken frame. No click event (wrap it in a custom widget for that).
3. **Group box: a real parent.** Children are placed relative to it, clipped
   to it, hidden/disabled with it; radios inside it form one radio group
   (radio groups are siblings sharing a parent, 9.2.4). Caption through
   `ui_widget_set_text`.
4. **Progress bar: a range, solid fill, optional percent text, an
   indeterminate (busy) mode; horizontal only.**

Chosen while planning (Claude, small): widget options are typed setters,
not `ui_widget_set_flags` bits (those are the core's); none of the three is
focusable; none emits events.

## Core addition (`sdk/ui/`, small)

```c
// During UI_MSG_PAINT only: narrows drawing to this rectangle (widget
// coordinates) cut by the widget's own clip, until the next call or the end
// of PAINT. Width or height 0: nothing drawn. Outside PAINT: EINVAL, logged.
int ui_draw_clip(ui_widget *w, int x, int y, int width, int height);
```
It sends `fc_set_clip` with the intersection, in client coordinates. The
next widget's clip in the flush replaces it anyway (each widget's drawing
starts with its own clip, 9.2.1). The progress bar's two-color text is its
first user.

## Group box (`ui_group.c`)

```c
ui_widget *ui_group_new(ui_widget *parent, int x, int y, int w, int h, const char *text);
```
- w and h required (0: `EINVAL`, logged); text may be NULL or "" (no caption).
- Look (Win95 etched frame): a rectangle starting at y = font height / 2,
  drawn twice: BEVEL_DARK at (0, top, w-1, h-1-top) and BEVEL_LIGHT offset
  by 1,1. The caption at x = 8, y = 0, with a FACE background 2 px wider on
  each side (it cuts the top line); TEXT, TEXT_DISABLED when disabled. One
  line only (text after a `\n` isn't drawn). A caption wider than w - 16 is
  clipped by the widget's clip.
- Children's coordinates start at the group box's top-left corner (the
  caption row included): programs place them below `ui_font_height(g)`.
  No content offset in the core.
- Mouse and keys: not handled (they bubble). `UI_MSG_FIT`: no change (no
  auto size).

## Image (`ui_image.c`)

```c
ui_widget *ui_image_new(ui_widget *parent, int x, int y, int w, int h,
                        int slot, int img_w, int img_h);
int ui_image_set(ui_widget *w, int slot, int img_w, int img_h);  // invalidates
int ui_image_set_frame(ui_widget *w, bool on);                   // invalidates
```
- `slot` -1 = empty (nothing drawn but the frame); otherwise 0-1023
  (else `EINVAL`, logged). `img_w`, `img_h` are the image's size in pixels
  (the program knows it from the FVB header it uploaded), needed to center;
  negative: `EINVAL`. The widget never checks that the slot holds an image
  (an empty card slot draws nothing).
- Paint: frame on: sunken `ui_draw_bevel` on the whole widget, inner area
  2 px in from each side; off: the whole widget. Image at
  `inner_x + (inner_w - img_w) / 2`, same for y (negative when larger:
  centered and clipped). No background fill: transparent pixels show the
  parent's FACE. Disabled: drawn the same (the card can't gray out an image;
  noted as open).
- Mouse and keys: not handled (they bubble).

## Progress bar (`ui_progress.c`)

```c
ui_widget *ui_progress_new(ui_widget *parent, int x, int y, int w, int h);
int ui_progress_set_range(ui_widget *w, int min, int max);  // min < max, else EINVAL; clamps value
int ui_progress_set(ui_widget *w, int value);               // clamped to the range
int ui_progress_value(ui_widget *w);                        // -1 + EINVAL on a bad widget
int ui_progress_set_text(ui_widget *w, bool on);            // centered "42%"
int ui_progress_set_busy(ui_widget *w, bool on);            // indeterminate mode
```
- w and h required (0: `EINVAL`, logged). Default range 0-100, value = min.
  Setting the same value doesn't invalidate (programs call it in loops).
- Paint: sunken `ui_draw_bevel`, inner area 2 px in, FIELD background, the
  filled part `inner_w * (value - min) / (max - min)` px wide (64-bit
  arithmetic: no overflow for any int range) in HIGHLIGHT. Disabled:
  TEXT_DISABLED fill.
- Percent text (when on, and not busy): `(value - min) * 100 / (max - min)`
  rounded down, then "%", centered. Drawn twice: `ui_draw_clip` to the
  filled part and HIGHLIGHT_TEXT, then to the rest and FIELD_TEXT, so a
  glyph on the boundary is split at the pixel.
- Busy: a block a quarter of the inner width (at least 8 px) moves 4 px
  per step back and forth (bounces at both ends). A repeating `ui_timer`
  of 50 ms runs while busy is on; turning busy off, or destroying the
  widget (`UI_MSG_DESTROY`), cancels it. Busy off shows the value again.
  The timer only invalidates; a hidden bar isn't painted (core rule), so
  no special case for hidden.
- Mouse and keys: not handled.

## Programs

- `uidemo`: a group box "Image" holding an image (the demo
  uploads a small FVB built into it, e.g. a 32x32 card icon as a C array,
  and re-uploads on `UI_LOST`), frame on; a second image with no slot
  (empty frame). A group box "Progress" with: a bar driven by a 100 ms
  timer from 0 to 100 and around again, with text; a bar with range
  -50..50 set by two buttons (-10/+10); a busy bar with a button toggling
  busy. A group box with two radios, showing they form one group.
- `uitest`: a mode that creates the three widgets (image with an uploaded
  slot, a busy bar) and flushes them against the real WM (no WM error after
  `wm_sync`), and one where the program destroys a busy bar and the loop
  runs on for 200 ms with no error (timer cancelled).

## Tests

Host (`sdk/ui/test/`, the fake backend's decoded lines):
- `ui_draw_clip`: the clip line is the intersection with the widget's clip;
  outside PAINT `EINVAL`; size 0 sends a 0-size clip; the next widget in the
  same flush starts with its own clip.
- Group box: w or h 0 -> `EINVAL`; caption line at x 8 with the FACE
  background; no caption -> no text line and an unbroken top edge; disabled
  -> TEXT_DISABLED; children painted after it and clipped to it; hiding it
  hides the children; disabling it disables them (`ui_widget_enabled`);
  radios in two group boxes are two groups (arrows in one don't change the
  other); a click inside reaches the child under it, a click on the frame
  bubbles to the window.
- Image: size 0 -> `EINVAL`; slot 1024, slot -2, negative image size ->
  `EINVAL`; centered position for smaller and larger images, with and
  without frame (the image line's x,y); slot -1 -> no image line;
  `ui_image_set` invalidates and changes the line; frame on/off adds/removes
  the bevel lines; a click bubbles to the parent.
- Progress: default range and value; set below min / above max clamp;
  `set_range` with min >= max -> `EINVAL` and the old range kept; a range
  change clamps the value; fill width at 0, 50, 100% and for a range
  -50..50 and 0..INT_MAX (no overflow); the same value twice -> no repaint;
  text "0%", "50%", "100%", two clips and two text lines with the two
  colors; text off -> no text; busy -> a 50 ms repeating timer, the block
  moves 4 px per tick and bounces at both ends (fake clock); busy off
  cancels the timer and shows the value; destroy while busy cancels the
  timer (no callback after destroy); disabled fill color.

Board: `ui.t` runs the new uitest modes.

## Steps

1. Core: `ui_draw_clip`, host tests.
2. Group box, host tests.
3. Image, host tests.
4. Progress bar, host tests.
5. `uidemo` additions, `uitest` modes, `ui.t`; board run of `ui.t`.
6. Docs: one paragraph per widget in `.claude/modules/apps/ui.md`,
   `ui_draw_clip` in its drawing section; COVERAGE.md for the new `ui.t`
   lines. One commit (9.2.10), deleting this plan.

## Open (record in OPEN_QUESTIONS if still open after building)

- A disabled image looks the same as an enabled one (no gray-out on the
  card; a dither overlay could be drawn later if Andre wants one).
- Busy animation speed (50 ms, 4 px) and block size: Andre checks on screen;
  each step sends a repaint of the whole bar to the WM.
- Group box metrics (caption at x 8, frame from half the font height):
  chosen to look like Win95; Andre checks on screen.
- No vertical progress bar (Andre: not needed now).
