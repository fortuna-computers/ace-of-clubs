# Plan: the `cpm` program on RunCPM (14.26b)

## Goal

`/sys/sh/cpm` runs CP/M 2.2 (RunCPM) in the terminal, with drive B: on the SD card
(`/sd/cpm/B/0/`). Drive A: in the ROM disk is 14.26c; for testing here A: may point at
an SD folder (see step 3).

## Decisions

modules/apps/cpm.md "CP/M emulator (14.26)". What the code needs beyond it:

- Source layout: `programs/sh/cpm/runcpm/` = RunCPM's latest release, upstream files
  unchanged (plus its `LICENSE`, and our `README.ace`: version, source URL, what we
  changed, memory). Our files in `programs/sh/cpm/`: `abstraction_ace.h` (RunCPM's
  host layer, modeled on its `abstraction_posix.h`) and whatever `main` glue it needs.
  If an upstream file must change, keep the change small and list it in `README.ace`.
- Drive mapping: a table drive letter -> host folder (`A` -> `/sys/cpm/A`, `B` ->
  `/sd/cpm/B`), in our layer, not hard-coded across RunCPM. Upstream builds paths
  relative to the current directory (`A/0/NAME.COM`); map in the layer's file calls.
- Read-only A: mark A: in RunCPM's read-only vector at start so a write gives CP/M's
  `R/O` BDOS error. Check in the source how RunCPM reports it; it must not reach a host
  `EROFS` crash or a silent loss.
- Console: raw mode with `tcsetattr` (restored on exit and on Ctrl-C/kill), polling
  input without blocking the emulation loop (`poll` with timeout 0, or `O_NONBLOCK`);
  output straight to stdout (VT100/ANSI passes through to `term` or the UART).
- Host calls: the SDK has `opendir`/`readdir`/`fnmatch` (`sdk/symbols.txt`) but check
  for `glob`: upstream's POSIX layer uses it for directory search; if it is missing,
  implement CP/M search-first/next with `opendir` + `fnmatch` in our layer.
- No SD: if `/sd` isn't mounted, print `cpm: no SD card, drive B: unavailable` and run
  with A: only; B: then gives CP/M's "select" error.
- Build: a text program like the others in `programs/sh/` (`rom.cmake`'s loop, ~line
  401). Upstream warns under `-Wall -Wextra`: build it with `-w` like libvterm's users.

## Steps

1. Smoke test first: vendor RunCPM, write the minimal layer (console and files on
   `/sd/cpm`), build, run on the board with `MBASIC.COM` (from 14.26a's
   `programs/sh/cpm/disk/`) in `/sd/cpm/A/0/`, put there without Andre: over the serial
   line read the board's IP, note `remote.password`, `config set remote.password` to a
   temporary one and start `httpd` (as `test/board/httpd.t:13-16`), then from the PC
   `ACE_HOST=<ip> ACE_PASSWORD=<pw> kernel/tools/ace-upload.sh <files> /sd/cpm/A/0/`
   (`doc/user/apps/shell/httpd.md`), then stop `httpd` and restore the password (unset
   it if it was unset). No Wi-Fi or a failed upload: stop and report. If the CCP prompt doesn't appear or the core misbehaves,
   stop and report to Andre.
2. Drive table, B: creation on first run (`mkdir -p /sd/cpm/B/0`), no-SD path, raw
   mode restore, read-only A:.
3. For this task only, a hidden option or environment variable for the A: folder
   (e.g. `CPM_A=/sd/cpm/A`) so the board test can run before 14.26c. Remove it in
   14.26c if nothing else needs it (note it in this commit message).
4. Module file: fill `.claude/modules/apps/cpm.md`'s Code map; add the module to
   `.claude/design.md`'s module index if not there.
5. `doc/user/apps/shell/cpm.md`: what it is, drives, leaving (`EXIT`), the R/O rule,
   the license of RunCPM; add it to `doc/README.md`'s tree. Mention RunCPM in
   `doc/developer/libs.md` (third-party code).

## Tests (`test/board/cpm.t`, new)

The test copies the files it needs to an SD folder and points A: there (step 3).
- `cpm` starts, prints the CCP prompt `A>`; `DIR` lists `MBASIC.COM`.
- MBASIC: `PRINT 2+3` prints 5; `SYSTEM` goes back to `A>`.
- `B:`, then `SAVE`-like write: in MBASIC `SAVE "B:T.BAS",A` then `DIR B:` shows
  `T.BAS`; on the host side `/sd/cpm/B/0/T.BAS` exists.
- Read-only: writing to A: (`SAVE "A:T.BAS",A` with A: marked R/O) gives the R/O
  error and `cpm` is still running.
- `EXIT` returns to sh, and the terminal is back in cooked mode (`echo ok` echoes).
- Ctrl-C at the sh level kills a running `cpm`; the terminal is restored.
- No SD case is a hand check (COVERAGE).

## Open

- Speed: RunCPM on an S3 should be well above a 4 MHz Z80; if it isn't, note it, no
  tuning in this task.
