# Plan: CHIP-8 key help and flicker (18.10.1, 18.10.2, 18.10.3)

Three tasks, each its own commit. Delete this file with the last.

Decision: `modules/apps/chip8.md` "Key help and flicker (18.10)".

## Facts (checked)

- `programs/wm/chip8/`: `chip8.c` (the game loop on the game library: `game_open(title, 0)`
  windowed at `:337`, `game_run` with `update`, `draw`, `event` at `:344-345`), `chip8_keys.c`
  (the keypad map), `chip8_pick.c` (the ROM list shown in the same window, `pick_draw`,
  `pick_expose`), `chip8_screen.c` (the 64x32 / 128x64 pixel buffer).
- `draw` (`chip8.c:233-260`) draws the picker while picking, else the screen; a full redraw
  clears with `game_clear(0)`; a status line is drawn at `STATUS_Y` (`:256-257`).
- The game library can double-buffer a window (WM_WINDOW_DOUBLE, `modules/apps/game.md`
  "Double-buffered windows (WM, 9.17f1)"); check whether `game_open` windows always ask for it
  (`sdk/game/game_backend_wm.c` or similar) or need a flag.

## 18.10.1 Key help

1. F1 pauses the game (the same pause as today's pause key) and draws an overlay over the
   game area: the CHIP-8 keypad (1 2 3 C / 4 5 6 D / 7 8 9 E / A 0 B F) as a 4x4 grid, each
   cell with the PC key it is on (from `chip8_keys.c`'s table, not a copy), plus the program's
   own keys (pause, reset, back to the list, speed). Any key closes it and resumes.
2. The status line shows `F1 keys` while a game runs.
3. Host test: the overlay's text rows come from the key table (a pure function).
4. Docs: `doc/user/apps/games/` or gui CHIP-8 page (F1).

## 18.10.2 A steadier display

1. Make sure the window is double-buffered (see Facts); if `game_open` lacks a flag, add one
   only if the library has no other way, and ask Andre first (it is an interface).
2. Draw once per frame (60 Hz, the library's pacing) only what changed: the CHIP-8 screen as a
   whole is small (64x32 cells scaled), so redraw it fully each frame into the back buffer.
3. Persistence: a pixel is shown lit if it is lit now or was lit in the previous frame
   (the usual cure for CHIP-8's erase-and-redraw flicker). Keep the previous frame in
   `chip8_screen.c`. A key or menu item to turn it off is not needed now.
4. Host test: the shown buffer is the OR of the last two frames; a pixel turned off shows for
   one more frame only.
5. Hand check (COVERAGE): Brix / Pong / Space Invaders look steady.

## 18.10.3 The game list keeps flickering behind a game

Report (Andre): while a game is open, "the games menu behind it keeps flickering"; Andre
(2026-12-20): it is the CHIP-8 ROM list, showing through or flashing over the running game
(the list and the game share one window).
1. Reproduce: open a ROM from the list and watch for the list's rows during play.
2. Likely causes to check: `draw` reaching `pick_draw` while a game runs (an `a.picking`
   path, `chip8.c:236-237,299-310`), `pick_expose` called on every frame, or another program
   repainting under a double-buffered window.
3. Fix by cause; add a host or board check if the cause is in pure code.
