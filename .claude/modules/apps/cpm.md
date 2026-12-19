# CP/M emulator (`cpm`)

Task 14.26. A Z80 running CP/M 2.2 in the terminal: the text program `/sys/sh/cpm`, on
RunCPM (vendored), with drive A: read-only in the ROM disk and B: on the SD card.
Behavior: `doc/user/apps/shell/cpm.md` (written by 14.26b).

## Code map

Created by 14.26b; 14.26a and 14.26c add their files.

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

## Open

None yet.
