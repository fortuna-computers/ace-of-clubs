# Plan: CHIP-8 picker and integration (14.27d)

## Goal

`chip8` with no ROM shows a list of the shipped games; per-ROM settings come from a
folder index; Start menu `[Emulators]` and Files open it. After 14.27c.

## Decisions

modules/apps/chip8.md "CHIP-8 emulator (14.27)". Beyond it:

- **Folder index** `chip8.txt` (provisional, OPEN_QUESTIONS "CHIP-8 (14.27)"): in a
  ROM's folder, one line per ROM: `FILE MODE IPF QUIRKS TITLE...` (QUIRKS `-` for the
  mode's set, else the `-q` syntax; `#` comments). `chip8 ROM` looks the file name up
  in the index of the ROM's folder, so a game started from Files or the picker gets the
  same settings; command-line `-m/-s/-q` still win. A bad line is logged
  (`chip8: chip8.txt:LINE: ...`) and skipped. Parser pure (`chip8_index.c/.h`).
- **Picker:** lists `/sys/chip8/` (titles from the index, else the file name; files with
  `.ch8 .sc8 .xo8` only, sorted by title), plus a last line "Tests..." that lists
  `/sys/chip8/tests/` the same way. Up/Down, Enter runs in the same window (no new
  process), Esc in a game goes back to the list, Esc in the list quits. Drawn with
  `game_text` font 0 (7x14), 15 rows visible, scrolled with the selection.
  `chip8 DIR` lists that folder instead (e.g. `/sd/chip8`).
- Start menu: `[Emulators]` after `[Games]` in `programs/etc/start.menu`, if 14.26c
  has not created it yet, with `CHIP-8 = /sys/wm/chip8` (gui.md "Start menu
  `[Emulators]`").
- Files: `open_util` gets `OPEN_CHIP8` → `/sys/wm/chip8` for `.ch8 .sc8 .xo8`
  (case-insensitive), before the hexedit/notepad fallback.

## Steps

1. `chip8_index.c/.h` + host test: good line; title with spaces; `-` quirks; bad mode,
   bad IPF, too few fields (logged, skipped); comment and blank lines; lookup by name.
2. Write `programs/chip8/chip8.txt` from 14.27a's `SOURCES.md` (every shipped ROM,
   with the settings its source asks for; titles), and `programs/chip8/tests/chip8.txt`.
3. Picker in `chip8.c` (or `chip8_pick.c` if `chip8.c` passes ~400 lines); EXPOSE redraws
   the list; switching between list and game does a full redraw.
4. Start menu entry; `open_util` table + its host test (`.ch8` → OPEN_CHIP8, `.CH8` too).
5. `chip8.t`: `chip8 -t 200 /sys/chip8/tests/<ibm>` still works; an index line with
   a bad mode is skipped with the message (a fixture folder written to `/tmp` or
   `/sd` by the test); with the WM, `chip8 &` opens a window titled "CHIP-8".
6. Docs: `doc/user/apps/gui/chip8.md` (picker, the index format, `chip8 DIR`), the Files
   page (what opens `.ch8`), the Start menu text where it lists sections. Code map.
7. COVERAGE "Checks by hand": play each of the 10 shipped games once from the picker;
   the Start menu entry; double-click a `.ch8` in Files.

## Tests

Steps 1, 4, 5 (`make test`, `BOARD_TEST_ARGS="chip8"`).

## Docs

`doc/user/apps/gui/chip8.md`, the Files page, the Start menu's page.

## Open

- None beyond OPEN_QUESTIONS "CHIP-8 (14.27)".
