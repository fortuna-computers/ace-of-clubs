# Plan: test programs as a compressed archive (16.59)

## Goal
`/sys/tests` (75 files, 2.57 MB, 20% of `/sys`) leaves the ROM disk as plain files.
The ROM holds one compressed `/sys/tests.tgz` (~1.57 MB measured with zlib -9 per
file; a tar.gz is about the same), and the board runner unpacks it to `/sd/tests`.
The samples the docs send users to move, uncompressed, to `/sys/demos/`.
Net saving now ~0.5 MB (`uidemo` stays plain, 503 KB); ~1 MB once 16.58c makes
`uidemo` small. One commit: the build and the runner must change together.

## Decisions
DECISIONS "Test programs as an archive (16.59)". What the code needs beyond it:
- Archive name in ROM: `tests.tgz` (top level of `/sys`). Paths inside: `tests/...`
  (so `tar -xzf /sys/tests.tgz -C /sd` gives `/sd/tests/...`).
- Deterministic: entries sorted by name, `mtime=0`, `uid=gid=0`, `uname=gname=""`,
  mode 0644 files / 0755 dirs, ustar format, gzip level 9 with gzip header mtime 0
  (`gzip.GzipFile(..., mtime=0)`). Same inputs -> same bytes; the runner's `cmp`
  relies on it.
- Demos (`/sys/demos/`, sources `programs/demos/`, moved with `git mv` from
  `programs/tests/`): `uidemo/` (program), `uidemo.lua`, `catch/`, `catchtl/`,
  `html/`, `tone.wav`. The archive gets everything else now in `programs/tests/`
  (plus the built `dlmod.so`, `dlmodmissing.so`).
- `/sys/lib/libdltest*.so.1` stay in ROM (rom_library, untouched).
- Runner: `/sd/tests` and `/sd/tests.tgz`; unpack once per run, after the first
  boot, before files and before `--cmd`.

## Before you start
- 16.58a must be committed first (it is editing `rom.cmake`'s tests section:
  `rom_library(... tests/libdltest)`, the `dlmod`/`dlmodmissing` loop, `rom_skip`).
  Re-read `kernel/main/rom.cmake` lines ~275-370 as they stand then.
- Record the ROM size before (`ls -l` of `rom.bin`, and `du -sb` of the tests
  entries from `rom.manifest`) for the commit message.

## Steps
1. **Move the demos.** `git mv` `programs/tests/{uidemo,uidemo.lua,catch,catchtl,html,tone.wav}`
   to `programs/demos/`. In `rom.cmake`: `rom_subdirs` gets `demos demos/html
   demos/catch demos/catchtl` and loses `tests/html tests/catch tests/catchtl`.
   Check for program-specific variables keyed on the path (e.g. `program_uses_*`,
   `program_cflags_*`, anything matching `tests/uidemo`) and update them.
2. **Build the tests, don't put them on the disk.** The tests folder must still be
   built (each program through `rom_program`, `dlmod.so`/`dlmodmissing.so`, the
   symbol checks via the `programs` list), but its entries go to a second list
   (`tests_manifest_text`, same `name<TAB>path` format, names `tests/...`) instead
   of `rom_add`. Simplest: keep `tests` and `tests/gamequit` etc. in the walk, and
   in the loop route entries whose prefix starts with `tests` to the tests list
   (directories of the disk too: the tar needs no directory entries from the
   manifest; the script adds them). Keep the `rom_skip` entries for the dl
   library sources.
3. **`kernel/tools/mktests.py MANIFEST OUT.tgz`** (new, ~40 lines, stdlib only):
   read the manifest, add each file under its name with the fixed metadata above,
   add parent directories, write to a temp name and rename only if the bytes
   differ (as `mkrom.py` does for `rom.bin`, so `rom.bin` is not rebuilt for
   nothing). In `rom.cmake`: `file(CONFIGURE)` the tests manifest, an
   `add_custom_command` producing `${CMAKE_CURRENT_BINARY_DIR}/tests.tgz` (DEPENDS
   the manifest, the tests' inputs and the script), and `rom_add("tests.tgz" ...)`
   so `mkrom.py` packs it like any file (rom_inputs must include it so the rom
   rule depends on it). Update the comment at the top of `rom.cmake` (line 6
   names `tests` as the example subdir).
4. **Runner** (`test/board/run.py`): `Board.sync_tests()`:
   `cmp -s /sys/tests.tgz /sd/tests.tgz; echo $?`; if not 0:
   `rm -r /sd/tests; tar -xzf /sys/tests.tgz -C /sd && cp /sys/tests.tgz /sd/tests.tgz; echo $?`
   (timeout ~120 s; first measure the real time and note it). A non-zero status ->
   `TestFailure("can't unpack /sys/tests.tgz to /sd (is the SD card in?): ...")`
   and the run stops (main exits non-zero). Call it in `run_battery` after
   `apply_gpu_clock()`, before the `--cmd` branch. Print one line when it unpacks
   ("unpacking /sys/tests.tgz to /sd/tests"). `setup()`'s `/sys/tests/winsize`
   becomes `/sd/tests/winsize` (setup runs after sync_tests: check the order for
   the first file). Check that `cmp -s` exists in sbase (else `cmp ... >/dev/null`).
5. **Test files**: `/sys/tests/` -> `/sd/tests/` in `test/board/*.t`, `*.py`,
   `kernel/tools/link-clock-sweep.sh`; then the demo paths to `/sys/demos/`
   (`audio.t:74` tone.wav, `mdview.t` html pages, `ui.t`/`gamelua.t`/`games.t`/
   whatever greps for `uidemo|catch|html/|tone.wav`). Watch `.t` comments that
   say "made on the PC" etc.: paths only. Leave host unit tests
   (`programs/wm/wm/test/test_wm_start.c`, `sdk/ui/test/test_ui_term.c`) alone:
   the strings there are only data.
6. **`boot.t`**: lines ~22-32 check `/sys/tests`'s count, `ls /sys/tests/hello`,
   and `/sys`'s top-level names: replace `tests` by `tests.tgz` and `demos` in the
   grep list, update the counts; add `tar -tzf /sys/tests.tgz | grep -x tests/hello`
   and `ls /sys/demos/uidemo`.
7. **A test of the unpack step itself**: in `boot.t` (or a new small `tests.t`):
   `cmp /sys/tests.tgz /sd/tests.tgz; echo $?` -> `0` and `ls /sd/tests/hello`
   (proves the runner's step ran and the copy matches).
8. **Docs** (in the same commit):
   - `doc/internals/filesystems.md`: the ROM disk layout (`demos/`, `tests.tgz`).
   - `programs/README` (line 19 describes `/sys/tests`).
   - `test/board/README.md`: where the test programs come from, the unpack step,
     that `/sd/tests` is the runner's and is replaced when the firmware changes.
   - `doc/developer/gui/widgets.md:31`, `doc/developer/lua/tutorial.md:171`,
     `doc/game/lua.md:196`, `doc/user/apps/gui/game.md:26`,
     `doc/user/apps/gui/mdview.md:5,35`, `doc/user/configuration.md:116`,
     `doc/user/apps/shell/play.md:53`: -> `/sys/demos/...`. Note `tutorial.md:171`
     also names `luasocket.lua` and `gamelua.lua`, which go to the archive.
   - `doc/developer/lua/lua-socket.md:48`, `lua-ssl.md:50`, `lua-posix.md:313`,
     `doc/developer/image.md:130`, `doc/internals/graphics-card.md:52`,
     `doc/credits.md:70`, `sdk/mp3/README.ace:8`: -> `/sd/tests/...`, with a
     pointer to unpacking (`tar -xzf /sys/tests.tgz -C /sd`) once, e.g. in
     `filesystems.md` and linked from there.
   - `grep -rn "sys/tests" doc programs sdk kernel test .claude/COVERAGE.md` must
     only find intended hits afterwards.
9. **`.claude/COVERAGE.md`**: entries naming `/sys/tests` paths; the new unpack check.
10. Measure ROM after; commit message: before/after `rom.bin`-used size, the tests
    archive size, the unpack time on the board.

## Tests
- Host: `make` twice in a row: the second must not rebuild `tests.tgz` nor `rom.bin`
  (determinism + write-if-changed). `python3 kernel/tools/mktests.py` on the same
  manifest twice -> identical bytes (`cmp`).
- Host: `tar -tzf build/.../tests.tgz` lists `tests/hello`, `tests/dltest`,
  `tests/dlmod.so`, `tests/gamequit/...`, no `uidemo`, `catch`, `html`.
- Board: full battery (`make board-test`): the first run unpacks (one line, time
  noted), a second run skips it; `boot.t` and the new unpack checks pass; every
  file that used `/sys/tests` passes as before (compare with `FAILURE.md`'s known
  failures). `--cmd "/sd/tests/gputest speed"` works.
- Board, corner cases: `/sd/tests` holding a stale or partial tree (e.g. delete
  `/sd/tests.tgz` by hand) -> the next run unpacks again; no SD card -> the run
  stops with the "can't unpack" message, not 50 confusing failures.
- Board, by hand: `uidemo` from `/sys/demos` and `game /sys/demos/catch` start.

## Open
- The `rm -r` stops at 13 levels (STATUS "Seen, not fixed"); `/sd/tests` is 2 deep,
  fine.
- Unpack time on the board is unmeasured (estimate: a few seconds to ~30 s through
  FatFs); if it is long, it still happens only once per new firmware.
