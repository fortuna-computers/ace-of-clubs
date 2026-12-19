# Plan: CHIP-8 front end on the game library (14.27c)

## Goal

`chip8 [-m MODE] [-s IPF] [-q QUIRKS] [-t FRAMES] ROM` runs a ROM in a game window
(Ctrl+Enter full screen): the screen drawn by difference as rectangles, the keypad,
the buzzer, the emulator keys. Board test `chip8.t` and the user page. The picker
(no ROM) is 14.27d: here a missing ROM is a usage error. After 14.27b.

## Decisions

modules/apps/chip8.md "CHIP-8 emulator (14.27)". What the code needs beyond it:

- Files: `chip8.c` (options, `main`, the `game_run` callbacks; replaces 14.27b's
  stub), `chip8_screen.c/.h` (pure: the diff, no `game.h`), `chip8_keys.c/.h` (pure:
  HID → keypad bit table). Build: like `snake` in `kernel/main/rom.cmake`: `program_uses_chip8 game` once 16.58e is
  done, else `program_sources_chip8 ${ACE_GAME}`.
- `chip8_screen`: `void ch8s_diff(const uint8_t *cur, uint8_t *last, int w, int h, int
  scale, int ox, int oy, void (*rect)(int x, int y, int w, int h, uint8_t color, void *u),
  void *u)`: per row, each run of changed pixels that now have one color becomes one
  call (x/w in screen pixels: `ox + px * scale`, `w = run * scale`), then `last` is
  updated. A full redraw is `memset(last, 0xFF, ...)` first (EXPOSE, start, reset).
- Layout (game area 320x240): chip8 mode: 64x32 at x5 at (0, 30) (320x160);
  schip/xochip: the 128x64 store at x2 at (32, 46) (256x128). Border color 0 (black).
  Status line with font 4 (6x9) at y = 228: `NAME  MODE  IPF n` and `PAUSED` when paused,
  or the core's `error` in place of it when halted.
- Colors (card palette, `sdk/ace.pal`): plane bits 0 → 0 (black), 1 → 15 (white),
  2 → the nearest to Octo's #FF6600, 3 → the nearest to Octo's #662200. Chip8 and
  schip only ever use 0 and 1.
- Keys: the table of the decision entry (item 7) in `chip8_keys.c`; KEY_DOWN/KEY_UP
  update a 16-bit mask that `ch8_set_keys` receives before each frame. Esc quits here
  (14.27d makes it go back to the picker); F5 reset (reload the ROM, same options); F6
  halves and F7 doubles IPF (1 to 50000); F8 pauses (no steps, timers stop, buzzer
  off). `GAME_EV_QUIT` quits.
- Sound: when `st` goes from 0 to > 0, `game_sfx_play` a held square at 440 Hz
  (in xochip: the pitch rule of OPEN_QUESTIONS "CHIP-8 (14.27)", `game_sfx_set` when
  `pitch` or `pattern` changes); when it reaches 0, `game_sfx_stop`. Paused: stopped.
- Options: `-m chip8|schip|xochip`; `-s N` instructions per frame; `-q` a comma list
  of `+name`/`-name` over the mode's set (names `vfreset memory vblank clip shift
  jump`); `-t FRAMES`: no window, run that many frames with no keys and a fixed seed
  (1), print the screen as in 14.27b's snapshots, exit 0 (1 if halted with an error, the
  error on stderr). Errors: usage → exit 2; ROM unreadable or too big → `chip8: PATH:
  <strerror>` exit 1.
- `-v`: at exit, print to stderr the frames, the largest frame's rectangle count and
  bytes (11 per rectangle), for the hand check of the link budget.

## Steps

1. `chip8_screen.c/.h` and `chip8_keys.c/.h` with host tests
   (`programs/wm/chip8/test/test_chip8_screen.c`, `test/host.mk`): no change → no call;
   one pixel → one rect at the right place and scale; a run with mixed colors splits;
   a full clear after a full screen → one rect per row; the x5 chip8 layout samples the
   store's even pixels; the key table covers 16 distinct keys.
2. `chip8.c`: options, load (via 14.27b's `ch8_load`), the loop: `update` = set keys,
   `ch8_frame(ipf)`, sound; `draw` = `ch8s_diff` + status line; EXPOSE → full redraw.
   Halted: stop stepping, show the error, keep the window until Esc.
3. `-t` mode (no `game_open`, so it runs without the WM; used by the board test).
4. Board test `test/board/chip8.t` (style of `games.t`): usage → 2; a missing ROM → 1 with
   the message; `chip8 -t 200 /sys/chip8/tests/<ibm logo>` prints the IBM logo (expected
   lines in the file); corax+ and flags print all checks (compare with 14.27b's
   snapshots); with the WM (`% needs card`): `chip8 ROM &`, the window's title in
   `wm list`, kill, gone.
5. `doc/user/apps/gui/chip8.md`: what it is, options, keypad picture (a table), emulator
   keys, modes and quirks, the `-t` mode, limits (no saved SCHIP flags, XO-CHIP sound
   approximated). Link it from `doc/README.md`'s tree and the apps index page that lists
   GUI programs.
6. Code map in `modules/apps/chip8.md`: add the new files.
7. Hand checks in `.claude/COVERAGE.md` "Checks by hand": play a classic, a SUPER-CHIP and
   an XO-CHIP game in a window and full screen; the buzzer; `-v`'s largest frame on
   a scrolling game.

## Tests

Steps 1 and 4; `make test` and `BOARD_TEST_ARGS="chip8"`.

## Docs

`doc/user/apps/gui/chip8.md` (new), `doc/README.md` (tree).

## Open

- If a full-screen change makes a frame too slow (seen with `-v`), the scroll opcodes
  could use `game_scroll` plus a strip redraw; not before a measurement.
