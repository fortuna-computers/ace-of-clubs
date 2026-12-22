# Plan 18.8.5: CP/M console shows bytes 0x80-0xFF as code page 437

## Goal
Sargon Chess (`SARGON.COM` on D:) draws its pieces with IBM PC block characters (bytes 0xDB █,
0xDC ▄, 0xDF ▀, 0xDD ▌, 0xDE ▐, 0xC5 ┼ in its `$`-terminated strings, around offset 9800 of the
file). RunCPM masks bit 7 of every console byte (`mask8bit = 0x7f`, `runcpm/console.h:6`, applied
in `_putcon`, `console.h:13-22`), so the pieces show as `[`, `\`, `_`, `]`, `^`, `E`. Make `cpm`
pass all 8 bits and show 0x80-0xFF as their CP437 characters, encoded as UTF-8 for the terminal.

## Decisions
cpm.md `## Decisions`, "Console bytes 0x80-0xFF are code page 437 (18.8.5)". What the code needs:
- In `programs/sh/cpm/cpm.c`, before `return runcpm_main(argc, argv);` (`cpm.c:94`), set
  `mask8bit = 0xff;` (the global comes from `runcpm/console.h`, included through `main.c`). No
  change to vendored files. BDOS 230 (`F_SETMASK`, `runcpm/cpm.h:2628`) can still set 0x7f.
- In `programs/sh/cpm/abstraction_ace.h`, `_putch` (`:724`): bytes below 0x80 as today; 0x80-0xFF
  are looked up in a `static const uint16_t cp437_high[128]` (Unicode code points of CP437
  0x80-0xFF, the standard table: 0x80 = U+00C7 ... 0xFF = U+00A0) and written as 2 or 3 UTF-8
  bytes. Keep the newline flush.
- Only output changes; keyboard input is untouched.

## Steps
1. Table and `_putch` change in `abstraction_ace.h`; `mask8bit` in `cpm.c`. Build, flash.
2. Board check by hand first (`kernel/tools/kshell-drive.sh` or `term` + `kernel/tools/screenshot.py -w`):
   `D:`, `SARGON`, start a game (answer `Y`, then the questions that follow) and look at the board.
   Escape sequences it uses (ESC 7/8, `ESC[?25l/h`, colors 41/43/45/30/37, bold, dim) are libvterm's;
   report anything that still draws wrong.
3. WordStar check: on E:, open a file in `WS` (C:), type a few words and a paragraph, look at the
   screen (screenshot). If stray symbols show where letters used to be, **stop and report to Andre**
   (do not add a workaround).
4. Tests in `test/board/test_cpm.py`:
   - `test_high_bytes_are_cp437`: MBASIC, `PRINT CHR$(219);CHR$(196)` shows `█─`. If MBASIC masks
     bit 7 itself (output shows `[D`), use instead a file with bytes 0xDB 0xC4 put on E: by the
     test's `prepare` and `TYPE` it.
   - Extend Sargon's test (or a new one) to start a game far enough that the board is drawn and
     assert `█` is in the output; leave with Ctrl-] (the `guarded`/`leave` helpers).
   Run `BOARD_TEST_ARGS="test_cpm.py" make board-test` (after `make flash`).
5. Docs: `doc/user/apps/shell/cpm.md`: one line that bytes 128-255 show as the IBM PC character set
   (code page 437), and that BDOS 230 with 0x7F gives back 7-bit output. `.claude/COVERAGE.md`
   CP/M games hand check: "Sargon's pieces are block graphics"; add the new tests to its
   `test_cpm.py` entry. Code map line for `abstraction_ace.h` in `modules/apps/cpm.md`: add "CP437
   output".
6. Commit (delete this plan, move the 18.8.5 row to `TASKS_DONE.md`).

## Open
- Typed non-ASCII keys (`ã`) still reach CP/M as UTF-8 bytes, not one CP437 byte.
- Programs that set bit 7 for their own use now show CP437 symbols; step 3 checks WordStar only.
