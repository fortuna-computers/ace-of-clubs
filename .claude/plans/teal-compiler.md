# Plan: the Teal compiler on the Ace and the PC (5.4a1, 5.4a2)

## Goal
`tl` (the Teal compiler) runs on the Ace (`/sys/sh/tl`, `/sys/lualib/tl.lua`) and on the PC
(for `make teal-check`). 5.4a1 is a smoke test that stops and reports; 5.4a2 finishes the install.

## Decisions
interpreter.md "Teal (5.4)". What the code also needs:
- Source: github.com/teal-language/tl, the newest **stable** release tag. Record the tag and
  the sha256 of the tarball in interpreter.md's "Now" (as LuaSocket's entry does).
- `programs/teal/`: upstream files unchanged: `tl.lua`, the CLI script (`tl` at the repo root
  in recent releases; check), `LICENSE`. Nothing else (no `tl.tl`, no specs).
- `programs/teal-port/`: our changes only, if any (patches for 5.5 as whole replaced files or
  a small build-time edit, whichever is smaller; say which in the commit).
- ROM install in `kernel/main/rom.cmake` (see how `lualib/socket.lua` is listed, around
  line 382): `lualib/tl.lua`, and `sh/tl` built from the CLI script with its first line
  replaced by `#!/sys/sh/lua`. A `#!` file in /sys is executable
  (`doc/internals/modules/kernel-fs.md:215`; `doc/internals/processes.md:73` for the loader).
- Lua search path on the Ace: `programs/sh/lua/lua_ace.h:20` already has `/sys/lualib/?.lua`.
- PC Lua is 5.1.5 (`/usr/bin/lua`); `tl.lua` supports 5.1 (`compat53` optional).

## 5.4a1: smoke test (stop after it)
1. Take the DEV lock (`/dev` rules). Fetch the release, copy the files into `programs/teal/`.
2. **Check the CLI's `require`s.** Upstream's CLI has needed `argparse` and `lfs`
   (luafilesystem, a C module) in past releases. List what this release needs. Do **not**
   vendor any of them: that is a new dependency (CLAUDE.md). Instead, for the smoke test,
   call `tl.lua`'s API directly from a throwaway script on the SD card (`/sd/tlsmoke.lua`):
   `local tl = require "tl"`, then the API's check/gen functions on a sample file.
3. Install `tl.lua` in the ROM (rom.cmake), build, flash.
4. On the board (kshell-drive.sh or the UART), measure with `os.clock()` and the Settings
   Processes page / `ace` memory info (`doc/developer/lua/lua-ace.md`):
   - `require "tl"` alone: time and memory.
   - type-check a ~50-line Teal sample (records, a generic function, an error on purpose):
     time, the error message's exact format (`file.tl:L:C: msg`?).
   - generate Lua from it and run the result.
   - stack: any "C stack overflow" (`LUAI_MAXCCALLS` is 80; interpreter.md "Stack").
   - anything that breaks on 5.5 (read-only `for` variables, `global` as a name: our
     build keeps `LUA_COMPAT_GLOBAL` on, `programs/sh/lua/luaconf.h:345`).
5. On the PC: `lua programs/teal/<cli> --version` and a check of the same sample with Lua 5.1;
   note what is missing.
6. **Stop and report to Andre** (Slack webhook per the `/dev` skill), with the numbers and:
   (a) what the CLI needs and the options: vendor `argparse` (pure Lua, one file) plus a `lfs`
   shim on `posix.so`, or our own small CLI (`check`, `gen`, `run`, `types`, `--version`) on
   `tl.lua`'s API in `programs/teal-port/tl`; (b) whether load time asks for precompiling
   (needs a host 5.5 `luac`). Commit only what builds and passes `make test` (the vendored
   files and the ROM entry), with the measurements in the commit message and in
   interpreter.md's "Now". Release the lock.

## 5.4a2: install and PC check (after Andre's answer)
1. The CLI as Andre chose, installed as `/sys/sh/tl` (first line `#!/sys/sh/lua`).
   Commands needed later: `tl check FILE...`, `tl gen FILE...` (each writes `FILE.lua` beside it; the IDE passes up to 38 files at once),
   `tl run FILE [args]` (exit status: the program's, 1 on type errors), `tl --version`.
   Type errors go to stderr as `path:L:C: message`.
2. Default global environment definition: `/sys/sh/tl` loads `lua55` (`/sys/lualib/lua55.d.tl`,
   written in 5.4b2) when it exists, so 5.4b2 needs no CLI change. Make it a no-op until then.
3. `make teal-check` in `kernel/Makefile`: runs the PC's `lua` on the vendored CLI (or the
   API, as in a1) over every `programs/lualib-decl/*.d.tl` (none yet: the target passes on an
   empty set) and a fixture `test/teal/ok.tl`; fails on any type error. Hook it into `make test`.
   It needs no ESP-IDF environment.
4. Board test `test/board/tl.t` (format: `test/board/README.md`): `tl --version`; check of a
   good and a bad file on /sd (bad: exit 1, `x.tl:3:` on stderr); `tl gen` writes `x.lua` and
   `lua x.lua` prints the expected line; `tl run` with arguments; a `require` of a second
   `.tl` module from the same folder.
5. Docs (same commit): new `doc/user/apps/posix/tl.md` (next to `lua.md`: commands, options,
   errors, time and memory from a1, the version), linked from `doc/README.md`'s tree and from
   `programs/README`'s `/sys/sh` list; interpreter.md "Now" gets a Teal entry and the Code map
   lines for `programs/teal/`, `programs/teal-port/`, `test/teal/`, `test/board/tl.t`.
6. Run `make test` and `BOARD_TEST_ARGS="tl lua" make board-test`. Commit, delete this plan
   file, update TASKS.md (rows 5.4a1/a2 to Part 2).

## Tests
- a1: the measurements above (no committed test).
- a2: `make teal-check` (in `make test`), `test/board/tl.t`.

## Decided by Andre after 5.4a1 (2026-12-16)
- CLI: vendor upstream's `tl` and `argparse` (pure Lua, one file, in `programs/teal/`); no own CLI.
- Bytecode: yes, precompile `tl.lua` (startup was ~6.6 s). Andre OKs installing Lua 5.5 on the host
  (the ROM build needs its `luac`; build from lua.org source into a user folder, check that the
  bytecode loads on the board: header sizes, 32-bit target).
- PC compat (Andre had no preference): with Lua 5.5 on the host, `make teal-check` runs `tl` on it and
  needs neither `compat53` nor a shim. Fallback only if that fails: a `table.move` shim in the check script.
