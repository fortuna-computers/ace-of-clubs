# Plan: go to definition in the IDE (5.4g1, 5.4g2, 5.4g3)

## Goal
Ctrl+click on a name in the IDE's editor (or F12, or Edit > Go to Definition) opens the file
where it is defined, at its line and column, in Lua and Teal files. Teal's type checker finds
it (precise: scopes, requires, record fields and methods). A plain text scan is the fallback.

Needs 5.4a2 (`tl.lua` in `/sys/lualib`) and 5.4e (Teal file kind). 5.4i is independent.

## Decisions
ide.md "IDE: Teal (5.4e-i)" (Go to definition bullet). What the code also needs:
- Helper `programs/teal-port/tl_refs.lua` -> `/sys/lualib/tl_refs.lua`. Run as
  `/sys/sh/lua /sys/lualib/tl_refs.lua FILE` with the project root as cwd (so `require`s of
  project modules resolve through `./?.lua`, `./?.tl`). Output on stdout, one line per
  reference **whose definition is known**, sorted by line then column:
  `L:C:LEN PATH:DL:DC` (1-based lines and columns, in bytes; LEN in bytes; PATH as `tl`
  reports it: relative to cwd when the file is under it, else absolute). A definition in a
  `.d.tl` file counts (it opens the declaration). Exit 0 even with type errors (lax for
  `.lua`, and a Teal file with errors still gets its references); exit 1 only when FILE
  can't be read or `tl` itself fails, with the reason on stderr.
- `UI_CODE_CTRL_CLICK` appended at the end of `sdk/ui/ui.h`'s event enum (after 5.4i's
  `UI_TERM_CLICK` if that is in, else after `UI_FIND`): `// code editor: Ctrl+click (arg:
  const ui_code_pos *, the clicked position)`.
- Cache in the IDE: one entry per file path (the helper's lines, parsed into an array),
  all entries dropped on any save in the IDE (a save may change definitions in other files)
  and when the project closes. At most one helper running at a time; a request while one runs
  for another file waits for it.

## 5.4g1: the helper (Sonnet, S)
1. DEV lock. Read the vendored `tl.lua`'s type-report API (`get_types` or what this version
   calls it; the type report used by teal-language-server): how a position maps to a symbol
   or type id and where that id was declared (`file`, `y`, `x`). Note the API's names in the
   helper's header comment, with the tl version.
2. Write `tl_refs.lua`: process FILE with an environment that loads `lua55.d.tl` (5.4b2; skip
   if missing), lax mode for `.lua`; walk the report's tokens for FILE; for each name token
   whose symbol has a declaration position, print the line. Names only (not keywords or
   literals). A method call `obj:m` maps `m` to the record field's declaration.
3. Must run on Lua 5.1 (the PC's, for tests) and 5.5 (the Ace).
4. Host test in `make teal-check` (or a sibling target in `make test`): fixture project
   `test/teal/refs/` (`main.tl` requiring `util.tl`, a record with a method, a local shadowing
   a global, a `.lua` module with a `.d.tl` beside it, a `main.lua` using the same module) and
   the expected outputs `test/teal/refs/*.expected`; the test runs the helper with the PC
   `lua` and diffs.
5. Board: `test/board/tl.t` runs the helper on a small two-file project on /sd and checks one
   line; time it (in the commit message: this is the "Indexing…" wait).
6. Docs: none user-facing (internal helper). interpreter.md Code map line. Commit, release,
   TASKS.md.

## 5.4g2: Ctrl+click in the code editor (Sonnet, S)
1. DEV lock. Read `sdk/ui/code/code_view.c`'s mouse handling (line ~640-720: double-click
   selects a word, gutter clicks fold).
2. Ctrl+left-press in the text (not the gutter): move the cursor there (no selection, no
   drag start), then emit `UI_CODE_CTRL_CLICK` with that position. No callback set: behave as
   a plain click (`ui_emit` returns 0). Double-click with Ctrl: as a double-click.
3. vi mode: same (it's a mouse action).
4. Tests: `sdk/ui/test/test_ui_code.c`: emits once with the right position, moves the
   cursor, no selection; gutter Ctrl+click still folds; no callback = plain click.
5. Docs: the code editor's doc page (`grep -rl ui_code_set_language doc/`):
   `UI_CODE_CTRL_CLICK`. Commit, release, TASKS.md.

## 5.4g3: go to definition in the IDE (Opus, M)
1. DEV lock. Read `programs/wm/ide/ide.h`, `ide_tabs.c`, and `ui_watch_fd` in `sdk/ui/ui.h:83`
   (the pipe must be read without blocking the loop; `ide_git.c:61` reads its porcelain pipe
   synchronously: don't copy that).
2. New `programs/wm/ide/ide_def.c` (+ declarations in `ide.h`): the cache, spawning the helper
   (`posix_spawn` with stdout on a pipe, stderr to `/dev/null` or kept for the status bar),
   reading it with `ui_watch_fd`, parsing the lines (parse function pure, in
   `ide_defs.[ch]`, host-tested), and `ide_def_goto(file, pos)`.
3. Triggers: `UI_CODE_CTRL_CLICK` on any LUA or TEAL editor tab; F12 and Edit > Go to
   Definition at the cursor (greyed for other kinds).
4. Lookup: cached file -> find the reference whose `L:C..C+LEN` holds the position -> open
   `PATH` (relative to the project root) at `DL:DC` (the tab-open + set-cursor path that F4
   uses). Not cached -> status bar "Indexing…", start the helper, finish the lookup when it
   ends (only if the user hasn't clicked elsewhere meanwhile: keep the latest request).
5. Fallback `programs/wm/ide/ide_defscan.[ch]` (pure, host-tested): the word under the
   position (Lua identifier chars), then definitions in this order: the current file,
   nearest above the position; then the project's other `.lua`/`.tl`/`.d.tl` files, sorted by
   path, first match. Patterns at a line's start (after blanks): `local function W`,
   `function W`, `function X.W` / `X:W`, `local W` (in a `local a, W =` list too), `W =`,
   `local record W`, `local enum W`, `local type W`, `global W`, `global function W`, and
   `W:` / `W =` inside a `record` body. Comments and strings skipped (a simple line scan:
   `--` to end of line, long brackets tracked across lines).
6. Used when: the helper failed (exit 1, or missing), or its output has no reference at the
   position. Not found either: status bar "No definition found for W".
7. Tests: `test_ide.c`: line parser (good lines, malformed lines skipped with a stderr
   warning; a line without the 3 fields rejected), reference lookup at edges (first and last byte of a name), defscan
   patterns one by one, comment/string skipping, nearest-above rule. COVERAGE "Checks by
   hand": Ctrl+click in a Teal and a Lua project on the board, and the Indexing time.
8. Docs: `doc/user/apps/gui/ide.md` ("Tabs and the editor" or a new "Go to definition"
   section; "Menus and keys": F12, Ctrl+click). ide.md Code map: `ide_def.c`,
   `ide_defs.[ch]`, `ide_defscan.[ch]`.
9. `make test`, build, `BOARD_TEST_ARGS="ide tl" make board-test`. Commit, release, TASKS.md,
   delete this plan file.

## Open
- None beyond ide.md's entry. Back navigation (Alt+Left) is out of scope (decided).
