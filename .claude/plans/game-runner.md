# Plan: the game runner `/sys/game` (9.17g2)

## Goal

`game PATH` runs a Lua game the LÖVE way: no `game.run()` in the script. Plus a Lua example game and its page. After 9.17g1.

## Decisions

Settled: `modules/apps/game.md`, DECISIONS "Game library: full screen, card features, Lua (9.17b-g)" (Lua: the runner). What the code needs beyond it:

- `programs/game/game.c`, installed as `/sys/game` (as the other `/sys` programs, `kernel/main/rom.cmake`). Usage: `game PATH`. PATH a folder: its `main.lua`; a file: itself. Errors (to stderr, exit 2): no PATH (`usage: game PATH`), PATH missing, a folder without `main.lua`.
- It changes to the script's folder (relative image paths work), then spawns `/sys/lua` with `-e` and the script's name: `lua -e "game = require 'game'; dofile(<name, %q-quoted>); game.run()"` (built with the C equivalent of `%q`: escape `\`, `"`, newlines), waits (`waitpid`) and exits with the child's status (a signal: 128 + signal). Spawned (`posix_spawn`, as `programs/wm/wm_start.c:119`), not linked with Lua: Lua is in the ROM once.
- `game` is a global (LÖVE scripts write `function game.draw()`): the `-e` line sets it.
- No extra arguments for the script (`game PATH ARGS` is an error for now: Open).
- Example: the tutorial's Catch in Lua, LÖVE-style without `game.run()`, inline in `doc/game/lua.md` under an "Example" heading (Lua blocks are parsed by `make examples-test`), and the same file in the ROM as `/sys/tests/catch/main.lua` (a `rom_subdirs` folder, `kernel/main/rom.cmake:180`, like `etc/themes`) for the board test and by hand. Not in `/sys/games/` (9.4e's C games) or the Start menu.

## Steps

1. `programs/game/game.c` and its build entry.
2. The Lua Catch: a section "Running a game" + "Example" in `doc/game/lua.md` (9.17g1's page); the same file at `programs/tests/catch/main.lua` → `/sys/tests/catch/`, `programs/tests/gamequit/main.lua` → `/sys/tests/gamequit/` and `programs/tests/gameerr/main.lua` → `/sys/tests/gameerr/` (all three in `rom_subdirs`).
3. Board: `test/board/game.t` gains: `game` alone → usage, exit 2; `game /nonexistent` → the error; `game /sys/tests/gamequit` (its `main.lua` draws one frame and quits from the next `update`; under the WM, started by the test like `ui.t` does) → exit 0; `game /sys/tests/gameerr` (an error in `update`) → the message and traceback on stderr, exit 1.
4. Docs: `doc/user/` page for the `game` program (where the other programs' pages are: `grep -rl "wificonf" doc/user`), `doc/game/lua.md` (running a game), `doc/game/README.md`. `.claude/modules/apps/game.md` Code map: `programs/game/`. `.claude/COVERAGE.md`.
5. TASKS.md: 9.17g2 done (and 9.17g, and 9.17 when all are); delete this plan in the same commit.

## Tests

- Board as in step 3; by hand: `game /sys/tests/catch` plays, Ctrl+Enter goes full screen and back.

## Open

- Arguments for the script (`game PATH ARGS...` → Lua's `arg`): when a game needs them.
