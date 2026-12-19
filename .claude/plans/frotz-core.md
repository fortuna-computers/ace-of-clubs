# Plan: Frotz core vendored, `dfrotz` (14.28b)

## Goal

Vendor Frotz's core and build upstream's dumb (text) front end as `/sys/sh/dfrotz`,
then play a story and the compliance test on the board from the battery. After 14.28a.

## Decisions

modules/apps/frotz.md "Frotz (14.28)". Exact choices:
- Source: the latest Frotz release from gitlab.com/DavidGriffith/frotz (tag, not
  master). Vendored **unchanged**: `src/common/*` and `src/blorb/*` into
  `programs/lib/frotz/` (`common/`, `blorb/`), `src/dumb/*` into `programs/sh/dfrotz/dumb/`
  (or directly in `programs/sh/dfrotz/` if the build globs only that folder; see
  `rom.cmake:217`). Plus upstream's `COPYING` and a `README.ace` (version, URL, date,
  every `ACE PATCH`).
- Headers that upstream's Makefile generates (e.g. `defines.h`, `git_hash.h`; check the
  release's Makefile) are written by hand once, as our own files next to the core, with
  a comment saying what generated them upstream. Config defines go there too.
- `programs/lib/` is already skipped as a program (`rom.cmake:356`); the core reaches
  `dfrotz` through `program_sources_dfrotz` / `program_cflags_dfrotz` (pattern:
  `program_sources_player`, `rom.cmake:119-123`). No `-Werror` relaxation for our own
  files; upstream files may get warning flags turned off by name in
  `program_cflags_dfrotz` if they do not build clean (say which in the commit).
- Missing libc pieces (STATUS: the ABI lacks sscanf/strtok/atof/getopt): if the link
  fails on one, prefer a small `ACE PATCH` or a local helper in `programs/lib/frotz/`
  over adding to the ABI; if a real libc function is the clean fix, add it to the SDK
  (`sdk/symbols.txt`; approved in advance, frotz.md "Frotz (14.28)") and list it in
  the report.

## Steps

1. **Smoke (report, then go on):** vendor, write the generated headers, build `dfrotz`,
   flash, run `dfrotz /sys/zcode/<a .z5>` on the UART with `kshell-drive.sh`
   (`look`, `inventory`, `quit`, `y`). Report (`.claude/QUEUE_REPORT.md`, or to Andre when
   interactive): it works or what failed, and
   the sizes: `dfrotz` stripped, the core's share (`size` on the objects), the stack and
   heap it needed (`memwatch` or `ps`). From the core's share, recommend: a private
   shared library (`ace_library`, `doc/developer/shared-libraries.md`; only if the core
   is >~80 KB) or a copy in each of the two programs. The rule is approved in advance:
   apply it and record the choice in frotz.md's decision entry. Stop only if the smoke
   fails (it does not run, or it cannot fit).
2. If the program stack is too small (crashes in the interpreter loop), set
   `program_stack_size_dfrotz` (pattern `rom.cmake:36`) to the measured need + margin.
3. Board test `test/board/dfrotz.t` (format: `test/board/README.md`): copy
   `test/board/zcode/czech.z5` to the board in the test's setup the way other `.t` files
   ship fixtures (grep for an existing fixture upload, e.g. `images.t`), run it under
   `dfrotz` and check its summary line reports 0 failures (or the known number, with
   the failing ones named in the commit); play the shipped Adventure (or another `.z5`):
   `look` shows the first room's name; `save` to `/tmp/t.qzl`, `restore` it back;
   a missing file → dfrotz's error and non-zero exit; a v6 story is not needed.
4. Module file: Code map for `programs/lib/frotz/` (one line per folder plus the
   hand-written headers) and `programs/sh/dfrotz/`.
5. Docs: `doc/user/apps/shell/dfrotz.md` (what it is, options upstream's usage prints,
   saves, where the stories are, the license line), linked from `doc/README.md` and the
   shell apps index. COVERAGE: `dfrotz.t`.

## Tests

`dfrotz.t` (step 3). No host tests: the core is upstream's.

## Docs

`doc/user/apps/shell/dfrotz.md`, `doc/README.md`, the shell apps index.

## Open

Shared library or two copies: decided at step 1.
