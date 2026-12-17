# Plan 14.25c: the IDE's Play builds Teal on the RAM drive

## Goal
When a RAM drive is mounted at `/tmp` (14.25a), Play of a Teal project builds its
`.lua` files into `/tmp/ide<project root>/` and runs them from there, instead of the
project's `.compiled/`. Build to Lua is unchanged. Without a RAM drive, Play works
as today.

**Waits for 14.25a** (`.claude/plans/ramdisk.md`): `/tmp` must exist on the board.

## Decisions
Entry: `modules/apps/ide.md` "IDE: Play builds on the RAM drive (14.25c)". What the
code also needs:
- `IDE_RAM_BUILD "/tmp/ide"` in `ide_util.h`, next to `IDE_COMPILED`.
- New pure helper in `ide_util.[ch]`:
  `int ide_play_dir(const char *root, bool has_ram, char *out, size_t size);`
  writes `IDE_RAM_BUILD` + root (e.g. root `/sd/games/foo` -> `/tmp/ide/sd/games/foo`)
  when `has_ram` and it fits, else `IDE_COMPILED`. Returns 1 for the RAM folder, 0 for
  `.compiled`. The caller does the `stat("/tmp")` (S_ISDIR) and passes `has_ram`.
- `ide_compiled_source` gains the folder of the last Play:
  `int ide_compiled_source(const char *path, const char *build_dir, char *out, size_t size);`
  it matches `path` under `build_dir` (absolute, when not NULL) or under `.compiled/`
  (relative, `./` allowed, as now) and returns the `.tl` relative to the root.
- `app` (ide.h) keeps the folder of the last Play: `char play_dir[IDE_PATH_MAX];`
  (empty until the first Play). `open_location` (`ide_run.c:704`) passes it; drop the
  `p[0] != '/'` guard at `ide_run.c:718` so absolute paths are tried too.
- `tl_build.lua --out DIR` (default `.compiled`; any order with `--all`). Its
  "Wrote: " lines name `DIR/X.lua`. `mkdirs` must handle an absolute path (today it
  builds `a/b/` from `""`, `tl_build.lua:56`): start from `"/"` when the path starts
  with `/`, and create `DIR` itself with all its parents (`/tmp/ide/sd/games/foo`).
  `.gitignore` is still written into `DIR`.
- `LUA_PATH` for a Teal Play: `<dir>/?.lua;<dir>/?/init.lua;;` where `<dir>` is the play
  folder (`./.compiled` when relative, as now). `spawn_on_pty` (`ide_run.c:395`) takes it
  from `app.play_dir` instead of the constant.

## Steps
1. `tl_build.lua`: parse `--out DIR` and `--all`; `OUT` from it; absolute `mkdirs`;
   update the header comment. Extend `test/teal/build.sh` (below).
2. `ide_util.[ch]`: `IDE_RAM_BUILD`, `ide_play_dir`, the new `ide_compiled_source`;
   tests in `programs/wm/ide/test/test_ide.c` (update the calls at lines 516-524).
3. `ide_run.c`: in `ide_run_play`, for a Teal main: `stat("/tmp")`, `ide_play_dir`
   into `app.play_dir`, build argv `lua IDE_TL_BUILD --out <dir>`, run argv
   `lua <dir>/main.lua`; `spawn_on_pty`'s `LUA_PATH` from `app.play_dir`;
   `open_location` passes `app.play_dir`. Build to Lua (`ide_run_build`) unchanged.
   Clear `app.play_dir` when a project opens or closes.
4. Board test `test/board/tl.t`: after the 5.4k block (line ~120), one `--out` run:
   `lua /sys/lualib/tl_build.lua --out /tmp/tlb` in `bproj` prints the two
   `Wrote: /tmp/tlb/...` lines, `LUA_PATH='/tmp/tlb/?.lua;;' lua /tmp/tlb/main.lua`
   prints `twice	42`, then `rm -r /tmp/tlb`.
5. Docs (same commit): `doc/user/apps/gui/ide.md` Run paragraph (line ~116): with a
   RAM drive the build goes to `/tmp/ide/<project path>/`, rebuilt after a reboot;
   without one, `.compiled/`; Build to Lua always writes `.compiled/`. Mention the
   RAM drive page (14.25a's) by link. `modules/apps/ide.md` Code map line for
   `ide_run.c`/`ide_util.[ch]` (`ide_play_dir`, 14.25c). COVERAGE "Checks by hand":
   Play of a Teal project with and without the RAM drive (`ramdisk -d`), and F4 on a
   runtime error opening the `.tl`.
6. `TASKS.md`: move 14.25c to done; delete this plan file.

## Tests
- `test/teal/build.sh` (host): `--out "$tmp/abs/out"` (absolute, parents missing)
  writes `lib/util.lua` and `main.lua` there and a `.gitignore`, creates no
  `.compiled/`; a second run writes nothing (stale check in DIR); `--all --out D` and
  `--out D --all` both rebuild everything; the built `main.lua` runs with
  `LUA_PATH="D/?.lua;;"`.
- `test_ide.c`:
  - `ide_play_dir("/sd/p", true)` -> `/tmp/ide/sd/p`, 1; `has_ram` false -> `.compiled`, 0;
    a root that makes the result not fit `size` -> `.compiled`, 0; exactly fitting -> RAM.
  - `ide_compiled_source("/tmp/ide/sd/p/lib/x.lua", "/tmp/ide/sd/p")` -> `lib/x.tl`;
    `.compiled/main.lua` with a RAM dir given still -> `main.tl`; NULL dir and
    `.compiled/...` -> as today; `/tmp/ide/sd/pq/x.lua` with dir `/tmp/ide/sd/p` -> 0
    (prefix must end at a `/`); `/tmp/ide/sd/p/x.txt` -> 0; the old size cases.
- Board: `tl.t` step 4. The IDE's Play itself is a check by hand (the battery cannot
  press Play; see 16.44's note in `modules/apps/ide.md`).

## Open
- Nothing provisional.
