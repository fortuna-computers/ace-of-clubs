# CP/M emulator (`cpm`)

Task 14.26. A Z80 running CP/M 2.2 in the terminal: the text program `/sys/sh/cpm`, on
RunCPM (vendored), with drive A: read-only in the ROM disk and B: on the SD card.
Behavior: `doc/user/apps/shell/cpm.md` (written by 14.26b).

## Code map

- `programs/sh/cpm/cpm.c`: the program. Includes `runcpm/main.c` with `main` renamed
  `runcpm_main`, fills the drive table (`cpm_drive_root`, `cpm_ro_drives`): A:-D: from `/sys/cpm`,
  E: created on the SD card (the old B: renamed to it), F:-P: where the folder exists; sets the
  start drive (`currentDrive`); `-m MHZ` (RunCPM's `cpuDelayInstructions`); runs.
- `programs/sh/cpm/abstraction_ace.h`: RunCPM's host layer, from `abstraction_posix.h`:
  `_hostpath` (drive letter -> folder), files, directory search (`_findlist`: opendir, sorted),
  raw console, arrow and editing keys to WordStar's (`_key_map`), Ctrl-] to leave, `_kbhit` rate limit (10 ms), `RW` for the FCB's drive, CP437 output and bare LF as `ESC D` (`_putch`, 18.8.5).
- `programs/sh/cpm/runcpm/`: vendored RunCPM 6.9 (see its `README.ace`: the hooks, among them the
  A:-D: command search in `ccp.h` and `_ace_open` in `disk.h`).
- `programs/sh/cpm/disk/<A-D>/0/`: the ROM drives' files (14.26a, 18.8.1), packed by `rom.cmake`. `test/board/test_cpm.py`; its drive A: is
  `/sd/tests/cpmA` (`CPM_A`, rom.cmake adds MBASIC.COM and EXIT.COM to `tests.tgz`).
- Build: `program_cflags_cpm` (`-w -O2 -DCCP_INTERNAL`) and `program_stack_size_cpm` in `kernel/main/rom.cmake`.

## Decisions

- **2026-12-19, CP/M emulator (14.26).** Andre's choices:
  - **Core: RunCPM** (MIT), vendored in `programs/sh/cpm/runcpm/`, upstream files
    unchanged where possible; our host layer (console, files, drive mapping) is a separate
    file in `programs/sh/cpm/`. Why: plain C, already runs on ESP32 boards, and it maps a
    drive to a host folder (`A/0/` = drive A:, user 0) rather than a disk image, so a ROM
    folder and an SD folder fit it directly. Writing our own Z80 + BDOS would be several L tasks.
  - **Two drives.** A: = `/sys/cpm/A/` (the ROM disk, read-only: a write gives CP/M's
    R/O error, never a crash), B: = `/sd/cpm/B/` (created on first run). C:-P: unused. No
    SD card: `cpm` starts with A: only and says so. Why: works without an SD card, and A:
    cannot be damaged; saves and temp files go to B:. Rejected: seeding A: onto the SD on
    first run (needs the SD, two copies, a reset command); same flash cost either way.
  - **Contents of A:** the CP/M 2.2 tools (PIP, STAT, ED, ASM, LOAD, DDT, DUMP, SUBMIT,
    XSUB; RunCPM's internal CCP, so no CCP file) and ten apps: Zork I-III, Hitchhiker's
    Guide, WordStar 4, MBASIC 5.21, Turbo Pascal 3, dBase II, SuperCalc 2, M80/L80,
    Hi-Tech C, Colossal Cave. Committed to the repo under `programs/sh/cpm/disk/A/0/`, all
    ten, including the abandonware ones (Andre accepted the takedown risk; keeping them in
    one folder makes removal easy). Apps that need a terminal installed are committed
    already set up for VT100/ANSI (works in `term` and on the UART).
  - **Measure first.** 14.26a collects the files and reports plain and deflated sizes per
    app, then stops for Andre's OK before anything goes into `/sys`. Estimate when
    planned: ~1.2 MB plain, ~0.8 MB deflated, against ~2.1 MB free in `/sys` (more after 16.58). Measured: 1.29 MB plain, 0.69 MB deflated; Andre OK'd it
    (2026-12-19).
  - **Compressed.** Every file on A: is marked `COMPRESS` (16.61's mechanism), so 14.26c
    comes after 16.61; if 16.61 is not done then, A: goes in plain.
  - **Leaving:** RunCPM's `EXIT.COM` on A:. Start menu: `[Emulators]` (gui.md, "Start menu
    `[Emulators]`"), CP/M opened in `term`.

- **2026-12-19, as built (14.26b).** Keys: raw mode with ISIG off, so ^C is CP/M's (MBASIC
  and the CCP use it); Ctrl-] (0x1d) leaves at once, seen when the program looks at the
  keyboard. Why: a hung CP/M program must be stoppable, and the SDK has no signal handlers
  to restore the terminal on a kill. `_kbhit` polls at most every 10 ms: one `poll()` per
  MBASIC statement made `FOR` loops twice as slow (30000 iterations: 6.6 s, now 3 s, about a 4 MHz Z80).
  Read-only A: is a bitmask in our layer (`cpm_ro_drives`), not `roVector`: BDOS 13 clears
  `roVector`, and upstream tests the current drive, so `SAVE "B:X"` from A: would give R/O.
- **2026-12-20, Drives by kind and new software (18.8).** (Andre, planning interview.) Supersedes the
  "Two drives" bullet above. ROM, read-only: A: CP/M tools (and EXIT), B: languages, C: applications,
  D: games. SD, writable: E: (`/sd/cpm/E`, created on first run) is the start drive and the place for
  saves; any other `/sd/cpm/F` to `/sd/cpm/P` folder that exists is a writable drive too (Andre: "add
  drives from the SD card"). An old `/sd/cpm/B` is renamed to `E` on first run when `E` is missing,
  with a message. Nothing on today's A: is removed; added: Ladder, Catchum, Sargon Chess, VDE (or
  ZDE), NSWEEP, F83 Forth and ZCPR3, regardless of license (Andre: abandonware); sources in the
  plan. ZCPR3 is a RunCPM build option (`CCP_ZCPR3`, `runcpm/globals.h:57`) replacing the internal
  CCP: it gets a smoke step and is dropped (and reported) if it does not run.
- **2026-12-20, Keep the internal CCP (18.8.2b).** (Andre, after the smoke run, `.claude/queue-logs/32.stop`.)
  ZCPR3 (`CCP_ZCPR3`, RunCPM's bare `CCP-ZCP3.60K`) boots and runs `dir`, MBASIC and `exit`, but finds
  commands only on the current drive, has no `PATH` (RunCPM ships no Z3 environment or tools) and
  loses the 18.8.1 command search (A:-D:) and the E: start. Its only gain is the `A0>` prompt.
- **2026-12-20, CP/M software unpacking (18.8.2a).** (Andre.) Crunched `.lbr` members are decoded by a
  short Python script DEVELOP writes in its scratchpad and does not commit (a one-time job: the
  unpacked `.COM` files are what is committed); `.arc`/`.ark` by `nomarch` (Debian package, installed
  by Andre). VDE is set up for VT100 with its own `VINST` under our `cpm` on the board.
- **2026-12-21, README on drive A: (18.8.4).** (Andre.) `A:README.TXT` (CRLF, Ctrl-Z, at most 64 columns, about one screen): what is on each drive, E: as your writable drive, how to change drive and leave, and a pointer to Help's `cpm` page, which stays the reference. No start banner change. 18.8.2a adds its programs to it. Plan: `cpm-readme.md`.
- **2026-12-21, CP/M software on the ROM drives (18.8.2a).** (Andre.) Added NSWEEP 2.07, F83 Forth 2.1.0 (with its source and example blocks), Ladder, CatChum and Sargon Chess (z80playground port, renamed `SARGON.COM`); credits in `disk/SOURCES.md`. VDE is split off to 18.8.2c: every VDE 2.66 copy is CRUNCH 2 or crLZH, and a scratchpad LZW decoder went wrong on large members (CRUNCH 2 apparently reassigns table entries). Files keep the archives' names (`NSWEEP.COM`, not `NSWP207.COM`); F83 leaves out `EXPAND80.BLK` and its docs, NSWEEP its `.HLP` and `S.DOC`. Quit keys: NSWEEP `X`, F83 `BYE`, Ladder `E` on its menu, Sargon `N` to both questions (sent as bare keys: an Enter answers the second), CatChum has none (Ctrl-]).
- **2026-12-22, Arrow and editing keys (devplan).** (Andre.) The host layer turns the arrows,
  Insert, Del, Home, End and Ctrl+Left/Right/Home/End into WordStar's control keys, always (no
  option). Why: CP/M programs know no ANSI sequences, and the WordStar diamond is the common
  convention. PgUp/PgDn stay untranslated (PgDn would be `^C`, CP/M's break). A lone Esc is told
  from a sequence by a 50 ms wait. A program that reads ANSI arrows itself no longer gets them.

- **2026-12-22, Console bytes 0x80-0xFF are code page 437 (18.8.5).** (Andre.) `cpm` passes all 8
  bits (`mask8bit = 0xff`; RunCPM's default 0x7f is the old 7-bit CP/M console) and shows bytes
  0x80-0xFF as their CP437 characters, encoded as UTF-8, for every program. Why: Sargon and other
  PC-era ports draw with CP437 block graphics, which turned into `[`, `]`, `^`. Rejected: a `-8`
  option (easy to forget), patching `SARGON.COM` to 7-bit pieces. BDOS 230 still sets 7-bit output.

- **2026-12-22, CP/M speed limit (18.8.6).** (Andre, planning interview.) Games run too fast, so
  `cpm -m MHZ` limits the speed (RunCPM's own limiter) and the Start menu gets `CP/M (slow)`
  (`-m 4`) beside `CP/M`; CP/M stays in `term`. MHZ is a real Z80's clock: flat out measured
  about 30 MHz (planning assumed 4), so the slow entry went from 2 to 4 (Andre). A number rather than a slow flag, so a
  `/sd/etc/start.menu` line can pick another speed. Rejected (Andre's idea replaced them): a GUI
  app `/sys/wm/cpm` with menus, either driving `cpm` on a pty over a control pipe or with the
  emulator linked in: a new program and interface to change one number. Given up: changing speed
  while a game runs.

## Open

- A `cpm` killed from outside (`kill`) leaves the terminal raw (no handlers to restore it);
  sh's next line reads the raw state as "cooked". Ctrl-] is the way out; `EXIT` too.
- No SD card start is a hand check.
