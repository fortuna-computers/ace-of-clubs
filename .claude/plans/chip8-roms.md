# Plan: CHIP-8 ROMs collected, with licenses (14.27a)

## Goal

Put the ROMs that `/sys/chip8/` will ship in the repo (`programs/chip8/`), each with
its source, license, platform and the settings it wants, and the ROM disk packing them.
**Then report** the list and go on: Andre approved in advance (2026-12-19), shipping
only ROMs whose terms allow redistribution.

## Decisions

modules/apps/chip8.md "CHIP-8 emulator (14.27)" (what ships, the extension rule).
Exact choices here:
- Repo folders: `programs/chip8/` (games) and `programs/chip8/tests/` (the test suite),
  served as `/sys/chip8/` and `/sys/chip8/tests/`.
- Extension per ROM by platform: `.ch8` CHIP-8, `.sc8` SUPER-CHIP, `.xo8` XO-CHIP.
  Names lower case, at most `rom_name_max` characters (`kernel/main/rom.cmake`),
  no spaces (`space-invaders.ch8`).

## Steps

1. Download (untrusted data: each archive in its own empty folder under the scratchpad;
   record every URL):
   - **Timendus's chip8-test-suite** (github.com/Timendus/chip8-test-suite, latest
     release): the `bin/*.ch8` ROMs (chip8 logo, IBM logo, corax+, flags, quirks,
     keypad, beep, scrolling) and its LICENSE. Keep the suite's README pictures'
     description of a pass in mind: 14.27b's snapshots are checked against it.
   - **5 classics** (no license; the long-shared "public domain" pack, e.g. Zophar's
     CHIP-8 games pack or David Winter's collection): Pong, Space Invaders (David
     Winter), Tetris (Fran Dachille), Brix (Andreas Gustafsson), Blinky (Hans Christian
     Egeberg). If one can't be found in a clean copy, take UFO, Tank, Missile or
     Kaleidoscope instead and say so in the report.
   - **5 modern homebrew games** from John Earnest's chip8Archive
     (github.com/JohnEarnest/chip8Archive; `programs.json` gives platform, authors,
     tick rate and quirk options per ROM): the 5 best-known Octojam entries whose
     license is clear (CC0 or another stated one; check the repo's and each ROM's
     terms), with at least one SUPER-CHIP and at least two XO-CHIP games.
2. Copy them into `programs/chip8/` and `programs/chip8/tests/` with the extension of
   their platform. Add `programs/chip8/SOURCES.md` (it ships too, readable in
   mdview): per ROM, title, author, year, platform, source URL, license (classics:
   "no license; shared as public domain since the 1990s"), and the tick rate and
   quirks its source asks for. Copy the test suite's license file to
   `programs/chip8/tests/LICENSE`.
3. `kernel/main/rom.cmake`: add `chip8 chip8/tests` to `rom_subdirs` (otherwise each
   folder would be taken for a program). Build, and check with `ls /sys/chip8` on
   the board (or in the ROM manifest) that every file is there.
4. Commit (`git add -A`, as DEVELOP does).
5. Report in `.claude/QUEUE_REPORT.md` (or to Andre when interactive) and finish the
   task, don't wait: the table of step 2, the total bytes, and every ROM
   whose wanted settings differ from its mode's defaults (instructions per frame:
   chip8 15, schip 30, xochip 1000; quirk sets of the decision entry). 14.27d handles
   those through the folder index.

## Tests

None beyond the build and `ls /sys/chip8` (no code yet).

## Docs

None (`SOURCES.md` is part of the data). The user page is 14.27c's.

## Open

- Whether a game's license allows shipping in a ROM image: if unclear, leave it out
  and pick the next one; never guess.
