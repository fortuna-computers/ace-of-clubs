# IDE (`/sys/wm/ide`, task 9.5)

A programming IDE for Lua: a project is a folder, a tree of its files on the left, the open files in tabs on the right (code editor, Markdown viewer or hex view), a Play button that runs the project in an output pane, and a Settings dialog. C on `sdk/ui`. C programs (a compiler) come later. Built in library tasks 9.5a-d (`ui_tabs`, `ui_split`, the file dialog's folder mode, code editor options) and program tasks 9.5e1-e5. What it does for users: `doc/user/apps/gui/ide.md` (written by 9.5e2, extended by each later task).

## Code map

Filled by 9.5e1 and each later 9.5e task (file -> one-line purpose). The library parts (9.5a-d) go in [ui.md](ui.md)'s Code map and [code-editor.md](code-editor.md)'s.

- `programs/wm/ide/ide_recent.[ch]`: the last-8 projects list, load/save through get/set callbacks (9.5e1).
- `programs/wm/ide/ide_kind.[ch]`: file kind by extension and the first 4 KB (NUL, UTF-8) (9.5e1).
- `programs/wm/ide/ide_errscan.[ch]`: `ide_errscan_line` (5.4i, the location under a Ctrl+click) and finds `file.lua:N:` in run output fed in chunks, strips ANSI (9.5e1); also `file.tl:N:` and `file.tl:N:C:` (5.4e).
- `programs/wm/ide/ide.h`: the shared `ide_app` state, `ide_file` (one tab), what the three files below call each other (9.5e2).
- `programs/wm/ide/ide.c`: main, window, menus, toolbar, status bar, layout, find/replace and go to line (9.5e2).
- `programs/wm/ide/ide_tree.c`: the tree: lazy fill, refresh keeping the open folders and selection, right-click New/Rename/Delete (9.5e2).
- `programs/wm/ide/ide_tabs.c`: open files: tab strip, one `ui_code` page each, load/save/close, rename/delete follow-up (9.5e2).
- `programs/wm/ide/ide_proj.c`: projects: open/close/new, recent list through `[ide] recent1..8`, the start pane (9.5e3).
- `programs/wm/ide/ide_run.c`: Play, Stop, the output pane (pty, `ui_term`, error location for F4) (9.5e4); runs an `ide_seq`, `ide_spawn` in the project folder (14.24e); Play of `main.tl` with `tl run`, Run > Check and Build to Lua (5.4e).
- `programs/wm/ide/ide_conf.[ch]`: the `[ide]` settings: struct, defaults, load with validation, save of the changed keys, through get/set callbacks (9.5e5).
- `programs/wm/ide/ide_settings.c`: Edit > Settings... dialog: five pages on `ui_tabs`, OK commits and applies (9.5e5).
- `programs/wm/ide/ide_seq.[ch]`: a run's command queue (Play: one, Git: up to three), next on exit 0, the result line (14.24e).
- `programs/wm/ide/ide_git.c`: the Git menu and buttons: `.git` check, Commit + Push, Pull (refresh, reload changed tabs, open conflicts), Status; porcelain on a pipe (14.24e).
- `programs/wm/ide/ide_def.c`: Go to Definition: the `tl_refs.lua` helper on a watched pipe, per-file cache, request handling, the scan fallback's project walk (5.4g3).
- `programs/wm/ide/ide_defs.[ch]`: parse of the helper's `L:C:LEN PATH:DL:DC` lines, lookup at a position (5.4g3).
- `programs/wm/ide/ide_defscan.[ch]`: the text-scan fallback: word at a position, definition patterns (5.4g3).
- `programs/wm/ide/ide_util.[ch]`: pure helpers: tree filter and sort, tab names, UTF-8 repair on load (9.5e2); the project's `.tl` files through a folder-reader callback (5.4e).
- `programs/wm/ide/test/test_ide.c`: host tests of the core and `ide_util`, in `make test`.
- `test/board/ide.t`: usage and errors, the window's title in `wm list`, nothing on stderr (9.5e2).

## Decisions

- **2026-12-13, IDE (9.5).** (Andre.)
  - **Scope**: Lua only for now; projects, tree, tabs, editors, settings and **Play** (run, no debugger). C on `sdk/ui` (the widgets have no Lua binding), `programs/wm/ide/`, `/sys/wm/ide`, Start menu "IDE"; `ide [folder]` opens a project.
  - **Window**: menus File / Edit / View / Project / Run / Help; a toolbar of buttons (New File, Save, ▶ Play, ■ Stop); a status bar (Ln:Col, language, modified, vi mode); resizable, size remembered in `[ide]`. Left the tree, right the tabs, in a `ui_split`; the output pane under the tabs in a second `ui_split`.
  - **Project = a folder with an optional `.project`** (`key = value` lines: `main`, `args`, `tab` repeated in order, `active`, `expanded` repeated; unknown keys kept; written by the IDE when the project closes). Missing: any folder still opens, Play runs `main.lua`, else the current tab's file. New Project picks a parent folder (the file dialog's folder mode, 9.5c), asks the name, creates the folder, `.project` (`main = main.lua`) and a hello-world `main.lua`. Why a file in the folder: the project travels with it; its own parser because `ace_config` reads only `system.conf`.
  - **Recent projects**: last 8 in `[ide] recent1..8`, File > Recent; a missing folder is dropped when picked. No project open: a pane listing them. "Reopen last project at start": off by default.
  - **Tree**: folders first, then files, sorted, loaded lazily; dot-files hidden. Double-click or Enter opens (a single click selects, so arrowing doesn't open every file). View > Refresh, and after the IDE's own file actions. Right-click: New File, New Folder, Rename, Delete (confirmed).
  - **File kinds**: `.lua` code editor (Lua), `.c`/`.h` code editor (C), other text (no NUL, valid UTF-8 in the first 4 KB) code editor plain, anything else the hex view **read-only**. `.md`: setting Ask (default) / Editor / Viewer; Ask shows Editor / Viewer / Cancel; a viewer tab has "Edit" (opens it in an editor tab).
  - **Tabs** (`ui_tabs`): one tab per file (opening it again switches); Alt+, / Alt+. previous / next, wrapping; Ctrl+W or × closes; unsaved tab, project or IDE close asks Save / Don't Save / Cancel; "•" marks unsaved. Ctrl+S save, Ctrl+Shift+S save all. Files changed outside the IDE aren't noticed (OPEN_QUESTIONS "IDE (9.5)").
  - **Play** (F5, ▶): saves all first (setting, on), runs `/sys/sh/lua <main> <args>` with the project folder as cwd, on a **pty** whose master feeds a `term` widget in the output pane (shown on Play; View > Output Ctrl+J toggles; its height by dragging the split). stdin, stdout and stderr all on the pty, merged and in order, so `io.read`, Ctrl-C and ANSI colors work, like `term`. One run at a time; Play while running asks "Restart?". **Stop** (Shift+F5, ■): hang-up, then kill after 2 s. The end prints `[exited N]`.
  - **Errors**: the IDE scans the output for `file.lua:N:`; after a run that ends in error the status bar shows the location and F4 (Run > Go to Error) opens it. The output text isn't clickable (that would need a terminal-widget API).
  - **Settings**: a modal dialog with pages on `ui_tabs`: Editor (font, tab width, spaces/tabs, vi mode, auto-indent, line numbers, bracket matching, folding), Colors (each syntax class, background), Layout (tree left/right, toolbar, status bar, output height), Run (save before Play, clear output each run, interpreter path), Files (Markdown opens in, reopen last project). OK applies to every open tab and saves `[ide]`; Cancel drops. No remappable keys, no init script (later tasks if wanted).
  - Why: Andre's outline (project folder, tree, tabs, kinds, Alt+, / Alt+., "very configurable") and his choices B (Play, no debugger), library widgets for tabs and split, `.project`, a Settings dialog, a folder mode in the file dialog.

- **2026-12-14, IDE core (9.5e1).** Unknown `.project` keys with `=` are kept in `extra` silently, lines without `=` are kept and warned; bad, absolute, `..` or too-long paths and values are dropped with a stderr warning; `active` is range-checked after the whole file is parsed (it may precede the tabs) and -1 is not written. Error scanner: the first match of any line is kept until a `lua: ` line matches, which locks it; a line counts when its newline arrives. The UTF-8 check is local (no overlongs, surrogates, > U+10FFFF); a sequence cut at the end of the 4 KB head is accepted. `ide_recent_load` skips gaps and duplicates; save unsets the keys past n.
- **2026-12-14, Git in the IDE (14.24e).** (Andre.) The IDE runs `/sys/sh/git` in the output pane on Play's pty; it doesn't link libgit2. That gives git's real output, and the credential prompt works in the pane. A richer source-control panel on libgit2 would be a later task. A Git menu (between Run and Help) with Commit + Push… (Ctrl+Shift+K), Pull (Ctrl+Shift+L) and Status, plus two toolbar buttons, all greyed or hidden without `.git`. Commit + Push saves all, checks `git status --porcelain` first (empty: "Nothing to commit."), asks for a non-empty message, then runs `add -A`, `commit -m`, `push` in sequence, stopping at the first failure (our `sh` has no `&&`). No Push-only item. Pull saves all, runs `git pull`, refreshes the tree, reloads changed open tabs and opens conflicted files. A git command while a program runs asks "Stop the program?". No settings; the git path is fixed. Plan `.claude/plans/git-ide.md`.

- **2026-12-15, Git in the IDE as built (14.24e).**
  - The queue runner: each command of an `ide_seq` gets its own pty; intermediate steps print only their "▶ git ..." header, the last one "[exited 0]". Play is a one-command queue; the error scan runs only for Play. Play's "Restart?" and Git's "Stop the program?" share `ide_run_free()`; `run.restart` became `run.then`.
  - `ui_input_box` can't grey OK on empty text, so an empty message is refused with a box and asked again, the text kept.
  - Pull opens conflicted files (UU, AA, DU, UD) only when `git pull` exited nonzero; after Stop it only refreshes. Tabs remember their file's mtime and size at load and save; a modified tab is never overwritten by the reload (Pull saves all first).
- **2026-12-16, IDE: Teal (5.4e-i).** (Andre.)
  - **Play** on a `.tl` main runs `/sys/sh/tl run <main> <args>` (the path is fixed, like git's). Type errors stop the run. Nothing is written to the project. Run > **Build to Lua** runs `tl gen` on every `.tl` file (not `.d.tl`), writes the `.lua` next to it, then refreshes the tree. It uses the same `ide_seq` queue and output pane. Run > **Check** (Ctrl+F7) runs `tl check` on the project's `.tl` files in the output pane, and its errors become links (5.4i). There's no check on save and no gutter marks for now: that would need a `ui_code` line-mark API and a measured `tl check` time (Andre's choice B; it can grow into check on save later). Why: Teal's point is catching errors before running, and generated files would clutter the tree (choice A of: `tl run`; `tl gen` + `lua`; warnings only).
  - **Projects**: `.tl`/`.d.tl` open as language "Teal". New Project asks Lua (default) or Teal; Teal writes `main.tl` and `main = main.tl`. With no `.project`, Play tries `main.lua`, then `main.tl`, then the current tab.
  - **Highlighting**: `code_lang_teal.c` reuses the Lua scanner, plus Teal's keywords and the built-in type names as their own class. Folding covers `record`/`enum`/`interface ... end`.
  - **Error links**: `ui_term` gets `UI_TERM_CLICK` (Ctrl+click: the clicked line's text, scrollback included, and its column). The IDE runs its error scanner on that text (now also `file.tl:N:` and `file.tl:N:C:`) and opens the file at that line. There's no underline. Why: the smallest widget API that does the job, and it uses the same gesture as go to definition (choice A of: click message; underlined links; an Errors list).
  - **Go to definition**: Ctrl+click in the editor (`ui_code` gets `UI_CODE_CTRL_CLICK` with the position), F12, or Edit > Go to Definition. A Lua helper `/sys/lualib/tl_refs.lua FILE` uses `tl.lua`'s type report and prints `L:C:LEN path:DL:DC` lines, `.lua` files in lax mode. The IDE runs it in the background on the first use and after saves, shows "Indexing…", and caches the result per file until saved. If nothing is found, a C text scan (`function name`, `local name =` ...) is the fallback. No Back. Why: tl's checker knows scopes, requires and methods, and a line format means no JSON parser in C (choice A of: tl + fallback; text scan only; tl only).
  - Plans `.claude/plans/teal-ide.md` (f, e, i) and `teal-goto-def.md` (g1-g3).

## Open questions

See OPEN_QUESTIONS "IDE (9.5)".
