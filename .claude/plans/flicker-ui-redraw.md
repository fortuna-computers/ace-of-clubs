# 16.28c: sdk/ui redraws less (caret, typing, scroll bar)

## Goal
Notepad's and the IDE's windows stop flickering while typing and while the caret blinks; a dragged scroll bar thumb stops flickering (Andre, 2026-12-15).

## Decisions
ui.md "GUI flicker (16.28)", part (2). The paint model (`sdk/ui/ui_paint.c:1-9`, `paint_tree` at :161): each widget has one dirty rectangle; a flush paints it behind a card clip, so a widget's fill is cut to the dirty area. The flicker comes from what is invalidated and from fill-then-text inside it.

## Steps
0. Read 16.28a's result: confirm the text area and the IDE editor repaint whole on a key or a blink. If the IDE's flicker comes from elsewhere (tabs, status, the output pane), fix that source in this task or tell Andre if it is large.
1. Caret: `ui__caret` (`ui_textedit.c`) keeps the rectangle where the caret was last drawn (set by the widget's paint); `blink_tick` (:34-49) invalidates that rectangle, not the whole widget. Applies to `ui_area` and `ui_field`. Check `ui_code`'s caret (`sdk/ui/code/`) and do the same if it invalidates the whole view.
2. Typing in `ui_area`: the edit paths (`ui_area.c` invalidations at :713-728, :834, :871) invalidate only the rows that changed: the cursor's row for an insert or delete within a line, that row down to the end when the row count or wrapping changes, the whole view on a scroll (16.28d makes that cheaper).
3. Row painting in `ui_area`'s `paint` (:282): no whole-widget fill. The bevel and the corner box are drawn only when the dirty area touches them; each row draws its text runs with their background color (`ui_draw_text`'s bg, `ui_paint.c:348`) and fills only the part of the row past its text and the padding. Same treatment for `ui_field` if it fills before its text.
4. Scroll bar (`ui_scroll.c`): a value change invalidates the old and the new thumb rectangles only; the track under the old thumb is painted, not the whole bar.
5. Tests: host tests over the fake backend, which decodes draw batches (`sdk/ui/test/fake_backend.h`): a blink tick dirties only the caret's cell; a key in the middle of a line repaints one row and no full-widget fill rectangle; Enter repaints from the row down; a scroll value change paints two thumb-sized areas. Existing `test_ui_area.c`, `test_ui_field.c`, `test_ui_scroll.c` still pass. Board: `ui.t`. Andre checks typing in Notepad and the IDE by hand (COVERAGE "Checks by hand").
6. Docs: `doc/developer/gui/ui.md`'s painting section if it says a widget repaints whole. Delete this plan in the commit.
