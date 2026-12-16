# Plan: Teal games in the `game` runner (5.4j)

## Goal
`game PATH` runs a Teal game: PATH a `.tl` script, or a folder with `main.tl`. The script's
`.tl` modules can be `require`d. Type errors stop the game before its window opens, the same
way `tl run` does.

Needs 5.4a2 (`tl.lua`, the CLI) and 5.4b1 (`game.d.tl`). In the IDE nothing changes: a Teal
game ending in `game.run()` already runs with Play (`tl run`), as a Lua game does with
`lua` (`doc/game/lua.md:41`).

## Decisions
interpreter.md "Teal (5.4)" (Games bullet). What the code also needs:
- Today `programs/wm/game/game.c:78-107` picks `main.lua` in a folder (or the script),
  `chdir`s to its folder and spawns `/sys/sh/lua -e "game = require 'game'; arg = {[0]=TITLE};
  dofile(SCRIPT); game.run()"`.
- New Lua helper `programs/teal-port/tl_run.lua` -> `/sys/lualib/tl_run.lua`: returns a
  function `run(path)` that type-checks and runs a `.tl` file the way `/sys/sh/tl run` does
  (same environment: `lua55.d.tl` when present; installs `tl.lua`'s package searcher so `.tl`
  modules can be `require`d). On type errors: prints them to stderr as `path:L:C: msg` and
  calls `os.exit(1)`. If the CLI chosen in 5.4a2 is ours, the CLI's `run` uses this helper
  too (one implementation); if it is upstream's, mirror its `run` and say so in the header.
- For `.tl` the `-e` line becomes `game = require 'game'; arg = {[0]=TITLE};
  require 'tl_run'(SCRIPT); game.run()`. Keep the `-e` length check (`code[512]`).
- Folder: `main.lua` first (existing games are unchanged), then `main.tl`; neither: "no
  main.lua or main.tl in PATH". A file: by extension (`.tl`, case-insensitive; `.d.tl`
  refused: "a declaration file can't run").
- Exit statuses stay those of `lua` (`doc/game/lua.md:38`): 0 game ended, 1 error (type
  errors included), 2 bad path.

## Steps
1. DEV lock. Read `programs/wm/game/game.c` and `.claude/modules/apps/game.md` (Runner).
2. `tl_run.lua` and its ROM entry (rom.cmake, next to `lualib/tl.lua`).
3. `game.c`: the choice of script and the `-e` line as above; keep it small (a table of
   `{ext, loader-prefix}` or one branch, whichever is clearer).
4. A Teal sample game for the tests: `programs/tests/catchtl/main.tl` (the `catch` test game
   ported to Teal, with one typed record) and `programs/tests/gameerrtl/main.tl` (a type
   error); add both folders to `rom_subdirs` (`kernel/main/rom.cmake:266`).
5. Tests: `test/board/game.t`: `game /sys/tests/catchtl` runs and quits like `catch` does
   in the existing test (copy its pattern); `gameerrtl` exits 1 with `main.tl:N:` on stderr
   and no window; a folder with neither main file; a `.d.tl` path. `make teal-check` also
   checks `catchtl/main.tl` against `game.d.tl`.
6. Docs: `doc/game/lua.md` "Running a game" (Teal: `main.tl`, type errors), `doc/user/apps/gui/game.md`
   (PATH may be `.tl`), `doc/game/overview.md` one line; if 5.4c is done, the cheatsheet's
   game example says it runs with `game`. game.md Code map: the samples; interpreter.md
   Code map: `tl_run.lua`.
7. `make test`, build, `BOARD_TEST_ARGS="game tl" make board-test`. Commit, release,
   TASKS.md, delete this plan file.

## Open
- Load time: every Teal game start pays `require "tl"` (5.4a1 measures it). If it is long,
  the runner could show nothing for that time; note the number in `doc/game/lua.md`.
