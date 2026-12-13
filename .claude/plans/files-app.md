# Plan: 9.9c File manager: the program (`programs/files/`)

## Goal
`/sys/files`: the two-pane window, navigation, Open, menus and context menus,
New Folder, Rename and Delete (Delete through the 9.9b job, with a plain
status-bar note while it runs; the progress dialog comes in 9.9d). Cut, Copy,
Paste and drag are in the menus but disabled until 9.9d. One layer (the
program), one tested commit. Effort M.

Needs 9.9b (`files_ops.h`), 9.2.17b/c (tree, icons), 9.9a1 (list double-click).
Check: `ls programs/files/files_ops.h; grep -n "ui_tree_set_icon\|ui_list_row_at"
sdk/ui/ui.h`; if any is missing, stop and say so.

## Decisions
See `modules/apps/files.md`, Decisions, "File manager (9.9)". What the code
needs beyond it:

- **Files:** `files.c` (main, window, layout, menus, command dispatch),
  `files_view.c/.h` (filling the tree and the list from the file system, the
  current folder, selection to paths), `files_icons.c/.h` (the drive and
  folder images, uploaded to program-owned card slots; reuploaded on
  `UI_LOST`). Keep each under ~500 lines.
- **Window:** `ui_window_new("path - File Manager", 520, 320, UI_RESIZABLE)`;
  on `UI_RESIZED`: tree x 0, width = client w / 3; list the rest; a status
  label one font row + 4 px high at the bottom across both.
- **Tree data:** each node's `intptr_t data` = a heap copy of its absolute
  path (freed on `UI_DESTROYED` of the tree by walking it, and when nodes are
  removed: keep a helper `remove_node(n)` that frees the subtree's paths).
  Roots: `opendir("/")`, every entry but `mq`, as "sys", "sd" ... sorted, each
  expandable with the drive icon; folders get the folder icon.
- **Expand:** `UI_EXPAND` lists the folder's subfolders (`d_type`, or `stat`
  when `DT_UNKNOWN`), sorted case-insensitively, each added expandable.
- **List data:** row data = index into a per-folder array of `{name, is_dir,
  size}`; rebuilt on every folder change or refresh, keeping the selection by
  name where possible.
- **Status bar:** "N items" (none selected), "N selected", or "name  12.3 KB"
  for one selected file (B, KB, MB with one decimal from KB up).
- **Open** (Enter, double-click, File > Open on one row): a folder enters it
  (list + `ui_tree_show` + select its node); a file: read up to 512 bytes,
  `fo_open_with`, `posix_spawn(fo_opener_path(o), {prog, path})`. For
  `FO_TERM` argv is `{"/sys/term", path}`. Spawn failure (e.g. no `hexedit`
  yet): error box "Can't open name: /sys/hexedit: No such file or directory".
  Children are not waited for: `SIGCHLD` ignored (check how `wm_start.c`
  reaps, `programs/wm/wm_start.c:119`, and do the same simplest thing).
  Several rows selected: Open opens each file, enters nothing.
- **Menu ids:** an enum in `files.c`. File: Open (Enter is the list's own
  `UI_ACTIVATE`, no WM shortcut), New Folder (Ctrl+Shift+N), Rename (F2),
  Delete (Del — check how Notepad handled a bound Del: plan `notepad-core.md`
  says the WM takes it from the widget; here no widget needs Del, so bind it),
  Close (Ctrl+W). Edit: Cut (Ctrl+X), Copy (Ctrl+C), Paste (Ctrl+V), Select All
  (Ctrl+A). View: Up (Backspace: handle as a list/tree key, not a WM shortcut,
  so input boxes keep it), Refresh (F5). Greying recomputed on selection and
  folder change; the menu set resent only when a state flips (Notepad's way).
- **Context menus:** `UI_CONTEXT` on the list and the tree -> `ui_popup_menu`
  with Open, Cut, Copy, Paste, Delete, Rename, New Folder (on empty list area
  only Paste, New Folder, Refresh). A right press on a tree node first selects
  it (via `ui_tree_node_at`, 9.9a2 if in; else the tree's own right-press).
- **Which pane commands act on:** the focused pane: list = the selected rows;
  tree = its selected folder (Rename/Delete/Copy of a folder node). Roots and
  anything read-only: Delete/Rename/Cut greyed.
- **Delete:** confirm (message box Yes/No, question icon), then an `FJ_DELETE`
  job stepped from a 0 ms repeating `ui_timer`; window input is not blocked in
  this task (status bar "Deleting..."; menus greyed while a job runs); done:
  refresh list and the tree under the folder. Failure: error box
  "Can't delete path: strerror".
- **Rename / New Folder:** `ui_input_box_run`; check `fp_valid_name` and
  existence, `rename` / `mkdir`; a renamed or new folder is updated in the tree
  too; the item selected and shown afterwards.
- **Start menu:** `File Manager = /sys/files` in `programs/etc/start.menu`
  near Notepad. If task 1.7 (ROM layout) is in by then, use its path scheme.
- **Build:** `kernel/main/rom.cmake`: `set(program_sources_files ${ACE_UI})`
  like `settings` (`rom.cmake:61`) and the program in the ROM list.

## Steps
1. `files_icons.c`, `files_view.c`, `files.c` as above; build in the ROM.
2. Start menu line.
3. Host tests where pure: none new (9.9b covers the logic); keep `files_view`
   thin over 9.9b's helpers.
4. Board test `test/board/files.t` modeled on `settings.t`: usage
   (`files a b` -> exit 2), no WM (exit 1, "can't reach the window manager"),
   with the WM: the window "/ - File Manager"... (title from the start folder:
   `files /sd` -> "/sd - File Manager") in `wm list`, gone with the program,
   nothing refused in `wm.log`. Add it to `.claude/COVERAGE.md`, with the
   by-hand checks: navigation, open, rename, new folder, delete.
5. Docs: new `doc/user/apps/gui/files.md` (what it does, keys, menus, the open
   table, read-only places), linked from `doc/user/apps/gui/README.md`,
   `doc/user/apps/README.md` and `doc/README.md`'s tree; a screenshot if the
   12.3 tool is available (`kernel/tools/screenshot.py -w`).
6. `.claude/modules/apps/files.md` Code map: the new files.

## Tests (by hand, Andre, on the board)
- Tree shows sys and sd; expanding folders lazily; an empty folder loses [+].
- Clicking a tree folder fills the list; double-click/Enter on a folder row
  enters it and the tree follows; Backspace goes up; F5 refreshes.
- Open a `.txt` (Notepad), an ELF from `/sys` (term running it), a binary
  (error box about hexedit until 9.16 exists).
- New Folder in `/sd`, Rename it, Delete it (confirm); all greyed in `/sys`.
- Delete a folder with a few files: status bar note, refreshed after.
- Context menus on rows, on empty list area, on tree nodes.

## Open
- See OPEN_QUESTIONS "File manager (9.9)".
