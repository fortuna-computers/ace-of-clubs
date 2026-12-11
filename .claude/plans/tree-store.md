# Plan: 9.2.17a Tree view, the node store (pure)

## Goal
The tree view's data model in `sdk/ui/`: nodes with a parent, ordered children, text,
a program value, expanded/expandable flags, and the flattened list of visible rows.
Pure (no widget, no backend), like `ui_items.c` for the list box. Host-tested.
The widget is 9.2.17b (`plans/tree-view.md`); lines and icons are 9.2.17c
(`plans/tree-lines.md`).

## Decisions (Andre, 2026-12-11; DECISIONS "Tree view (9.2.17)")
1. The program names a node by an **opaque pointer** (`ui_tree_node *`), stable for
   the node's life, like Win32's HTREEITEM. Removing a node frees it and its subtree.
2. **Lazy children**: a node can be *expandable* (shows [+] with no children yet);
   the widget asks the program to fill it with `UI_EXPAND` (9.2.17b).
3. When the program removes the selected node, the selection goes to the next
   sibling, else the previous one, else the parent, else none (silent). The store
   gives the widget the candidate; the widget applies it.

## Design
`sdk/ui/ui_tree_store.c` (new; a new `ui_*.c` needs a reconfigure: touch
`kernel/main/rom.cmake`), declarations in `sdk/ui/ui_internal.h` (a new section
"ui_tree_store.c", plus a line in the file list at its top).

```c
struct ui_tree_node {               // the public type is opaque (ui.h, 9.2.17b)
    struct ui_tree_node *parent;    // NULL: top level
    struct ui_tree_node **kids;     // growable, owned
    int nkids, cap;
    char *text;                     // owned copy, valid UTF-8
    intptr_t data;
    int icon;                       // card slot, -1: none (drawn in 9.2.17c)
    bool expanded, expandable;
    void *owner;                    // the store it belongs to (boundary check)
};
typedef struct {
    ui_tree_node root;              // a hidden root: its kids are the top level
    ui_tree_node **rows;            // visible rows, rebuilt when stale
    int *depth;                     // each row's level (0: top)
    int nrows, rows_cap;
    bool stale;
    unsigned removals;              // counts removals (the widget's callback guard)
} ui_tree_store;
```

Functions (all `ui__tree_*`, errors as `ui_items.c`: return an errno value, no logging;
the widget logs at the API boundary):
- `ui__tree_init(s)`, `ui__tree_free(s)` (everything).
- `ui__tree_insert(s, parent /*NULL: root*/, index /*== count appends*/, text, data, &out)`:
  EINVAL for bad UTF-8, a parent not in `s` (`owner`), index out of range; ENOMEM.
- `ui__tree_remove(s, n)`: n and its subtree; `removals++`; stale.
- `ui__tree_remove_children(s, n)` (n NULL: all; this is also `clear`).
- `ui__tree_set_text`, `ui__tree_index(n)` (its place among its siblings, by search).
- `ui__tree_set_expanded(s, n, bool)`: stale when it changes and n's rows show.
- `ui__tree_visible(s, n)`: every ancestor expanded.
- `ui__tree_rows(s)`: rebuild `rows`/`depth` if stale (depth-first, expanded nodes'
  kids only); returns `nrows`. `ui__tree_row_of(s, n)`: its row or -1 (linear).
- `ui__tree_after_remove(n)`: the node that takes the selection if n goes: next
  sibling, else previous, else parent (NULL at top level with no siblings).
- `ui__tree_has_box(n)`: `nkids > 0 || expandable` (the [+]/[-] box).
- `ui__tree_contains(a, n)`: n is a or below a (for "collapse hides the selection").
- `ui__tree_owned(s, n)`: `n != NULL && n->owner == s` (a removed node's memory is
  freed, so a dangling pointer is the program's bug, as with `free`; document it).

Depth limit: none in the store (recursion only in free and the flatten; use an
explicit loop or keep recursion: depth of real trees here is < 32; note it).

## Steps
1. `ui_tree_store.c` and the `ui_internal.h` section above.
2. Host test `sdk/ui/test/test_ui_tree_store.c` (the Makefile picks it up by glob;
   check `sdk/ui/test/Makefile` or the top Makefile's rule).
3. `.claude/modules/apps/ui.md` Code map: add `ui_tree_store.c` ("the tree view's
   nodes and visible rows; pure") and the test.
4. TASKS.md 9.2.17a Implemented ✅, "plan developed and deleted"; delete this file in
   the same commit; `Decisions:` / `Open questions:` in the message.

## Tests (host, `make test`)
- Insert at top level and under a node, at the start, middle, end; index past count
  -> EINVAL; parent from another store -> EINVAL; bad UTF-8 -> EINVAL; text copied.
- Rows: collapsed nodes hide their subtree; expanding a deep node whose parent is
  closed adds no rows; expand the parent -> both levels show with the right depths.
- Remove a leaf, a branch (subtree gone, `rows` updated), the last top-level node;
  `remove_children(NULL)` empties; `removals` counts.
- `after_remove`: middle child -> next; last child -> previous; only child -> parent;
  only top-level node -> NULL.
- `has_box`: leaf no; expandable leaf yes; node with kids yes.
- `contains`, `row_of` of a hidden node -> -1, `index`.
- 1,000 nodes in 10 levels: rows count right; free leaks nothing (the test runs
  under the host build's sanitizer if the Makefile uses one; else just count).

## Open
- None expected beyond 9.2.17b's.

