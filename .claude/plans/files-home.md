# Plan: "home" at the top of the File Manager's tree (9.21)

## Goal
The File Manager (`programs/wm/files/`) shows a `home` root above the volume roots
(`sd`, `sys`). It stands for `$HOME` (`/sd/home`) and opens by default. The same folder
also stays reachable as `sd > home`.

## Decisions
See `modules/apps/files.md`, Decisions "Home root (9.21)". What the code needs on top:
- The home node is recognized **by pointer** (a new field in `fview`, e.g.
  `ui_tree_node *home; char home_path[FP_PATH_MAX];`), never by its text, so a volume
  named `home` could never be confused with it.
- Pure mapping helpers in `files_path.[ch]` (host-tested), for example:
  - `bool fp_under_home(const char *home, const char *path)`: `home` is set and
    `fp_inside(home, path)` (whole components: `/sd/homework` is not under `/sd/home`).
  - `const char *fp_home_rest(const char *home, const char *path)`: the part of `path`
    after `home` ("" for `home` itself, "/a/b" below it). The exact names and shapes are
    DEVELOP's call.

## Current code (checked)
- Roots: `fv_roots` (`files_view.c:110`) adds every entry of `/` but `mq`, with the
  drive icon.
- Node path: `fv_node_path` (`files_view.c:137`) joins the node names from the root down.
  No node data is kept.
- Path to node: `fv_find_node` (`files_view.c:171`) walks the names from the first root
  and **expands** each node on the way (`UI_EXPAND` fills it).
- Refresh: `fv_refresh_tree` (`files_view.c:198`) refills the node `fv_find_node` gives.
- Rename/delete/cut guard: `changeable()` (`files.c:83`): the parent is not read-only.
  That is what protects `/sd` today (its parent `/` is read-only).
- Start folder: `main` (`files.c:760`), `start = "/sd"`, or `/` if that is missing.
- Icons: `files_icons.c` draws its images in code and uploads them to program slots
  (also again on `UI_LOST`).

## Steps
1. **`files_path`**: add the home helpers and their host tests in
   `programs/wm/files/test/test_files.c`: `$HOME` itself, a path below it,
   `/sd/homework` (not under it), a NULL or empty home (nothing is under it), and a
   trailing `/` in `$HOME` (normalize it or reject it, but test it).
2. **`files_icons`**: a 16x16 house icon (roof, walls, door) on a transparent background
   (color 0), uploaded like the others. Add `files_icon_home()`.
3. **`files_view`**:
   - `fv_roots`: read `getenv("HOME")`. If it is set, absolute, shorter than
     `FP_PATH_MAX` and `stat` says it is a folder, add the `home` root **first** (house
     icon, expandable) and keep its pointer and path in `fview`. Otherwise skip it
     silently. Then add the volumes as today.
   - `fv_node_path`: when the chain's root is `v->home`, start the output with
     `v->home_path` instead of `/home`.
   - `fv_find_node`: for a path under home (helper from step 1), walk the rest of the
     path from `v->home`, so the `home` copy is always the one chosen. Other paths walk
     as today.
   - `fv_refresh_tree`: refresh the node found as today (the home copy for paths under
     home). For a path under home, also refresh the `sd > home > …` copy, **only if that
     node already exists and is expanded**. Find it with a lookup that does not expand
     anything, i.e. a non-expanding variant of the walk (a `bool expand` parameter on a
     private helper). Don't open collapsed branches.
4. **`files.c`**:
   - Start folder with no argument: `$HOME` if it is a folder, else `/sd`, else `/`.
   - `changeable()`: also false when the path is exactly `$HOME`. Rename, Delete and Cut
     are then greyed for both copies. Drops *into* home stay allowed.
   - Nothing else changes. The title, drag-and-drop, same-volume and the clipboard all
     work on real paths from `fv_node_path`.
5. **Board test** `test/board/files.t`: `files` with no argument gives a window titled
   `/sd/home - File Manager` in `wm list` (the battery's SD card has `/sd/home`; check the
   test's setup and create it if needed).
6. **Docs** (same commit):
   - `doc/user/apps/gui/files.md`: the start folder (`$HOME`, then `/sd`, then `/`); the
     tree has a `home` root first (shown only when `$HOME` is a folder) next to `sys` and
     `sd`, and a folder under home is selected in the `home` branch; under Read-only
     places, `$HOME` itself can't be renamed or deleted.
   - `.claude/modules/apps/files.md`: Code map lines for the changes (files_path home
     helpers, files_icons house, files_view home root).
   - `.claude/COVERAGE.md`: in `files.t`, the no-argument start. Under "Checks by hand":
     the house icon, `home` first in the tree, entering a folder from `sd > home` moves
     the selection to `home > …`, and a New Folder in home refreshes an expanded
     `sd > home` too.
7. `make test`, build, `BOARD_TEST_ARGS="files"` board run. Commit, delete this plan in
   the same commit, and update the `TASKS.md` row.

## Tests
- Host: the mapping helpers (step 1).
- Board: `files.t` start folder (step 5) plus the existing checks.
- By hand (COVERAGE): the tree's look and the two-copy refresh (step 6).

## Open
- None. If `$HOME` points outside `/sd` (a user setting), everything above still works
  by path. Only the second-copy refresh then finds nothing to refresh.
