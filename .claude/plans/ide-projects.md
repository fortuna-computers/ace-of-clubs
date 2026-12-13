# Plan: 9.5e3 IDE projects, Markdown and hex tabs

## Goal
Projects become first-class: New Project, Open Project, Recent, Close Project, the start pane
without a project, and the state kept in `.project` (open tabs, active tab, expanded
folders). Markdown files get the Editor/Viewer choice and binary files the read-only hex
view. One layer (the program), one tested commit. Effort M.

**Needs developed:** 9.5e2, 9.5c (folder mode), 9.2.21 (file dialog), 9.2.18c (`ui_md`),
9.16a1 (`ui_hex`) and 9.16a2 (`ui_hex_set_readonly`).

## Decisions
See `modules/apps/ide.md`, Decisions, "IDE (9.5)". What the code needs beyond it:
- Files: `programs/ide/ide_proj.c` (open/close/new, `.project` load and save, recent list,
  the start pane); `ide_tabs.c` gains the viewer and hex pages.
- `ide [folder]`: with a folder, opens it; without, `[ide] reopen` = `1` and a recent list
  → the newest recent project (if it still exists); else the start pane.
- Start pane (no project): the split's left pane hidden (`ui_split_show`), the right shows a
  label "Recent projects" over a list box of the recent paths (Enter/double-click opens) and
  two buttons New Project... and Open Project.... Menus that need a project are greyed.
- Project menu: New Project..., Open Project..., Recent ▸ (the WM menu: if it has no
  submenus, put the recent entries in the File menu as "1 /sd/foo" items under a separator),
  Close Project, Properties... (an input box pair: Main file, Arguments; or a small dialog
  with two fields, OK/Cancel; written to `.project` at once).
- New Project: folder dialog (`UI_FILE_FOLDER`, title "Where to create the project") →
  input box "Project name" (no `/`, not empty, not existing: error and ask again) →
  `mkdir`, write `.project` (`main = main.lua`) and `main.lua` (`print("Hello from
  <name>!")`) → open it with `main.lua` in a tab. Failure (e.g. under `/sys`): an error box
  naming the path; nothing half-made is left (remove what was created).
- Open Project: folder dialog → open. Opening while one is open closes it first (which may
  be cancelled by a Save prompt).
- Open: read `.project` if present (`ide_project_parse`, warnings go to stderr), push the
  folder to the recent list and save it (`ide_recent_save` on `[ide] recent1..8`), restore
  expanded folders (silently skipping missing ones), reopen the tabs that still exist in
  order, select `active`.
- Close (Close Project, opening another, Exit, window close): the Save prompts for each
  modified tab first (Cancel stops); then fill the `ide_project` from the IDE's state (tab
  paths in strip order, active, expanded folders) and write `.project` in place (only if the
  folder is writable: a failure under `/sys` is logged on stderr, not shown).
- A recent entry whose folder is gone: "Folder not found" box and it is removed from the list.
- Markdown: `[ide] md_open` = `ask` (default) / `editor` / `viewer`. Ask: a message box
  "Open <name> in:" with buttons Editor / Viewer / Cancel (if the message box has no custom
  button labels, use Yes/No/Cancel with the text "Open <name> in the viewer? (No: editor)").
  Viewer tab: `ui_md` with the file's text, read-only; a tab context menu / an Edit item
  (Edit > Open in Editor) opens the same file in a code-editor tab (a second tab for the same
  path is allowed only in this case: the key is path + kind). Links: relative `.md` links
  open in a new viewer tab; `#anchor` scrolls; others ignored.
- Binary: `ui_hex` with the whole file, `ui_hex_set_readonly(w, true)`; the status bar shows
  "Offset 0x1A2 | Binary (read-only)".
- `.project` itself is hidden in the tree; opening it is through Properties only.

## Steps
1. `ide_proj.c`, the start pane, the Project menu items enabled; `ide.c` main's argument rule.
2. Viewer and hex pages in `ide_tabs.c`; build: add `${ACE_UI_MD}` to `program_sources_ide`
   (deduplicated).
3. Tests:
   - Host (`test_ide.c`): the state round trip helper `ide_proj_snapshot` (tabs + expanded →
     `ide_project`) if it is pure; New Project name validation (`ide_proj_name_ok`).
   - Board (`ide.t`): `ide` with no argument and no recent list shows the start pane (`wm
     list` title "IDE"); `ide /sd/idetest` with a `.project` naming `tab = main.lua` (check
     nothing crashes; title right); after `kill`, `[ide] recent1` is `/sd/idetest` (`cat
     /sd/etc/system.conf | grep recent1`).
   - By hand (`COVERAGE.md`): New Project under `/sd` and under `/sys` (error), reopen keeps
     tabs and expanded folders, Recent, Markdown ask/viewer/editor, a binary file in hex.
4. Docs (same commit): `doc/user/apps/gui/ide.md` gains Projects (the `.project` keys),
   Markdown and binary files; `ide.md` Code map: `ide_proj.c`. Delete this plan; mark 9.5e3
   done in `TASKS.md`.
