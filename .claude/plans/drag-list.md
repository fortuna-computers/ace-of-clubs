# Plan: 9.9a1 Drag and drop: core and list box (`sdk/ui`)

## Goal
In-window drag-and-drop in the widget library, with the list box as source and
target, plus `UI_ACTIVATE` on a list row's double-click. For the file manager
(9.9). One layer (the library), one tested commit. Effort M.

## Decisions
See `modules/apps/ui.md`, Decisions, "Drag and drop (9.9a)". What the code
needs beyond it:

```c
// ---- Drag and drop (task 9.9a) ---------------------------------------------
// Events (appended at the end of the widget events, whatever is last then):
//   UI_DRAG_BEGIN  source: the user started dragging selected rows; set
//                  d->accept = true to start a drag (arg ui_drag *)
//   UI_DRAG_OVER   target under the pointer, on each move; set d->effect
//                  (arg ui_drag *; effect comes in as UI_DROP_NONE)
//   UI_DROP        target: released with an effect != NONE (arg ui_drag *)
//   UI_DRAG_END    source: the drag is over, dropped or not (arg ui_drag *;
//                  effect: what the drop did, NONE when cancelled)
typedef enum { UI_DROP_NONE, UI_DROP_COPY, UI_DROP_MOVE } ui_drop_effect;
typedef struct {
    ui_widget *source;      // the widget the drag started on
    int x, y;               // the pointer, in the receiving widget's coordinates
    unsigned mods;          // UI_MOD_* held now
    bool accept;            // UI_DRAG_BEGIN: set by the source's callback
    ui_drop_effect effect;  // UI_DRAG_OVER: set by the target's callback
} ui_drag;
// List box helpers (task 9.9a):
int ui_list_row_at(ui_widget *w, int x, int y);   // the row at x, y (widget coords), -1: none
int ui_list_set_drop_row(ui_widget *w, int index); // outline a row as drop target, -1: none
```

- Threshold: 4 px from the press in x or y (`UI_DRAG_THRESHOLD`, private).
- Only a press **without** Ctrl/Shift on an **already-selected** row arms a
  drag: the press then must not change the selection yet (Explorer: the click's
  "select only this row" happens on release if no drag started). Any other
  press keeps today's code path untouched.
- A drag in progress: the window's capture stays on the source (pointer grab
  already holds it); `ui_input.c`'s motion hit-tests (its `hit()`) and sends
  `UI_DRAG_OVER` to the widget under the pointer through `ui_emit` (no callback:
  effect NONE). Moving off a widget: that widget gets no message; the program
  clears its drop row when the next `UI_DRAG_OVER` goes to another widget or on
  `UI_DRAG_END` (document it). Esc (key down during a drag) cancels.
- Auto-scroll: while dragging over a list, within one row height of its top or
  bottom edge, scroll one row per 100 ms (a `ui_timer`, cancelled when the
  pointer leaves the band or the drag ends).
- Double-click on a row: the DOWN with `double_click` selects as a plain click
  would, then emits `UI_ACTIVATE` (same as Enter). Never in a drop-down's list.
- Drop row look: a 1 px rectangle in the selection color around the row's text
  area; cleared by `ui_list_set_drop_row(w, -1)`, by `ui_list_clear`, and when
  the row is removed.

## Steps
1. `ui.h`: the events, `ui_drag`, `ui_drop_effect`, the two list helpers, with
   comments in the header's style (they feed `doc/developer/gui/`).
2. New `sdk/ui/ui_drag.c`: the drag state (one per process: `source`, start
   point, active flag, auto-scroll timer), `ui__drag_arm(w, x, y)`,
   `ui__drag_motion(root, x, y, mods)` (returns 1 when it handled the move),
   `ui__drag_release(...)`, `ui__drag_cancel()`; declared in `ui_internal.h`
   (new section + file list line). Touch `kernel/main/rom.cmake` (the glob).
3. `ui_input.c`: motion, button-up and key-down call into `ui_drag.c` first
   when a drag is armed or active; a widget destroyed mid-drag (source or
   target) cancels it (`ui_widget.c` destroy path).
4. `ui_list.c`: the arm-on-selected-row rule, deferred selection on release,
   `row_at` exported as `ui_list_row_at`, drop row field and paint, auto-scroll
   hook, double-click `UI_ACTIVATE`.
5. `uitest`: a `drag` mode or window: two lists, drag rows from one to the
   other (move; Ctrl copy), printing each event; `uidemo` gets nothing.
6. Docs: `doc/developer/gui/ui-widgets.md` (list box: double-click,
   `ui_list_row_at`, `ui_list_set_drop_row`), `doc/developer/gui/ui.md` (a
   "Drag and drop" section: the four events, `ui_drag`, the flow, that the
   payload is the program's); `modules/apps/ui.md` Code map: `ui_drag.c`.
   Remove "double-click" from ui.md's open question on lists.

## Tests (host, `sdk/ui/test/test_ui_drag.c`, over `fake_backend`; add to the Makefile's list)
- Press on a selected row, move 3 px: no `UI_DRAG_BEGIN`; 4 px: one.
- BEGIN with no callback / callback not accepting: the old behavior (the drag
  extends the selection as today; existing `test_ui_list.c` still passes).
- Press on an unselected row and drag: no BEGIN (selection drag as today).
- Ctrl+press / Shift+press on a selected row: no BEGIN.
- Accepted: moves over a second list send OVER with its coordinates and mods;
  the target sets COPY; release: one DROP to the target, then END to the
  source with effect COPY; order checked.
- Release over a widget whose OVER left NONE: no DROP, END with NONE.
- Release over the source itself: OVER goes to the source too (it may refuse).
- Esc mid-drag: END with NONE, no DROP; later moves send nothing.
- Press on a selected row of a multi-selection and release without moving:
  the selection becomes that row only (deferred click).
- Target destroyed mid-drag: no crash, END with NONE. Source destroyed: no END
  (it's gone), the drag state cleared.
- Auto-scroll: hold over the bottom band, `fake_advance(100)` three times: top
  moves 3 rows; leave the band: stops.
- `ui_list_row_at`: inside rows, below the last row (-1), on the scrollbar (-1).
- `ui_list_set_drop_row`: out of range EINVAL; paint log shows the outline; the
  row removed clears it.
- Double-click on a row: `UI_ACTIVATE` once, the row selected; double-click
  below the rows: nothing; drop-down list: unchanged.

Board: `uitest drag` by hand (Andre): drag between the two lists with the
mouse. `make test` and the board battery's `ui.t` must still pass.

## Open
- Lua binding of drag-and-drop: not planned (OPEN_QUESTIONS "File manager (9.9)").
