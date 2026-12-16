# Plan 5.4k: the IDE's Play builds Teal to `.compiled/` and runs the Lua

## Goal
Today Play on a Teal project runs `tl run main.tl`. That loads the compiler and type-checks every
`.tl` file on each Play, which takes seconds on the board. Instead, Play compiles only the `.tl`
files that changed into `.compiled/` and then runs the Lua output. When nothing changed, `tl` is
not loaded at all.

## Decisions
The reasons are in `.claude/modules/apps/ide.md`, entry "IDE: Play builds Teal (5.4k)". It
supersedes the Play and Build to Lua points of "IDE: Teal (5.4e-i)". What the code needs beyond
that entry:

- Helper `/sys/lualib/tl_build.lua`, source `programs/teal-port/tl_build.lua`, added to the ROM in
  `kernel/main/rom.cmake` next to `tl_refs.lua` (rom.cmake:450). It is run as
  `/sys/sh/lua /sys/lualib/tl_build.lua [--all]` with the project root as the current folder.
  - It walks the project for `*.tl` files, skipping `*.d.tl` and folders whose name starts with
    `.`, as `ide_tl_files` and `ide_tree_shown` do (`programs/wm/ide/ide_util.c:13`). It uses
    `posix.dir` / `posix.stat` from `posix.so`.
  - A file `X.tl` is stale when `.compiled/X.lua` is missing or `stat("X.tl").mtime > stat(".compiled/X.lua").mtime`
    (strictly greater: FAT has 2 s resolution, and "equal" must not rebuild on every Play).
    `--all` treats every file as stale.
  - It keeps one `tl.new_env` for the whole run, set up exactly like `tl_run.lua`: `feat_lax = "off"`,
    and the `lua55` predefined module when `/sys/lualib/lua55.d.tl` exists. Each stale file goes
    through `tl.process(path, env)`. On syntax or type errors, it prints `path:L:C: msg` lines (the
    same format as `tl_run.lua`'s `report`) to stderr and writes nothing for that file. Otherwise it
    writes `.compiled/X.lua` with `tl.generate(result.ast, ...)`, using the same gen target as
    `tl_run.lua` / `tl gen` defaults, and prints `Wrote: .compiled/X.lua` on stdout.
  - It loads `require "tl"` only when at least one file is stale. A no-op run costs only the walk
    and the `stat` calls.
  - It creates missing folders with `posix.mkdir`, one level at a time (`.compiled/lib/...`). When it
    creates `.compiled/`, it also writes `.compiled/.gitignore` containing `*`.
  - It exits 1 if any file had an error (after trying every stale file), else 0. It writes nothing
    for files that are fresh. A `.compiled/*.lua` whose `.tl` no longer exists is left alone.
- `programs/wm/ide/ide_util.h`: add `#define IDE_TL_BUILD "/sys/lualib/tl_build.lua"` and
  `#define IDE_COMPILED ".compiled"`.
- `find_main` (`programs/wm/ide/ide_run.c:321`): look for `IDE_MAIN_TL` first, then `IDE_MAIN`.
  Projects built with the old Build to Lua have a stale `main.lua` beside `main.tl`. Make the order
  a pure function in `ide_util.c` (for example `ide_main_pick(bool has_tl, bool has_lua)`, or a
  names array exported from there) so `test_ide.c` can test it.
- Play of `main.tl` (`ide_run_play`, ide_run.c:~490): an `ide_seq` of kind `IDE_SEQ_PLAY` with two
  commands, `"build"`: `{ <[ide] lua>, IDE_TL_BUILD, NULL }` and `"play"`: `{ <[ide] lua>, ".compiled/main.lua", NULL }`.
  `ide_seq` already starts the second command only when the first exits 0 (`ide_seq.h:2`). The
  `IDE_SEQ_PLAY` result line is "[exited N]". When the build step fails, the line must read
  `[build failed]`: add that to `ide_seq_exited` for a PLAY sequence whose failing step is named
  `"build"`, and test it in `test_ide.c`. The pane's first line stays `▶ main.tl`.
- Environment: the two Teal Play commands run with
  `LUA_PATH=./.compiled/?.lua;./.compiled/?/init.lua;;`. Our Lua honors `LUA_PATH`, and `;;` adds
  the default path (`programs/sh/lua/lua_ace.h:18-23`), so plain `.lua` modules in the project
  still load. `ide_spawn` (ide_run.c:~340) passes `environ`. Either give it an `envp` parameter
  (build a copy of `environ` with `LUA_PATH` replaced or added), or `setenv`/restore around the
  spawn, as it already does with `chdir`. Prefer the `envp` copy: no global state changes. Lua
  (non-Teal) Play keeps `environ` unchanged.
- After a Play whose build step ran, refresh the tree (`ide_tree_refresh`), as `on_build_end` does.
  Today `.compiled` is hidden by `ide_tree_shown`, so the refresh is cheap and harmless. Do it
  anyway, so the tree stays correct if dot-folders are shown later.
- Build to Lua (`ide_run_build`, ide_run.c:616): no more `run_tl(..., "gen", ...)`. It runs one
  command, `{ <[ide] lua>, IDE_TL_BUILD, "--all", NULL }`, kind `IDE_SEQ_BUILD`, then
  `on_build_end`. The 38-file limit and "No Teal files" box no longer apply to Build: the helper
  prints `No Teal files.` and exits 0 when there are none. `IDE_SEQ_BUILD`'s result line becomes
  `[build done]` on 0 and `[build failed]` otherwise (ide_seq.c:85; it no longer counts argv
  files). Check (Ctrl+F7) is unchanged and still goes through `run_tl`.
- Error locations: a location whose path is `.compiled/X.lua` (with or without `./`), in the pane,
  in `ide_errscan_result` for F4, and in Ctrl+click via `ide_errscan_line`, opens `X.tl` at the
  same line (column dropped) when `X.tl` exists under the project root. Otherwise it opens the
  `.lua` as today. `tl generate` keeps line numbers (checked on the host 2026-12-16: `m.tl:12`
  became `m.lua:12`). Put the mapping in a pure helper, `ide_compiled_source(const char *path, char *out, size_t size)`
  in `ide_util.c` (returns 1 with `X.tl`, 0 when the path is not under `.compiled/`), and call it in
  `open_location` (ide_run.c:~625) after an `access(F_OK)` check.

## Steps
1. `programs/teal-port/tl_build.lua` + rom.cmake line + `test/teal/build.sh` (called from
   `test/teal/check.sh` next to `refs.sh`, check.sh:38; it uses the same host Lua 5.5 and
   `LUA_PATH` setup as check.sh). `posix.so` does not exist on the host: nothing under
   `test/teal/` uses it (grep 2026-12-16). So `tl_build.lua` takes its file system calls from a
   small table `fs = { dir, mtime, mkdir }`, filled from `require "posix"` when that loads. When
   it doesn't, the fallback uses `io.popen` (host only: the board has no `io.popen`), with
   `find`/`stat -c %Y`/`mkdir`. The board always uses `posix`. Keep the fallback to about 15
   lines.
2. IDE: `ide_util.[ch]` helpers (main order, `.compiled` mapping, defines), `ide_seq.c` result
   lines, `ide_run.c` (find_main, Play's two steps with `LUA_PATH`, Build to Lua, `open_location`).
   Host tests in `programs/wm/ide/test/test_ide.c`.
3. Board: add a check to `test/board/tl.t`. Make a two-file project in `/sd/tmp` (`main.tl`
   requiring `lib/util.tl`), run `lua /sys/lualib/tl_build.lua` in it, and expect two `Wrote:`
   lines and `.compiled/.gitignore`. A second run prints nothing. Then
   `LUA_PATH=... lua .compiled/main.lua` prints the expected line.
4. Docs:
   - `doc/user/apps/gui/ide.md` "Running": `main.tl` is looked for first, Play builds the changed
     files to `.compiled/` and then runs `.compiled/main.lua`. Remove "nothing is written to the
     project". Describe `[build failed]` and the error links to `.tl`.
   - `doc/user/apps/gui/ide.md` "Teal: Check and Build to Lua": Build writes to `.compiled/`, has
     no 38-file limit, and ends with `[build done]`/`[build failed]`.
   - `.claude/modules/apps/ide.md` Code map: the changed files.
   - `.claude/modules/apps/interpreter.md`: name `tl_build.lua` next to `tl_refs.lua`/`tl_run.lua`
     where the Teal entry lists the helpers, if it does.
5. `TASKS.md`: move 5.4k to Part 2, and delete this plan file in the same commit.

## Tests
- `test/teal/build.sh` (host):
  - The first run writes every `.tl` file's `.lua`, including one in a subfolder, plus `.compiled/.gitignore`.
  - A second run writes nothing and does not load `tl` (print nothing; check the output is empty).
  - `touch` one source (or set an older mtime on its `.lua`) and only that file is rebuilt.
  - Equal mtimes: no rebuild.
  - `.d.tl` files and dot-folders are skipped.
  - A type error: exit 1, a `file.tl:L:C:` line, no `.lua` written for that file, and the other
    stale files are still built.
  - `--all` rebuilds everything.
  - No `.tl` files: `No Teal files.`, exit 0.
- `test_ide.c`:
  - Main order: tl+lua gives `main.tl`, lua only gives `main.lua`, neither gives none.
  - `ide_compiled_source`: `.compiled/main.lua` gives `main.tl`, `./.compiled/lib/x.lua` gives
    `lib/x.tl`, `main.lua` gives 0, `/abs/.compiled/x.lua` gives 0 (only relative to the root),
    and output too small gives 0.
  - `ide_seq`: a PLAY sequence whose `build` step fails gives `[build failed]`, its `play` step
    exiting 3 gives `[exited 3]`, and a BUILD sequence gives `[build done]`/`[build failed]`.
- Board: the `tl.t` check above.
- By hand (Andre; add to COVERAGE "Checks by hand"): in the IDE, Play a Teal project twice. The
  second Play starts without the build delay. Edit one file and Play: one `Wrote:` line. A
  runtime error links to the `.tl` line.

## Open
- Editing `foo.tl` doesn't re-check an unchanged `main.tl` that requires it (choice A). Check
  (Ctrl+F7) covers the whole project. Recorded in the decision entry.
- 5.4l (standard library snapshot) will make each rebuild faster too. It needs no change here,
  because `tl_build.lua` calls `tl.new_env`, which 5.4l patches.
