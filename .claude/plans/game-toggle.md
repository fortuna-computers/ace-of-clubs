# Plan: window / full-screen switch at run time (9.17e2)

## Goal

A running game moves between its window and full screen: `game_fullscreen(bool)`, Ctrl+Enter (on by default), `game_set_toggle(bool)`. Images and handles survive the switch; the game gets an EXPOSE and redraws. After 9.17e1.

## Decisions

Settled: `modules/apps/game.md`, DECISIONS "Game library (9.17)" (Ctrl+Enter) and "Game library: full screen, card features, Lua (9.17b-g)" (Library). What the code needs beyond them:

- `game.h`:
  - `int game_fullscreen(bool on);` 0 (also when already in that state), or -1 and errno: `ENOENT` leaving full screen with no WM (opened without one, or the WM went away); `EPERM` the window doesn't have the focus; `EBUSY` another program holds the card; `ENOMEM` the card refused 320x240 double (the game stays in its window). On failure nothing changed.
  - `void game_set_toggle(bool on);` Ctrl+Enter switches (default on). Off: Ctrl+Enter reaches the game as a normal key.
- The switch (`game_main.c`) is synchronous: `game_fullscreen` does it before returning, also when called from the `event` or `update` callback (the frame being built, if any, is dropped):
  - window → full: `wm_fullscreen(win, true)`, card backend open (e1), on failure `wm_fullscreen(win, false)` and return the error.
  - full → window: card backend close, `wm_fullscreen(win, false)`; the WM recreates the window and sends LOST, which re-uploads (9.17a's path).
  - both ways: drop the queued frame bytes; release held keys (KEY_UP events, like focus loss); re-upload every image to the new backend once (new slots, same handles; window → full: at once; full → window: on the LOST that follows); reset pacing; queue an EXPOSE of the whole area. Logged: `game: full screen on` / `off`.
- Slots: the WM keeps the game's slots allocated while the card is lent (the WM's table survives `recover()`), so an image keeps its WM slot for the whole run and gets a card slot only while full screen (`game_image.c` holds both; an image loaded in full screen gets its WM slot when the game goes back, before the re-upload). Card slots are dropped at each leave (the mode switch empties them).
- Ctrl+Enter (KEY_DOWN of Enter with Ctrl, no other modifier) with the toggle on: not delivered; its KEY_UP is swallowed too; a failed switch is logged with the errno (`game: Ctrl+Enter: no window manager to go back to`).
- The WM gone while full screen (EPIPE on its queue): stay full screen, log once; leaving then fails with ENOENT.

## Steps

1. `game_fullscreen`, `game_set_toggle`, the switch and Ctrl+Enter.
2. Host tests (fake backends, both kinds).
3. gametest: the checks below; `gamedemo`: shows "Ctrl+Enter: full screen" in its help line.
4. Docs: `doc/game/game-h.md` (the two calls, errors), `doc/game/overview.md` (switching, what survives it). `.claude/COVERAGE.md`.
5. TASKS.md: 9.17e2 done (and 9.17e when e1 and e2 are both done); delete this plan in the same commit.

## Tests

- Host: switch both ways re-uploads every live image once and keeps handles; queued frame bytes are dropped; held keys get KEY_UP; one EXPOSE after; `game_fullscreen(true)` twice = 0 with one switch; Ctrl+Enter with toggle on: not delivered, switch asked; toggle off: delivered, no switch; a failing card open (ENOMEM) leaves the window backend in place and returns -1/ENOMEM.
- Board (gametest, under the WM): windowed → `game_fullscreen(true)` = 0 → draw an image → `game_fullscreen(false)` = 0 → the window is in `wm_list` → the same image handle draws with no WM_EV_ERROR. `gametest nowm`: `game_fullscreen(false)` = -1/ENOENT.
- By hand: Ctrl+Enter in `gamedemo` back and forth 10 times: sprites keep moving, no stale images, the desktop comes back each time.

## Open

- None.
