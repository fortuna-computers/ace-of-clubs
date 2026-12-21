# Plan 18.8.4: a README on the CP/M emulator's drive A:

## Goal
A `README.TXT` on drive A: that a CP/M user reads with `TYPE A:README.TXT`: what each drive
holds, where your files go and how to leave.

## Decisions
cpm.md "README on drive A: (18.8.4)".

## Facts (checked)
- Drive A: is `programs/sh/cpm/disk/A/0/`. Every file in it is packed into `/sys/cpm/A/0/` by
  `kernel/main/rom.cmake:511-523`, which fails on names longer than `rom_name_max`.
  `README.TXT` is short enough.
- The drive table and how to leave are in `doc/user/apps/shell/cpm.md` ("Drives", "Programs",
  "Leaving"). The README states the same facts in CP/M terms. That doc page remains the
  reference.
- The `cpm` start drive is E: (A: without an SD card).

## Steps
1. Write `programs/sh/cpm/disk/A/0/README.TXT`: plain ASCII, CRLF line ends, at most 64
   columns, ending with a Ctrl-Z (0x1A) as CP/M text files do. Keep it under one 24-line screen
   if possible, at most two. Contents: one line on what this is (CP/M 2.2 on RunCPM, on the Ace
   of Clubs); one line per drive A: to E: (what is on it, read-only or writable, E: = your
   files on the SD card, F: to P: when their folders exist); how to change drive (`B:`); how to
   leave (`EXIT`, as `cpm.md` "Leaving" says); "More: Help > cpm, or `cpm.md`".
   Take the program lists from `cpm.md` "Programs", not from memory.
2. List it in `programs/sh/cpm/disk/SOURCES.md` (written for the Ace, no license issue).
3. Docs: `doc/user/apps/shell/cpm.md`, add a line in "Drives" or "Programs": `TYPE
   A:README.TXT` shows a short guide.
4. The 18.8.2a plan (`cpm-drives-software.md`) already has a step to add its programs to the
   README.

## Tests
- `test/board/test_cpm.py`: a test that runs `TYPE A:README.TXT` and expects its first line,
  plus the `E:` line (the same pattern as the other `test_*` there).
- `make` builds the ROM (the name check passes).
