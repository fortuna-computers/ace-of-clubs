# Plan: Teal in the IDE: highlighting, running, error links (5.4f, 5.4e, 5.4i)

## Goal
The IDE edits Teal with highlighting and folding (f), runs, checks and builds Teal projects
(e), and opens the file at an error's line when its location is Ctrl+clicked in the output
pane (i). Order: f, e, i, one commit each.

Needs 5.4a2 (`/sys/sh/tl` with `check`/`gen`/`run` on several files, errors as
`path:L:C: msg` on stderr).

## Decisions
ide.md "IDE: Teal (5.4e-i)". What the code also needs:
- New `ui_code_class` value `UI_CODE_TYPE`, added **just before** `UI_CODE_CLASS_COUNT`
  (`sdk/ui/ui_code.h:59`), so the older values keep their numbers. Default color: the
  widget's palette, distinct from KEYWORD and BUILTIN.
- New messages, appended **at the end** of the event enum in `sdk/ui/ui.h` (after
  `UI_FIND`, line ~249), never in the middle:
  - `UI_TERM_CLICK, // terminal: Ctrl+click (arg: const ui_term_click *)` with
    `typedef struct { const char *line; size_t len; int col; } ui_term_click;` in
    `ui_term.h`: `line` is the clicked row's text as UTF-8 (trailing blanks dropped; a
    row of the scrollback when scrolled back), `col` the clicked cell's byte offset in it.
    Valid only during the callback.
  - (5.4g2 adds `UI_CODE_CTRL_CLICK`; not here.)
- `/sys/sh/tl` path is fixed (`#define IDE_TL "/sys/sh/tl"` in `ide.h`); no setting.
- Max 38 `.tl` files per Check/Build (`IDE_SEQ_ARGS` 40 minus `tl` and the verb,
  `programs/wm/ide/ide_seq.h:10`). More: message box "Too many .tl files (N, at most 38)."

## 5.4f: highlighting (Sonnet, S)
1. DEV lock. Read `.claude/modules/apps/code-editor.md` (Code map, "Highlighting").
2. `sdk/ui/code/code_lang_teal.c`: Teal's language, named `"teal"`. Reuse the Lua scanner:
   move `code_lang_lua.c`'s `scan` into a shared function taking the keyword and builtin
   tables (e.g. `code_lua_scan(..., const code_lua_words *)`, declared in
   `code_syntax.h`), so Lua and Teal are two tables over one scanner, not a copy.
   Teal's keywords on top of Lua's: `record enum interface type global as is where
   macroexp`. Its types (class `UI_CODE_TYPE`): `string number integer boolean any nil
   thread userdata`. Words that are keywords only in context (`record`, `enum`, `type`,
   `interface`, `where` can also be field names): mark them KEYWORD only when not right
   after `.` or `:` and not before `=` or `:` as a table key; test both.
3. Register it in `code_syntax.c:91` and `code_syntax.h:43`.
4. Folding: `code_regions.c:249` runs `scan_lua` for `"teal"` too; `record`, `enum`,
   `interface` (as keywords) open a region closed by its `end`. `enum` bodies hold only
   strings: make sure the depth stack stays right.
5. `UI_CODE_TYPE` in `ui_code.c`'s default colors, and in the IDE: `ide_conf` gets a color
   key for it, `ide_settings.c:16` a "Types" row on the Colors page.
6. IDE file kind: `ide_kind.h:6` gets `IDE_KIND_TEAL` for `.tl` (which covers `.d.tl`),
   case-insensitive; the tab opens a code editor with language `"teal"`; status bar says
   "Teal".
7. Tests: `sdk/ui/test/test_code_syntax.c` (Teal lines: annotations, a record, an enum, a
   generic, the contextual words as field names, a long string), `test_code_fold.c`
   (record/enum/interface regions, nested in a function), `test_ide.c` (`.tl`, `.TL`,
   `.d.tl` -> TEAL). `make test`; build.
8. Docs: `doc/developer/ui/` code editor page (the language list, `UI_CODE_TYPE`: find it with
   `grep -rl ui_code_set_language doc/`), `doc/user/apps/gui/ide.md` (file kinds, Colors
   page). code-editor.md and ide.md Code maps: the new file.
9. Board: `BOARD_TEST_ARGS="ide" make board-test`. Commit, release, TASKS.md.

## 5.4e: run, check and build Teal projects (Opus, M)
1. DEV lock. Read `programs/wm/ide/ide_run.c` (Play: `ide_run_play`, line ~476;
   `pick_main` line 316) and `ide_proj.c` (New Project, line ~289).
2. **Play**: if the main file ends in `.tl`, argv is `IDE_TL run <main> <args>` instead of
   `<conf.lua> <main> <args>`. `pick_main`: with the `.project` main missing, try
   `main.tl` when the main is the default `main.lua` (`ide_project.c:12`) and no
   `.project` file exists, then the current tab if it is LUA **or TEAL** (but not `.d.tl`).
3. **Run > Check** (Ctrl+F7): saves all (the save-before-run setting), collects the project's
   `.tl` files (recursive, dot-folders skipped, `.d.tl` included: they are checked too),
   sorted, as paths relative to the project root; runs `IDE_TL check <files>` in the output
   pane through `ide_seq` (a new kind `IDE_SEQ_CHECK`: result line "[check passed]" on 0,
   "[check failed]" otherwise). No `.tl` files: info box "No Teal files in this project.".
4. **Run > Build to Lua**: same collection without `.d.tl`; `IDE_TL gen <files>`
   (`IDE_SEQ_BUILD`, "[built N files]" / "[build failed]"); then refresh the tree
   (`ide_tree` refresh keeps open folders). Both items greyed when a run is going on, and
   "Stop the program?" as Git does (`ide_run_free`).
5. The error scan (`ide_errscan`) runs for Play, Check and Build (today Play only). It learns
   `.tl:` locations: `<path>.tl:<digits>:` with an optional `<digits>:` column after; the
   `lua: ` lock rule stays; for `tl`, the first `.tl:` line wins (it lists errors in file
   order). F4 opens it (column too, when given: `ide_errscan_result` gains a `col`
   out-parameter, -1 when absent; update its callers).
6. **New Project**: the name prompt (`ui_input_box_run`, `ide_proj.c:289`) becomes a small
   modal dialog: Name field, Language drop-down Lua / Teal (Lua selected), OK/Cancel. Teal
   writes `main.tl` (a hello world with one typed function) and `main = main.tl`.
7. Help menu: "Teal Cheatsheet" opening `doc/developer/lua/teal.md` in the Help app, the
   same way the IDE's existing Help items open pages (if it has none, skip).
8. Tests: `test_ide.c`: errscan on `tl` output (`x.tl:3:5: ...`, several errors, mixed with a
   `lua:` traceback from `tl run`), `ide_seq` new kinds' result lines, the `.tl` collection
   helper (put it in `ide_util.c`, pure: takes a directory reader callback, as the tree
   filter does), the 38-file limit. Board `test/board/ide.t`: nothing new is checkable
   without the GUI; a COVERAGE "Checks by hand" line: Play/Check/Build a Teal project.
9. Docs: `doc/user/apps/gui/ide.md` ("Running": Teal, Check, Build to Lua; "Projects": the
   language choice; "Menus and keys": Ctrl+F7). ide.md Code map if files change role.
10. `make test`, build, `BOARD_TEST_ARGS="ide tl" make board-test`. Commit, release,
    TASKS.md.

## 5.4i: error locations as links (Sonnet, S)
1. DEV lock. Read `sdk/ui/term/ui_term.c` around the mouse handling (line ~735-860: mouse
   reports go to the program unless Shift is held; selection by drag).
2. `ui_term`: a Ctrl+left-click (press and release on the same cell, no drag, mouse
   reports **not** taken by the program, or Ctrl+Shift when they are) emits `UI_TERM_CLICK`
   with the row's text and column; it does not start a selection and doesn't focus-steal
   beyond the usual focus on click. Without Ctrl, nothing changes.
3. `ide_errscan`: a pure `ide_errscan_line(const char *line, size_t len, int col, path,
   line, col)` that finds the location **under or nearest left of** `col` in one line (one
   line may hold two locations: a traceback's `file:L:` after the message's). Reuses the
   matcher of 5.4e step 5.
4. IDE: `UI_TERM_CLICK` on the output pane -> `ide_errscan_line`; a match opens the file
   (relative paths against the project root, as F4 does) at the line (and column). No match:
   nothing. Status bar hint after a run that ended in error: "F4 or Ctrl+click the location".
5. Tests: `sdk/ui/test/` term tests (Ctrl+click emits once with the right text and column,
   in the scrollback too; plain click and drag still select; with mouse reports on, Ctrl
   alone goes to the program); `test_ide.c` for `ide_errscan_line` (two locations on a
   line, a click on the message text, a `.tl` with a column, ANSI codes stripped).
6. Docs: the terminal widget page (`grep -rl ui_term_write doc/`): `UI_TERM_CLICK`;
   `ide.md` (doc): Ctrl+click on errors. ui.md: nothing new (no new file).
7. `make test`, build, board `ide term`. Commit, release, TASKS.md, delete this plan file.

## Open
- None beyond ide.md's entry.

## Decided by Andre (2026-12-16), after 3102079 dropped `.project`
These override steps 2, 6 and any `.project`/`pick_main`/`<args>` text above:
- **Play** runs `main.lua` if it exists, else `main.tl` (as `IDE_TL run main.tl`), else the box
  "has no main.lua or main.tl". Nothing else is guessed (no current-tab fallback). No run arguments.
- **Teal New Project** writes `main.tl`, no `.project`.
- 5.4i has no further questions: it builds on 5.4e's `.tl:L:C:` matcher (step 5), so run 5.4e first.
