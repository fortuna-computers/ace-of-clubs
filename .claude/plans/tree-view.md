# Plan: 9.2.17b Tree view widget

## Goal
`ui_tree_*`: a focusable widget showing the store of 9.2.17a (`ui_tree_store.c`) as
indented rows with [+]/[-] boxes, single selection, keyboard and mouse, a vertical
scrollbar, events for selection, activation and lazy loading. Built like the list box
(`sdk/ui/ui_list.c`: copy its geometry, scrollbar, paint and mouse patterns). Needs
9.2.17a and 9.2.15a (double-click; `ui_mouse.double_click`, `fake_press_double`).
Dotted lines and icons are 9.2.17c (`plans/tree-lines.md`); leave room for them
(an `indent_x(depth)` helper, a row height function).

## Decisions (Andre, 2026-12-11; DECISIONS "Tree view (9.2.17)")
1. Opaque node pointers; every call takes the tree widget first (EINVAL, logged, when
   the node isn't the tree's).
2. Lazy children: `UI_EXPAND` (arg: the node) is emitted **before** a branch opens;
   the callback adds the children. `UI_COLLAPSE` (arg: the node) after it closes; the
   children stay, and the callback may remove them. An expandable node still without
   children after `UI_EXPAND` becomes a leaf (flag cleared, box gone, not opened).
3. Look: [+]/[-] boxes (9x9) in front of nodes with children or expandable, also at
   the top level; dotted lines come in 9.2.17c.
4. Double-click on a row: a branch toggles, then `UI_ACTIVATE`; a leaf only
   `UI_ACTIVATE`. Enter only activates (with no callback it goes on to the window's
   default widget, as the list). Right/Left/keypad +/- toggle.
5. Rows wider than the widget are cut, like the list (no horizontal scrolling).
6. The user closing a branch that holds the selection: the closed node becomes
   selected, with `UI_CHANGED`. The program removing the selected node: next
   sibling, else previous, else parent, else none; silent.

## API (`sdk/ui/ui.h`, new section "Tree view (task 9.2.17)", after the drop-down)
```c
typedef struct ui_tree_node ui_tree_node;
// width 0: 20 cells + scrollbar; height 0: 8 rows (as the list).
ui_widget *ui_tree_new(ui_widget *parent, int x, int y, int w, int h);
// parent NULL: the top level. NULL and errno on error.
ui_tree_node *ui_tree_add(ui_widget *t, ui_tree_node *parent, const char *utf8, intptr_t data);
ui_tree_node *ui_tree_insert(ui_widget *t, ui_tree_node *parent, int index,
                             const char *utf8, intptr_t data);
int ui_tree_remove(ui_widget *t, ui_tree_node *n);        // and its subtree
int ui_tree_remove_children(ui_widget *t, ui_tree_node *n);  // NULL: clears the tree
ui_tree_node *ui_tree_parent(ui_widget *t, ui_tree_node *n);  // NULL: top level
int ui_tree_child_count(ui_widget *t, ui_tree_node *n);   // n NULL: top level
ui_tree_node *ui_tree_child(ui_widget *t, ui_tree_node *n, int index);
const char *ui_tree_text(ui_widget *t, ui_tree_node *n);
intptr_t ui_tree_data(ui_widget *t, ui_tree_node *n);
int ui_tree_set_text(ui_widget *t, ui_tree_node *n, const char *utf8);
int ui_tree_set_data(ui_widget *t, ui_tree_node *n, intptr_t data);
int ui_tree_set_expandable(ui_widget *t, ui_tree_node *n, bool on);
int ui_tree_expand(ui_widget *t, ui_tree_node *n, bool open);
bool ui_tree_is_expanded(ui_widget *t, ui_tree_node *n);
ui_tree_node *ui_tree_selected(ui_widget *t);             // NULL: none
int ui_tree_select(ui_widget *t, ui_tree_node *n);        // NULL: none; silent
int ui_tree_show(ui_widget *t, ui_tree_node *n);  // opens its ancestors, scrolls to it
```
Events: append `UI_EXPAND` and `UI_COLLAPSE` at the **end** of the widget events
(after `UI_TERM_BELL`, or after whatever 9.2.14a added if it landed first), with the
usual comment. `UI_CHANGED` and `UI_ACTIVATE` comments gain "tree".
`ui_tree_expand(open)` from the program emits `UI_EXPAND` (it is a request to fill,
not a change report; provisional, OPEN_QUESTIONS); closing from the program is silent.
`ui_tree_show` opens ancestors the same way (emitting `UI_EXPAND` for each).

## Steps
1. **`sdk/ui/ui_tree.c`** (new; touch `kernel/main/rom.cmake`): state = a
   `ui_tree_store`, `top`, `sel` (node, NULL), `bar` (a `ui_scroll` child, as the
   list), `bar_shown`. Geometry: `BORDER 2`, `PAD 2`, `INDENT 16`; row height
   `ui_font_height + 2`; a row at depth d: box centered in `[BORDER + d*16, +16)`,
   text at `BORDER + (d+1)*16 + PAD`, cut with `ui__draw_cut` (`ui_list.c:203`).
   The focus rectangle (when focused) is on the selected row, else row 0.
2. **Paint**: as the list's `paint` (`ui_list.c:223`): background, each visible row
   (selected: HIGHLIGHT over the text part only, from the text's x), the box (a 9x9
   rect in `UI_COLOR_EDGE` or the text color, a horizontal bar, a vertical bar when
   closed), focus, bevel. Disabled: as the list.
3. **Callback guard**: after any `ui_emit` of `UI_EXPAND`/`UI_COLLAPSE`/`UI_CHANGED`/
   `UI_ACTIVATE`, if `store.removals` changed, re-check the node (still owned and
   reachable from the root: walk its parents) before touching it; if gone, stop.
   Also `sel` may have been removed inside the callback: `ui_tree_remove` already
   moves it (decision 6), so read `sel` again after emits.
4. **Expand/collapse** (`toggle(w, t, n, user)`): opening: if no kids and expandable,
   emit `UI_EXPAND`; guard; still no kids -> clear expandable, invalidate, stop; else
   set expanded, relayout, invalidate from that row down. Closing: if `sel` is below
   n (`ui__tree_contains`), select n (`UI_CHANGED` if user); set collapsed; emit
   `UI_COLLAPSE`. Opening near the bottom doesn't scroll (Win95 scrolls to show the
   kids: leave it; open question).
5. **Mouse**: left press on a box: toggle; no selection change otherwise; focus.
   Left press on a row (anywhere else in it): select (`UI_CHANGED` if it changed),
   focus. `m->double_click` on a row (not on the box): toggle if it has a box, then
   `UI_ACTIVATE` (guarded). Double-click on the box: just another toggle. Below the
   last row: nothing. Wheel: 3 rows, selection unchanged. Right press: as the list's
   `right_down` (select the row if not selected, then `UI_MSG_CONTEXT` follows;
   `context_at_row` for the keyboard). No drag selection.
6. **Keys** (as the list's `key_down`, single selection): Up/Down, PgUp/PgDn,
   Home/End move and select (none selected: Down/Home select the first row, Up/End
   the last); Right: closed box -> open; open -> first child; leaf -> nothing. Left:
   open -> close; else -> parent (top level: nothing). Keypad + / - (HID 0x57/0x56):
   open/close the selected node. Enter/keypad Enter: `UI_ACTIVATE` (bubble when no
   callback, as `ui_list.c`'s key_down). The selection is scrolled into view.
7. **Program calls**: silent, invalidate and relayout; `ui_tree_remove` of `sel` or
   an ancestor of `sel`: `ui__tree_after_remove` of the removed node (decision 6).
   `ui_tree_select` of a hidden node: EINVAL? No: select it and open nothing (the
   selection is hidden until shown; `ui_tree_show` exists). Note this in ui.h.
8. `ui.h` comment block in the list's style (keys, mouse, events, sizes, errors).
9. `.claude/modules/apps/ui.md`: Code map line for `ui_tree.c` and the test.
10. **uidemo**: a "Tree" window: a fake file system (a static table, three levels,
    some expandable nodes filled lazily in `UI_EXPAND`, one that turns out empty),
    a label showing the selection, `UI_ACTIVATE` printing the node's path. Start menu
    entry like the others. **uitest** + `test/board/ui.t`: create a tree on the real
    WM, add nodes, expand, select by API, check no error (the battery can't click);
    add the check to COVERAGE.md's `ui.t` entry (a doc line DEVELOP may write).
11. TASKS.md 9.2.17b Implemented ✅; delete this file in the same commit;
    `Decisions:` / `Open questions:` in the message.

## Tests (host, `sdk/ui/test/test_ui_tree.c`, fake backend)
- API: add/insert/remove/child/count/text/data; a node of another tree -> EINVAL (and
  a log line); NULL tree -> EINVAL.
- Rows at depth: click positions map to the right node; the box hit area vs the text.
- Box click opens (rows below shift down, scrollbar appears when needed) and closes.
- Lazy: expandable node, click box -> `UI_EXPAND` once with the node; callback adds 3
  kids -> they show; callback adds none -> box gone, node is a leaf; callback removes
  the node itself -> no crash, rows right; `UI_COLLAPSE` callback removing the kids ->
  box gone unless still expandable (it is: set expandable again in the test).
- Collapse with the selection inside -> the closed node selected, one `UI_CHANGED`.
- Keys: Up/Down/Home/End/PgUp/PgDn; Right opens then goes to the first child; Left
  goes to the parent then closes it; keypad +/-; Enter -> `UI_ACTIVATE`; Enter with
  no callback reaches the default button.
- Double-click: on a branch toggles and activates; on a leaf only activates; on the
  box toggles twice in total (press + double press), no activate.
- Program calls emit nothing (`UI_CHANGED` count 0) except `ui_tree_expand(open)` on an
  unfilled node (`UI_EXPAND`); remove the selected node -> next/prev/parent/none.
- `ui_tree_show` of a deep hidden node opens its ancestors and scrolls to it.
- Disabled: no keys, no clicks, drawn as the list.
- Right click selects the row; Shift+F10 context at the selected row.

## Open (to OPEN_QUESTIONS when developed)
- `ui_tree_expand` from the program emits `UI_EXPAND` (exception to "program calls
  are silent"): provisional.
- Opening a branch near the bottom doesn't scroll to show its kids.
- No type-ahead, no multi-selection, no drag-and-drop, no in-place rename (9.9 may
  want the last two), no Lua binding yet (add to 9.2.14b or later).

