# Plan: 9.5e2 IDE shell: window, tree, tabs, code editor (`/sys/ide`)

## Goal
The program's first usable form: `ide <folder>` opens a folder as a project, shows its tree,
opens files in code-editor tabs, edits, saves and closes them. Projects (new/open/recent,
`.project` state), Markdown and hex tabs come in 9.5e3; Play in 9.5e4; Settings in 9.5e5.
One layer (the program), one tested commit. Effort L.

**Needs developed:** 9.5a (`ui_tabs`), 9.5b (`ui_split`), 9.5e1 (core), 9.2.17b (tree view),
9.2.19a2 and b (code editor and highlighting), 9.4d2 (find dialog). Read their headers
(`sdk/ui/ui.h`, `sdk/ui/ui_code.h`), not their plans.

## Decisions
See `modules/apps/ide.md`, Decisions, "IDE (9.5)". What the code needs beyond it:
- Files: `programs/ide/ide.c` (main, window, menus, toolbar, status bar, layout, keys),
  `ide_tree.c` (the tree: fill, lazy load, open), `ide_tabs.c` (open files: the tab list, the
  page widgets, load/save/close), `ide.h` (the shared `ide_app` state and what the files call
  each other). Keep each under ~600 lines.
- Window: title "<project name> - IDE" ("IDE" without a project); 640x400 to start (client
  size), resizable; `[ide] width`/`height` read at start, written on exit.
- Layout: toolbar row (buttons New File, Save; Play and Stop added greyed now, enabled in
  9.5e4), then a `UI_SPLIT_LEFT_RIGHT` split (pane 0 the tree, fixed, 160 px, min 80; pane 1
  the tab strip over the page area), then the status bar (a label row: `Ln 12, Col 5 | Lua |
  Modified`). `UI_SPLIT_LAYOUT` and the window's resize relayout everything.
- Menus (`ui_window_set_menu`, ids an enum in `ide.c`): File (New File Ctrl+N, Save Ctrl+S,
  Save All Ctrl+Shift+S, Close Tab Ctrl+W, Exit), Edit (Undo, Redo, Cut, Copy, Paste, Select
  All, Find Ctrl+F, Find Next F3, Replace Ctrl+H, Go to Line Ctrl+G, Toggle Comment Ctrl+/),
  View (Refresh Tree, Previous Tab Alt+,, Next Tab Alt+.), Project and Run (present, items
  greyed until 9.5e3/e4), Help (About). The menu shape is final from this task.
- Tree: the project folder's name is the root node, open; each folder node expandable, its
  children read on `UI_EXPAND` (`opendir`, skip names starting with `.`, `stat` each, folders
  first then files, `strcasecmp`), node data = an index into a path table (or a malloc'd
  relative path freed on removal). `UI_ACTIVATE` on a file opens it. Refresh: re-read every
  expanded folder, keeping the expanded set and the selection by path. Right-click menu
  (`ui_popup_menu` from `UI_CONTEXT`): New File, New Folder, Rename, Delete; names asked with
  `ui_input_box_run`, Delete confirmed (`ui_message_box_run`, Yes/No; a folder only when
  empty: "Folder not empty" error otherwise), errors in a box naming the path; each refreshes
  the tree; Rename of an open file updates its tab; Delete of an open file closes its tab
  (without asking).
- Tabs: one page widget per open file, all children of the page area, only the selected one
  shown. Opening: already open → select it. Else read the head (`IDE_KIND_HEAD`) and
  `ide_file_kind`; in this task every kind except BINARY and MARKDOWN opens in `ui_code`
  (language "lua", "c" or none; MARKDOWN opens in the code editor with "markdown" until
  9.5e3 adds the choice; BINARY: message box "Binary files open in 9.5e3" for now). Load the
  whole file; a load with replaced bytes (`ui_code_replaced` > 0) warns once in a box.
  Tab text = the file name; two open files with the same name show "name - parent/".
- Modified: `UI_CHANGED` from an editor → `ui_tabs_set_modified` and the status bar; Save
  writes `ui_code_text` in place (truncate and write, as Notepad: FatFs can't rename over a
  file), then `ui_code_set_modified(w, false)`. Errors in a box naming the file; the tab
  stays modified.
- Close (tab ×, Ctrl+W, window close, Exit): a modified file asks "Save changes to <name>?"
  Yes/No/Cancel; Cancel stops the whole close (window close too).
- Keys: Alt+, / Alt+. as menu shortcuts (previous/next, wrapping, then focus the page);
  focus goes to the editor when a tab is selected.
- Find/replace: the editor's `UI_CODE_FIND`/`UI_CODE_REPLACE` and the menu open the library
  find dialog (`ui_find_dialog`), its `UI_FIND` requests call `ui_code_find`/`_replace`/
  `_replace_all` on the current editor; "Cannot find "x"" in a box. Go to Line: input box.
- Build: `kernel/main/rom.cmake`: `set(program_sources_ide ${ACE_UI_CODE} ...)`. 9.5e3 adds
  `${ACE_UI_MD}` and 9.5e4 `${ACE_UI_TERM}`: each set includes `ACE_UI`, so combine with
  `list(REMOVE_DUPLICATES ...)` (check how `rom.cmake` builds `program_sources_*`).
- `programs/etc/start.menu`: `IDE = /sys/ide`, after Notepad if present, else after Terminal
  (`programs/etc/start.menu:17`).

## Steps
1. `ide.h`, `ide.c`, `ide_tree.c`, `ide_tabs.c` as above; `ide <folder>` required in this
   task (no folder: usage on stderr, exit 2; not a folder: error, exit 1). 9.5e3 makes it
   optional.
2. Build wiring and the Start menu entry.
3. Tests:
   - Host: the tree's sort and filter as a pure helper (`ide_tree_sort` over names + is-dir)
     added to `test_ide.c`; the tab-name disambiguation (`ide_tab_names`) likewise.
   - Board: `test/board/ide.t` (new; read `test/board/README.md` for the `.t` format, and
     `wificonf.t`/`settings.t` for a GUI program started from sh with the WM running): make
     `/sd/idetest/` with `main.lua`, `sub/a.lua` and `.hidden`; start `ide /sd/idetest` in the
     background, check `wm list` shows "idetest - IDE", end it with `kill`. (The board can't
     inject input; the rest is by hand.)
   - By hand (add to `COVERAGE.md` "Checks by hand"): tree expand, open by double-click and
     Enter, Lua highlighting, two tabs + Alt+, / Alt+., edit → dot, Save, close asks, New
     File/Folder/Rename/Delete from the right-click menu, Find, resize the split.
4. Docs (same commit): new `doc/user/apps/gui/ide.md` (open a folder, the tree, tabs, keys,
   saving; screenshot with `kernel/tools/screenshot.py` if the WM runs), linked from
   `doc/user/apps/gui/README.md` and `doc/README.md`; `.claude/modules/apps/ide.md` Code map
   gets the new files. Delete this plan; mark 9.5e2 done in `TASKS.md`.

## Open
- Big files: no cap (the code editor has none); a 1 MB file load time on the board is worth
  noting in the commit message.
