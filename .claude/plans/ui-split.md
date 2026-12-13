# Plan: 9.5b Split widget (`ui_split`)

## Goal
A library widget in `sdk/ui/` that divides its area into two panes with a draggable bar:
the IDE's tree | editor and editor / output (9.5e2, 9.5e4), later the file manager's panes.
One layer, one tested commit. Effort S.

## Decisions
See `modules/apps/ui.md`, Decisions, "Tabs, split and folder picker (9.5a-c) planned". What
the code needs beyond it:

```c
// ---- Split (task 9.5b) ------------------------------------------------------
typedef enum { UI_SPLIT_LEFT_RIGHT, UI_SPLIT_TOP_BOTTOM } ui_split_dir;
// Two panes (plain container widgets, ui_split_pane) and a 4-px bar between them.
ui_widget *ui_split_new(ui_widget *parent, int x, int y, int w, int h, ui_split_dir dir);
ui_widget *ui_split_pane(ui_widget *s, int pane);       // 0 left/top, 1 right/bottom
// Which pane keeps its size when the split is resized (default 0); the other takes the rest.
int ui_split_set_fixed(ui_widget *s, int pane);
// The fixed pane's size in pixels (width or height), clamped to the minimums.
int ui_split_set_size(ui_widget *s, int px);
int ui_split_size(ui_widget *s);
int ui_split_set_min(ui_widget *s, int min0, int min1);  // default 16 and 16
// Hide a pane: the other fills the split, no bar. Hiding both: EINVAL.
int ui_split_show(ui_widget *s, int pane, bool on);
```
Events: `UI_SPLIT_LAYOUT` (arg NULL): the panes' sizes changed for any reason (drag, the
split moved or resized, set_size, show); the program lays out the panes' children then (the
library has absolute positions only). `UI_CHANGED` (arg NULL) once when a user drag ends
with a new size (to save it). Append `UI_SPLIT_LAYOUT` at the end of the widget events.
Pane numbers other than 0/1: -1 EINVAL.

## What exists (don't rebuild)
- "Adding a widget" in `modules/apps/ui.md`. The scrollbar's thumb drag (`sdk/ui/ui_scroll.c`)
  is the model for press-drag-release with the WM's pointer grab (gui.md: grab from press to
  release, so motion keeps coming outside the widget).
- Panes are created with `ui_widget_new(s, pane_proc, ...)` and a proc that only paints the
  background (`FACE`); `ui_widget_move` resizes them; `UI_MSG_RESIZE` (`ui.h:255`) tells the
  split it was moved.

## Steps
1. **`sdk/ui/ui_split.c`** (new; touch `kernel/main/rom.cmake`): state = dir, fixed, size,
   min0/min1, shown[2], drag (active, offset). A pure `ui__split_layout(total, ...)` gives
   the two pane rectangles and the bar (tested alone): clamp size to `[min_fixed, total - 4 -
   min_other]`, and when total is too small for both minimums, the fixed pane gets
   `total - 4 - min_other` but not below 0.
   - Paint: the bar in `FACE` with a 1-px `EDGE` line on each side (the panes paint
     themselves).
   - Mouse: press on the bar starts a drag; motion moves it (relayout, `UI_SPLIT_LAYOUT`, no
     `UI_CHANGED` yet); release ends it and emits `UI_CHANGED` if the size changed.
   - `UI_MSG_RESIZE`: relayout keeping the fixed pane's size, emit `UI_SPLIT_LAYOUT`.
2. **`ui.h`**: the section after the tab strip's (9.5a) or the progress bar's; the event.
3. **Host tests** `sdk/ui/test/test_ui_split.c` (add to `kernel/Makefile`'s list): layout
   both directions; fixed pane 0 vs 1 on resize; minimums clamp set_size and drags; too small
   a split; drag emits LAYOUT per motion and CHANGED once at release (none when released where
   it started); hidden pane: the other fills, bar not hit-testable; showing it back restores
   the size; children of a pane are clipped to it; bad pane → EINVAL.
4. **Board/by hand**: `uitest` `test_split()` (sizes after set_size and a resize); `uidemo`
   window "split": left/right split whose right pane holds a top/bottom split, each pane a
   label that the LAYOUT callback stretches.
5. **Docs (same commit)**: `doc/developer/gui/ui-widgets.md` new "## Split" (API, events, the
   layout pattern with an example callback); `modules/apps/ui.md` Code map: `ui_split.c`.
   Delete this plan; mark 9.5b done in `TASKS.md`.

## Open
- No keyboard way to move the bar; no collapse-by-double-click.
