# Plan 5.4l: Teal standard library snapshot (5.4l1 spike, 5.4l2 build)

## Goal
Every `tl` run on the board (`tl run`, `tl check`, `tl gen`, Go to Definition's `tl_refs.lua`,
`tl_run.lua`, 5.4k's `tl_build.lua`) spends about 3.4 s of CPU type-checking the prelude and the
standard library declarations inside `tl.new_env` (`programs/teal/tl.lua:7652-7708`). The result
is the same every time. So: build it once on the PC, store it as `/sys/lualib/tl_stdlib.luac`, and
load it instead. Expected: `catchtl/main.tl` from about 5.7 s to about 2.5 s.

Measured on the board on 2026-12-16 (tlbench.lua on `/sys/tests/catchtl/main.tl`, CPU seconds):
load tl 0.26, stdlib check 3.4, script check 1.7, gen 0.4, total ~5.7 s (~6.3 s wall). GC tuning
is not worth it (generational mode: no change; pause 1000 or a stopped collector: about 15%).
With the collector stopped, the heap still ended at 1.3 MB and gen got 3× slower: Lua ran
emergency collections, so some process memory limit is being hit. That is worth a separate look
and is not part of this task.

## Decisions
The reasons are in `.claude/modules/apps/interpreter.md`, entry "Teal stdlib snapshot (5.4l)".
What the code needs:

- **Snapshot content**: the `stdlib_globals` table as it stands right before `env.globals = {}`
  (tl.lua:7707), after the `needs_compat` and `set_special_function` edits. It also holds the
  module locals `last_typeid` (tl.lua:1657) and `fresh_typevar_ctr` (tl.lua:7607). `lua55.d.tl`
  is **not** in it: it is a predefined module that each env loads after the stdlib
  (tl.lua:7721), so it stays per env and the snapshot does not depend on it.
- **Format**: Lua source written by `programs/teal-port/tl_snapshot.lua`, a host-only script run
  with the PC's Lua 5.5. It creates every table node first (`local n = {} for i = 1, N do n[i] = {} end`),
  then sets each node's fields (scalars inline, table references as `n[k]`), then
  `return { version = "<tl.VERSION>", last_typeid = ..., fresh_typevar_ctr = ..., globals = n[root] }`.
  Shared and cyclic references survive because every table is one node. Keys may be tables too:
  handle them the same way. Any function, userdata or thread in the graph is an error: the
  generator stops with the path to it (the spike found none). **Metatables** (Andre, 2026-12-16,
  option 1 of: re-apply on load; drop them; drop the snapshot): the spike found two, both only
  `__tostring`: `type_mt` on 1916 type tables and the parser's `node_mt` on 7 AST nodes (under
  `globals.FILE.t.def.meta_fields.__is.macroexp`). The generator records which nodes carry which
  of the two (any other metatable is still an error) and the snapshot returns them as
  `types = {...}` and `nodes = {...}`; the loader runs `setmetatable(n, type_mt)` /
  `setmetatable(n, node_mt)` on them. `node_mt` is a local inside the parser's `do` block
  (tl.lua:2556): the sed lifts it to module scope so the loader can reach it. Why: `tostring` of a
  stdlib type stays identical to upstream (error messages that print a type), for ~1900 cheap
  calls. `luac -s`
  compiles the source to `tl_stdlib.luac`. If the source is too big for one chunk (Lua's limit of
  constants or registers per function), the generator splits the linking into several local
  functions of a few thousand statements each.
- **How the generator gets at locals**: `stdlib_globals`, `last_typeid` and `fresh_typevar_ctr`
  are locals of tl.lua. The `tl_lua.sed` patch (below) also adds
  `tl._snapshot_state = function() return stdlib_globals, last_typeid, fresh_typevar_ctr end`, so
  the generator calls `tl.new_env({})` and then reads them. No `debug` library tricks.
- **Patch** `programs/teal-port/tl_lua.sed`, applied to `programs/teal/tl.lua` (still
  unchanged upstream) wherever `tl.lua` is installed or tested: `rom.cmake` before `luac`, and
  `test/teal/check.sh`. It changes the branch at tl.lua:7652 so that
  `if not stdlib_globals then stdlib_globals = load_stdlib_snapshot() end` runs first, and the
  existing body runs only when it is still nil. `load_stdlib_snapshot()`:
  - finds `tl_stdlib.luac` in the folder of `package.searchpath("tl", package.path)` (the
    same folder works on the host and on the board, where it is `/sys/lualib/`);
  - returns nil silently when the file is missing;
  - `loadfile`s and calls it with `pcall`. On a load error, or when `snap.version ~= tl.VERSION`,
    it prints one line to stderr, `tl: stdlib snapshot not used: <why>`, and returns nil;
  - otherwise it sets `last_typeid = snap.last_typeid` and
    `fresh_typevar_ctr = snap.fresh_typevar_ctr` and returns `snap.globals`.
  Also patch in `tl._snapshot_state` (above). Keep the sed small: each change has one anchor line
  and a comment that says why.
- **Build** (`kernel/main/rom.cmake`, next to the bytecode loop at rom.cmake:404-430). When
  `luac55_ok` and a host `lua` 5.5 is found (same `HINTS`), there are two custom commands:
  1. `sed -f tl_lua.sed tl.lua > teal/tl.patched.lua`, then the existing `luac -s` on that (so
     the ROM's `tl.lua` is the patched one);
  2. `LUA_PATH=<teal/>?.lua;; lua tl_snapshot.lua > teal/tl_stdlib.lua`, then
     `luac -s -o teal/tl_stdlib.luac`. This depends on `tl.lua`, `tl_lua.sed` and
     `tl_snapshot.lua`, and goes in the ROM as `lualib/tl_stdlib.luac`.
  Without a Lua 5.5: the patched `tl.lua` still goes in as source and there is no snapshot, with
  a CMake warning like today's.

## 5.4l1: spike (S, Opus; stop and report to Andre)
**Status (queue run 2026-12-16):** steps 1-3 and 5 done on the PC and stashed as
`queue: 5.4l1 skipped` (`tl_lua.sed`, `tl_snapshot.lua`; report in `.claude/QUEUE_REPORT.md`).
It stopped at step 2 on the metatables, now decided (see Format). Resume: `git stash pop` that
stash, add the metatable re-apply, rerun step 5, then do steps 4 and 6 (board) and 7.

A throwaway script on the PC and one board run. Nothing is committed but the notes, unless it
all works, in which case the generator is the start of 5.4l2.
1. Write `tl_snapshot.lua` (above) and the `tl_lua.sed` patch.
2. Walk the graph and report: node count, any function/userdata/thread (expected none; if
   there are some, list where and stop), any metatable other than `type_mt`/`node_mt` (same),
   and the `.lua` and `.luac` sizes.
3. Check there is no other module-level state that `new_env` fills on the first call besides
   `stdlib_globals`: read tl.lua around 7600-7720 and grep the locals assigned there (env.modules,
   env.loaded from the prelude/stdlib check, `TL_DEBUG`, any cache). List what you found.
4. Check that typeids match: the typeids `tl.lua` hands out while loading (before `new_env`)
   must be the same on the PC and on the board, because the snapshot continues that sequence. Print
   `last_typeid` right after `require "tl"` on both.
5. Equivalence on the PC: run `make teal-check`'s file list (`test/teal/check.sh`) with and
   without the snapshot, and diff the output (`tl check --global-env-def lua55` each file, plus
   the `bad_*.tl` errors). They must be identical.
6. Board: copy the patched `tl.lua` (bytecode) and `tl_stdlib.luac` to `/sd/tmp` and time
   `require "tl"`, the snapshot load, and `tl check catchtl/main.tl` with and without it. Also
   record the peak Lua heap.
7. Report to Andre in the conversation and in the commit message (the notes go into the
   interpreter.md entry): the numbers, the sizes, anything unexpected. Andre decides whether
   5.4l2 goes ahead as planned.

## 5.4l2: build, patch, tests (M, Opus)
1. `programs/teal-port/tl_snapshot.lua` and `tl_lua.sed` (from the spike, cleaned).
2. `rom.cmake` as above. A clean `make` puts `/sys/lualib/tl_stdlib.luac` and the patched
   `tl.lua` in the ROM.
3. `test/teal/check.sh`: build the patched `tl.lua` into `$work` and the snapshot into `$work`,
   and point `LUA_PATH` at `$work` first. Run the whole check twice, with the snapshot and with it
   moved away, and compare the output text: it must be identical. Add a check that a
   snapshot whose `version` is edited to `"0"` prints `tl: stdlib snapshot not used:` and still
   passes. `refs.sh` runs with the snapshot.
4. `test/board/tl.t`: `tl check` on a fixture passes, `tl check` on a bad fixture prints its
   error (with the snapshot in the ROM), and `ls /sys/lualib/tl_stdlib.luac` exists.
5. Docs:
   - `doc/user/apps/posix/tl.md`: one paragraph on the snapshot (what it saves, the fallback
     line and when it shows up).
   - `.claude/modules/apps/interpreter.md`: the Code map or the Teal notes gain `tl_lua.sed`,
     `tl_snapshot.lua` and `tl_stdlib.luac`, plus the board numbers from 5.4l1.
   - COVERAGE: the timing is a check by hand.
6. Board timing by hand (Andre, or DEVELOP with the board): `tl check` and Play of `catchtl`, before
   and after. Record it in the commit message.
7. `TASKS.md`: move 5.4l1/5.4l2 to Part 2, and delete this plan file with 5.4l2.

## Open
- If the spike finds functions in the graph (for example, a type that holds a closure), the plan
  needs a new decision: rebuild those parts after loading, or drop the snapshot. Andre decides.
- The process memory limit that triggers emergency collections (see Goal) is a separate
  investigation and not a task yet.
- Later add-ons, not planned: a compiled-output cache keyed by a content hash (it skips `tl`
  when nothing changed, which 5.4k already does by mtime for the IDE), and check on save in
  the IDE.
