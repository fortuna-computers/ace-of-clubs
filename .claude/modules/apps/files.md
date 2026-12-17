# File manager (`files`, task 9.9)

A two-pane file manager after Win95 Explorer: a folder tree on the left, the selected folder's contents on the right, with open, copy, move (Cut/Copy/Paste and drag-and-drop), rename, delete and new folder. C on `sdk/ui`, in the Start menu (`File Manager`). Built in five tasks: 9.9a1 drag-and-drop core and list box (library), 9.9a2 tree drop targets (library), 9.9b file-operations core (pure C, host-tested), 9.9c the program, 9.9d paste, progress and drag wiring. What it does for users: `doc/user/apps/gui/files.md` (written by 9.9c). The library parts are in [ui.md](ui.md) (Decisions "Drag and drop (9.9a)").

## Code map

Filled by 9.9b, 9.9c and 9.9d (file -> one-line purpose). The library parts (9.9a1, 9.9a2) go in [ui.md](ui.md)'s Code map.

- `programs/wm/files/files_path.[ch]`: path rules, pure strings: volume, same volume, read-only (`/`, `/sys`), inside, valid name, join, parent, "Copy of" names (`fp_*`).
- `programs/wm/files/files_open.[ch]`: the open table: the execute bit (runs in term), extension, or a NUL in the first 512 bytes pick notepad, term or hexedit (`fo_open_with`).
- `programs/wm/files/files_ops.[ch]`: the stepwise copy / move / delete job (`fj_*`): a scan builds a pre-order entry list (no `DIR` kept across steps), then the work copies in `FJ_STEP` chunks (two fds at most), asks on clashes, renames for `FJ_MOVE_RENAME` (merge and `EXDEV` fall back to copy then delete), deletes in reverse order.
- `programs/wm/files/files_clip.[ch]`: the internal clipboard (paths + cut flag; pure, host-tested).
- `programs/wm/files/files_job.[ch]`: runs one `fj_job` in the UI: a one-shot 0 ms `ui_timer` steps it, the progress dialog opens after 500 ms (label, bar, Cancel), the clash box (Yes/No/Cancel), one `done` callback at the end.
- `programs/wm/files/files.c`: the program (9.9c, 9.9d): window and layout, menus (greyed by selection and folder, resent only when they change), context menus, Open, New Folder, Rename, Delete, Cut/Copy/Paste and the drag handlers (`drop_effect`: Win95 rule) on top of `files_job`, a 1 s timer reaping the programs it started. A root widget catches Backspace (Up).
- `programs/wm/files/files_view.[ch]`: the two panes over the file system: tree roots and lazy folders, a node's path built from the names up to the root (no node data), the list of the current folder (row data = entry index), selected paths, the status text.
- `programs/wm/files/files_icons.[ch]`: the drive, folder, file and program images, drawn in code on a transparent background and uploaded to program-owned slots (again on `UI_LOST`).
- `programs/wm/files/files_fmt.[ch]`: the list's size ("1.5 KB") and date ("2026-12-15 10:04") text (pure, host-tested).
- `programs/wm/files/test/test_files.c`: host tests of the three (in `make test`).

## Decisions

- **2026-12-17, Home root (9.21).** (Andre.) The tree gets a `home` root first, above the volumes, standing for `$HOME` (`getenv`; left out when unset or not a folder); it is a duplicate, `sd > home` stays. A folder under `$HOME` is always selected in the `home` copy (one rule, no remembered branch). House icon drawn in code. `files` with no argument starts in `$HOME` (then `/sd`, then `/`). `$HOME` itself can't be renamed, deleted or cut from either copy. After a change under `$HOME` both copies refresh, the `sd` one only if already expanded. Titles, drops and volume rules use real paths; `home` is only a display name. Why: one quick place for the user's files, kept as simple as a path rule.

- **2026-12-15, Files list as built (16.38b).** The list stats every entry of the folder shown (is_exec from the owner's execute bit, size, mtime) but not the tree's folder scan. Rows are `name\tsize\tdate`; the status bar reuses `ff_size`. Icons are drawn on a transparent background (color 0).

- **2026-12-13, File manager (9.9).** (Andre.)
  - **Layout: two panes, Explorer-style.** Left a tree (9.2.17) of folders only, one root per volume listed in `/` (not `mq`), lazy (`UI_EXPAND` lists the folder; no subfolders: a leaf), drive and folder icons (9.2.17c, small images built into the program). Right a plain list box (`UI_LIST_MULTI`): folders first as `name/`, then files, case-insensitive; dotfiles shown; no icons, no columns (columns may come later). Tree fixed at 1/3 of the width (no splitter); a status bar: "N items", "N selected", or one file's size. Window ~520x320, resizable; title "path - File Manager".
  - **Navigation.** Tree selection shows that folder in the list; Enter or double-click on a folder row enters it and the tree follows (`ui_tree_show`); Backspace = Up; F5 = Refresh; Tab switches panes. No file watching: the view refreshes after the program's own operations and on F5. `files [folder]` starts there.
  - **Open: a built-in table** (not a config file; Andre: simplest). `.txt .md .c .h .lua .conf .ini .menu .sh .shrc` -> `notepad`; an ELF (magic `\x7fELF`) -> `term <path>` (CLI programs get a terminal); `.fvb` -> `pixed` (9.10b); `.md` becomes `mdview` with 9.11 (mdview.md, "Markdown viewer (9.11)"; whichever lands second changes it); otherwise the first 512 bytes decide: no NUL -> `notepad`, else `hexedit` (task 9.16; until it exists the spawn fails and an error box says so). Programs are started with `posix_spawn`, not waited for.
  - **Copy and move: Cut/Copy/Paste** (Edit menu, Ctrl+X/C/V) on an **internal clipboard** (absolute paths + cut/copy flag; not the WM's text clipboard; lost on exit). Paste after Cut moves and clears it; after Copy it stays. Pasting a copy into its own folder makes "Copy of name". Folders copy recursively. Same volume (first path component): `rename()`; across volumes (or `EXDEV`): copy then delete. A folder into itself or a subfolder: refused with an error box.
  - **Drag-and-drop, inside the window** (library support: ui.md "Drag and drop (9.9a)"). Sources: list rows; targets: tree nodes, folder rows of the list. Win95 rule: same volume = move, other volume = copy; Ctrl forces copy, Shift forces move. No effect over `/`, `/sys`, the source's own folder, or the dragged item itself. Cross-window drag is not planned (a later task if wanted).
  - **Long operations** run in 4 KB steps from a 0 ms `ui_timer`, so the UI stays live; a modal progress dialog (bar by bytes, current file name, Cancel) shows once an operation passes 0.5 s; Cancel stops after the current step and removes the partial file. First error stops the operation: an error box naming the file and `strerror` (what was done stays done).
  - **Name clash:** "Replace name?" Yes/No/Cancel (No skips it, Cancel stops). **Delete:** "Delete 'name'?" / "Delete these N items?" Yes/No; recursive; no recycle bin. **Rename / New Folder:** input box (old name / "New Folder"); empty, `.`, `..`, a `/`, or an existing name: error box; the new item is selected.
  - **Read-only places:** `/` and `/sys` by path prefix: Paste, Delete, Rename, New Folder greyed, drops refused.
  - **Menus:** File (Open Enter, New Folder Ctrl+Shift+N, Rename F2, Delete Del, Close), Edit (Cut, Copy, Paste, Select All Ctrl+A), View (Up Backspace, Refresh F5); the same items as a context menu on list rows and tree nodes, greyed where they don't apply.
  - **Left out:** list columns, properties, Yes to all, cross-window drag, a Lua binding of drag-and-drop.
  - Why: Andre's picks; Explorer is the theme; the pure core (9.9b) keeps the file logic testable on the host.
- **2026-12-15, List icons and columns (16.38).** (Andre.) Replaces "no icons, no columns" above. Icons have color 0 transparent (the FVB header's transparent byte was 255, so the background drew black; fixes the tree's drive and folder too). Three row icons, 16x16 drawn in code: folder (the tree's), executable (a small window with a title bar; the execute bit, 16.7) and other file (a page with a folded corner). Columns Name (fill, left), Size (70 px, right), Modified (110 px, `YYYY-MM-DD HH:MM` local time). Size `512 B`, `1.2 KB`, `3.4 MB`; empty for folders. Date empty when `st_mtime` is 0 (ROM). Folder names lose the trailing `/` (the icon says it); folders stay first. Library side: ui.md "List icons and columns (16.38)".

## Open questions

See OPEN_QUESTIONS "File manager (9.9)".
