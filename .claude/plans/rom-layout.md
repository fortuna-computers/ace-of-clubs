# Plan: ROM disk layout, /sys/sh and /sys/wm (task 1.7)

## Context
`/sys` is flat today. About 60 programs sit at the top, beside the `tests/`, `lualib/` and `etc/` folders. Task 1.7 splits the programs into `/sys/sh` (text programs) and `/sys/wm` (GUI programs), puts both on PATH, and makes `programs/` mirror the new layout. Decisions: DECISIONS "ROM disk layout (1.7)".

**Wait until 12.3b is done** (it holds DEV.lock and adds `programs/screenshot`).

## Target layout
```
/sys/README  /sys/init
/sys/sh/   sh lua vi config fetch gopher halt host i2c mq nc ntp ping reboot
           telnet wifi screenshot + every sbase tool + [
/sys/wm/   wm term wificonf
/sys/tests/ /sys/lualib/ /sys/etc/   (unchanged)
```
Sources: `programs/sh/<prog>/` and `programs/wm/<prog>/` (so `programs/sh/sh/` and `programs/wm/wm/`). `programs/init/` and `programs/README` stay at the top. The build-only folders (`sbase`, `sbase-port`, `luasocket`, `luasocket-port`, `luassl`) stay at the top and are still in `rom_skip`.

## Steps
1. **Move the sources** with `git mv`, so history follows the files: the 17 text programs into `programs/sh/` and `wm`, `term`, `wificonf` into `programs/wm/`. Add any program that appeared since this plan to the matching side: GUI means it opens a window.
2. **`kernel/main/rom.cmake`**
   - `rom_subdirs` becomes `sh wm tests lualib etc`. The existing loop already builds program folders inside a subdir (as it does for `tests/hello`), and `rom_program` keys per-program settings by base name, so `program_stack_size_sh` and the other per-program variables keep working.
   - Fix the absolute source paths: `programs/lua/...` (lua_ace.h, lua_exports.map) becomes `programs/sh/lua/...`, and `programs/vi` becomes `programs/sh/vi`.
   - Name sbase tools `sh/${name}` in the ROM table, `[` becomes `sh/[`, and the clash check looks at `${rom_dir}/sh/${name}`.
   - New check: fail with a clear message when a name exists under both `programs/sh/` and `programs/wm/` (one PATH namespace). Built outputs are flat in `${program_dir}` by base name, so this check also guards against two programs overwriting each other's output.
3. **`kernel/Makefile`**: host-test paths `../programs/sh/...` become `../programs/sh/sh/...`, `../programs/wm/...` become `../programs/wm/wm/...`, and so on for fetch, gopher, lua, nc, ping, telnet and wificonf. Add one variable per program folder if that makes the rules clearer.
4. **Paths in code** (all absolute; programs don't depend on PATH):
   - `kernel/main/main.c` `INIT_PATH` stays `/sys/init`.
   - `kernel/proc/proc_spawn.c`: `SYSTEM_SHELL` becomes `/sys/sh/sh`, `DEFAULT_PATH` becomes `/sys/sh:/sys/wm`.
   - `programs/init/init.c`: `SHELL` `/sys/sh/sh`, `WM` `/sys/wm/wm`, `PATH` `/sys/sh:/sys/wm`.
   - `programs/sh/sh/sh.c:853`: fallback PATH `/sys/sh:/sys/wm`.
   - `programs/wm/term/term.c`: `SELF` `/sys/wm/term`, shell `/sys/sh/sh`.
   - `programs/wm/wm/wm.h`: `WM_WIFI_APP` `/sys/wm/wificonf`.
   - `programs/etc/start.menu`: `Terminal = /sys/wm/term`.
   - `programs/tests/`: wmtest and uitest (`/sys/wm/wm`), ptytest (`/sys/sh/sh`), syscalls.lua (`/sys/sh/echo`, `/sys/sh/sleep`; `/sys/none` stays a missing path).
   - Grep `'"/sys/[a-z[]'` over `kernel programs sdk test` to find the rest. Excluding `/sys/tests`, `/sys/etc` and `/sys/lualib`, the only results should be the new paths.
   - Comments that name old paths (proc.h:104 example, uitest/wmtest headers): update them.
5. **Host tests**: `make test` must pass. kernel/proc/test/test_proc_table.c sets PATH `/sys`. If that only feeds its own expectations, leave it; otherwise change it to the new PATH.
6. **Board tests** (`test/board/`): grep for `/sys/` and update every program path (about 30 files: sh.t, programs.t, wm.t, term.t, wificonf.t, crash.t, ...). New checks, in `programs.t` or `fs.t`:
   - `ls /sys` prints exactly `README etc init lualib sh tests wm` (plus `doc` once 9.12a is in).
   - `echo $PATH` prints `/sys/sh:/sys/wm`.
   - A /sys/sh program and a /sys/wm program are found by bare name, e.g. `command -v` (if sh has it) or running `ls` and `wificonf --help`/an error exit; use what sh supports.
   - `ls /sys/ls` fails (no compatibility path).
   - system() still works (an existing check covers it: confirm it still passes).
7. **Docs and notes in the same commit**: `programs/README` (it is /sys/README: describe the new layout and the PATH); the `doc/` pages that name /sys paths (grep); the Code maps in `.claude/modules/` that name `programs/<prog>/` paths (grep `programs/` in `.claude/modules/`); `CLAUDE.md` Status line ("The programs built into `/sys` live in `programs/`": add sh/ and wm/); and STATUS.md Notes (`/sys/tests` is unchanged). Do not edit plan files that still mention old paths; add a one-line note to STATUS.md that they predate 1.7.
8. Move 1.7 to Part 2 of TASKS.md and delete this plan file.

## Tests / verification
- `make` (in `kernel/`) builds the firmware; then `make test` passes.
- Build-check sanity: temporarily create `programs/wm/sh/x.c` and confirm the duplicate-name error fires. Remove it before committing.
- Flash, then run the full board battery `make board-test`. Results should match the last runs (known flakes are listed in STATUS.md).
- By hand: boot to the WM, open Terminal from the Start menu, open Configure... from the Wi-Fi drop-down; in sh run `vi`, `lua`, `ls /sys/sh | wc -l`.

## Open
- None. A user's own `/sd/etc/start.menu` entries with old paths break by design (DECISIONS entry).
