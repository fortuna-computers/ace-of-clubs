# Plan: 9.2.17c Tree view: dotted lines and icons

## Goal
The Win95 look for the tree of 9.2.17b: dotted lines joining siblings and parents,
and an optional icon per node (a card image slot). Needs 9.2.17b.

## Decisions (Andre, 2026-12-11)
1. Dotted lines (Win95: every other pixel, `UI_COLOR_EDGE` or the shadow color, as
   the focus rectangle's dots) join each node to its parent's vertical line, also at
   the top level (lines at root).
2. Icons: `ui_tree_set_icon(t, n, slot)` (slot -1: none, else 0-1023 as `ui_image`),
   one icon size per tree: `ui_tree_set_icon_size(t, w, h)` (default 0x0: none; the
   program uploads and re-uploads on `UI_LOST`, the tree never owns the slot).

## Steps
1. **Dots helper** (private, `sdk/ui/ui_paint.c`, declared in `ui_internal.h`):
   `int ui__draw_dots(ui_widget *w, int x1, int y1, int x2, int y2, int color)`, a
   horizontal or vertical dotted line through `fc_pixels`, factored out of
   `ui_draw_focus` (`ui_paint.c:355`; the focus rect then uses it). Dots on even
   absolute coordinates so lines in adjacent rows and after scrolling line up.
2. **Lines** in `ui_tree.c` paint, per visible row at depth d:
   - the horizontal from the box column's center to the text (or icon) start;
   - in the node's own column, a vertical from the row's top to its center, and on to
     the bottom if the node has a next sibling;
   - for each ancestor level k < d whose ancestor at level k+1 has a next sibling, a
     full-height vertical in column k (walk the parents: O(depth) per row).
   The box is drawn over the line (box background filled).
3. **Icons**: row height = max(font + 2, icon_h + 2); the icon at the text's x,
   centered vertically; the text moves right by icon_w + 3. `ui_draw_image` with the
   slot; -1 draws nothing but keeps the space (so text lines up).
4. `ui.h`: the two calls and the look in the tree's comment block.
5. **uidemo** Tree window: folder and file icons (two small images uploaded like the
   image demo's; check how uidemo already uploads one). **uitest**: set icons, check
   no error.
6. `.claude/modules/apps/ui.md`: Code map unchanged (no new file) unless the helper
   gets one. TASKS.md 9.2.17c ✅ and 9.2.17 ✅; delete this file in the same commit.

## Tests (host, `test_ui_tree.c`, the fake backend's log)
- `ui__draw_dots`: horizontal and vertical, odd start -> starts on the even pixel;
  `ui_draw_focus` output unchanged (an existing test, or compare the log).
- Lines: a tree of 3 levels with a last child and a middle child: the log has the
  expected vertical segments (count of pixel commands per row, or a few known
  points); after scrolling by one row the dots stay on even coordinates.
- Icons: slot set -> `image` command at the right x/y; -1 -> none but the text at the
  same x; icon size taller than the font -> row height grows, visible rows shrink;
  bad slot -> EINVAL.

## Open
- The lines' color (EDGE vs a mid gray): Andre checks with uidemo.
