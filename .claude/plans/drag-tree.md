# Plan: 9.9a2 Drag and drop: tree view as a target (`sdk/ui`)

## Goal
The tree view (9.2.17) as a drop target: hit-test, drop-node outline, and
auto-scroll and auto-expand while a drag hovers. One layer (the library), one
tested commit. Effort S.

Needs 9.9a1 (`ui_drag.c`, the events) and 9.2.17b (the tree widget; 17c's icons
too, if in, so the outline covers the icon). Check: `grep -n "ui_drag\|ui_tree_new"
sdk/ui/ui.h`; if either is missing, stop and say so.

## Decisions
See `modules/apps/ui.md`, Decisions, "Drag and drop (9.9a)". What the code
needs beyond it:

```c
// The node whose row is at x, y (widget coordinates; the whole row width
// counts, boxes and indentation included), NULL: none (also errno 0).
ui_tree_node *ui_tree_node_at(ui_widget *t, int x, int y);
// Outline n's row as a drop target (NULL: none). A node of another tree: EINVAL.
int ui_tree_set_drop_node(ui_widget *t, ui_tree_node *n);
```

- The tree is not a drag **source** in this task (the file manager drags from
  its list only); it never emits `UI_DRAG_BEGIN`.
- Auto-expand: a drag hovering over the same collapsed *expandable* node for
  1000 ms expands it as the user would (`UI_EXPAND` first, the same guard as
  9.2.17b's user expand). Reset when the hovered node changes or the drag ends.
- Auto-scroll: as the list's (one row band at top/bottom, one row per 100 ms);
  share the timer helper from `ui_drag.c` if 9.9a1 made it generic, else make
  it generic now (one helper, both widgets).
- Outline look: the list's drop row look (1 px, selection color) around the
  node's text (and icon) cell. Cleared by `set_drop_node(NULL)`, when the node
  or an ancestor is removed or collapsed.
- `ui_tree_node_at` is also handy outside drags (the file manager's right-click
  on a node): no drag state needed.

## Steps
1. `ui.h`: the two functions under the tree section, commented.
2. The tree's source file (9.2.17b's): `node_at` from its existing row math,
   drop-node field, paint, clearing rules; the hover timer for auto-expand and
   the auto-scroll band, called from `ui_drag.c`'s OVER dispatch (a private
   per-widget hook in `ui_internal.h`, e.g. `ui__drag_hover(w, x, y)`, that the
   list uses too: move the list's auto-scroll onto it if 9.9a1 didn't).
3. `uitest drag`: add a tree target (a few expandable folders) next to the lists.
4. Docs: `doc/developer/gui/ui-widgets.md` (tree: the two functions, auto-expand
   on hover), `doc/developer/gui/ui.md` "Drag and drop" (tree as target).

## Tests (host, in `test_ui_drag.c`)
- `node_at`: rows at each depth, on the [+] box, past the last row (NULL), a
  node hidden in a collapsed branch is never returned.
- Drag from a list over the tree: OVER with tree coordinates; the program's
  `node_at` gives the hovered node; `set_drop_node` outlines it (paint log).
- Hover a collapsed expandable node 999 ms: no `UI_EXPAND`; 1000 ms: one, and
  it opens; moving to another node before: timer reset; expandable with no kids
  added: becomes a leaf, no crash.
- Drop node removed (or its parent collapsed by the program): outline cleared.
- Auto-scroll over the tree's bottom band: top moves one row per 100 ms.
- `set_drop_node` with a node of another tree: -1 EINVAL.

Board: `uitest drag` by hand (Andre). `make test`, `ui.t` must pass.
