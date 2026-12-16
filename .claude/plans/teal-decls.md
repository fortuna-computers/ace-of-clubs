# Plan: Teal declarations for the Ace's Lua libraries (5.4b1, 5.4b2)

## Goal
A `.d.tl` declaration file for every Lua library on the Ace, so a Teal program that
`require`s one is type-checked; Lua 5.5's standard-library additions declared too. Each file
is checked on the PC by `make teal-check` and installed in `/sys/lualib/`.

Needs 5.4a2 (the `tl` CLI and `make teal-check`).

## Decisions
interpreter.md "Teal (5.4)". What the code also needs:
- Sources `programs/lualib-decl/<module>.d.tl`; installed as `/sys/lualib/<module>.d.tl`
  (rom.cmake, next to the `lualib/*.lua` entries, around line 382). A dotted module goes in
  folders like its `.lua` does: `socket/http.d.tl` -> `/sys/lualib/socket/http.d.tl`.
- Source of truth for each signature: the module's `doc/` page first, then the C binding
  (`luaL_Reg` tables, `luaL_check*`/`luaL_opt*` calls, what it pushes). Where the page and
  the code disagree, the code wins, and the page is fixed in the same commit (say so in the
  commit message).
- Style: one `local record <mod> ... end`, `return <mod>`. Constants as fields; userdata
  objects as `record` with methods (`interface` only when two kinds share methods). Options
  tables as their own records. Functions that return `nil, errmsg, errno` on failure are
  declared `function(...): T, string, integer` (Teal's convention for multiple returns).
  Callbacks get function types. No `any` unless the C code really takes any value; when it is
  needed, a comment on the line says why.

## 5.4b1: `ace`, `posix`, `game`
1. Take the DEV lock.
2. `posix.d.tl` from `doc/developer/lua/lua-posix.md` and `programs/lualib/posix.so/posix.c`.
3. `ace.d.tl` from `lua-ace.md` and `programs/lualib/ace.so/ace.c` (audio and I2C included).
4. `game.d.tl` from `doc/game/lua.md` and `programs/lualib/game.so/*.c` (with `game.audio`).
   The `game PATH` runner calls the script's callbacks: declare their types too, as a record
   the script can annotate (`local cb: game.Callbacks = {...}`), if `lua.md` describes them.
5. Fixtures `test/teal/use_<module>.tl`: each calls every function once with the right types
   (not run, only checked) and is part of `make teal-check`. One `test/teal/bad_<module>.tl`
   per module with a deliberate type error, checked by `make teal-check` to **fail** (so the
   declarations aren't `any` in disguise).
6. ROM install, build, `make test`. On the board: add to `test/board/tl.t` a `tl check` of a
   file that `require`s `posix` and `ace` (proves the `.d.tl` are found through
   `package.path` on the Ace).
7. Docs: each module's page (`lua-posix.md`, `lua-ace.md`, `doc/game/lua.md`) gets one line
   "Teal: `/sys/lualib/<mod>.d.tl` declares this module (see [Teal](teal.md))". The link
   target is written in 5.4d; until then, link `../../user/apps/posix/tl.md`. interpreter.md
   Code map: `programs/lualib-decl/`, `test/teal/`.
8. Commit, release the lock, TASKS.md row to Part 2.

## 5.4b2: `ui`, `socket`, `ssl`, Lua 5.5
1. `ui.d.tl` from `doc/developer/lua/lua-ui.md` (and `ui-lua-custom.md` if 9.2.14b is done
   by then; otherwise only what `programs/lualib/ui.so/` exports now) and `lui*.c`. Widgets
   are many kinds sharing methods: an `interface Widget` and a record per kind.
2. `socket.d.tl`, `socket/http.d.tl`, `socket/url.d.tl`, `ltn12.d.tl`, `mime.d.tl` from
   `lua-socket.md` and LuaSocket's own docs in `programs/luasocket/` (only what we ship:
   interpreter.md "LuaSocket"); `ssl.d.tl`, `ssl/https.d.tl` from `lua-ssl.md`.
3. `lua55.d.tl`: Lua 5.5's standard-library additions that Teal's built-in 5.4 definitions
   lack (compare the 5.5 manual's §6 with Teal's `tl.lua` standard library declarations;
   e.g. `table.create`). A global environment definition, loaded by default by `/sys/sh/tl`
   (5.4a2 step 2) and by `make teal-check`.
4. Fixtures and bad fixtures as in b1. Board: `tl.t` checks a file that uses `ui` and
   `socket`, and one that calls `table.create`.
5. Docs: the "Teal:" line on `lua-ui.md`, `lua-socket.md`, `lua-ssl.md`; `tl.md` says the
   5.5 additions are declared, listing them.
6. Commit, release the lock, TASKS.md row to Part 2, delete this plan file.

## Tests
`make teal-check`: every `.d.tl` checks, every `use_*.tl` checks, every `bad_*.tl` fails.
Board: `tl.t` finds the declarations in `/sys/lualib`.

## Open
- None. If a binding's behavior can't be typed cleanly (e.g. one argument that is a number or
  a table), write a union type and list the case in the commit message.
