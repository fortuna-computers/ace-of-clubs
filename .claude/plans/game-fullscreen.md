# Plan: game library full-screen backend (9.17e1)

## Goal

`game_open(title, GAME_FULLSCREEN)` runs the game full screen: the card at 320x240 with a double buffer, driven by the game itself through its own gpu fd, paced on the card's "frame shown" events. With a WM running it borrows the card (`wm_fullscreen`, 9.17d); with none it opens the card directly. Switching at run time (Ctrl+Enter) is 9.17e2. After 9.17a, c and d.

## Decisions

Settled: `modules/apps/game.md`, DECISIONS "Game library (9.17)" and "Game library: full screen, card features, Lua (9.17b-g)" (Handover, Library). Card: `protocol.md` (mode switch 0x01, 0x2C, 0x9D, event 11). What the code needs beyond them:

- `game.h`: `#define GAME_FULLSCREEN 1` (the `flags` of `game_open`); `bool game_is_fullscreen(void);`. `game_open` errors gain `ENOMEM` (the card refused 320x240 double: no memory) and `ENODEV` (no card, or protocol < 5: no frame events).
- New file `sdk/game/game_backend_card.c`: the second implementation of `game_backend.h` (9.17a), over `ace_gpu_open(ACE_GPU_EVENTS)` and `fortuna_client`:
  - open: info query (1 s for the answer, as `programs/wm/wm.c` `query_info`), protocol >= 5 else ENODEV; `fc_mode_switch(FC_MODE_DOUBLE, FC_RESOLUTION_320X240)`, info again: mode must be double at 320x240, else ENOMEM (close the fd); `fc_frame_events(0, true)`.
  - slots: it owns all of them (the info's slot count; 1024 today): a bitmap, lowest free first.
  - draw: the frame's bytes go to the fd as they are (same `fc_*` bytes as in a window, minus the WM's batch framing), then `fc_swap`.
  - events: `FcParser` over the fd (non-blocking, `poll` with the timeout); keyboard and mouse are window 0 in screen coordinates = game coordinates; `FC_EV_FRAME_SHOWN` goes to the pacing; an `FC_EV_INFO` whose mode isn't double (kshell ran: the card is back from terminal mode) = switch the mode again, re-upload every image, an EXPOSE of the whole screen (the LOST path).
  - close: frame events off, close the fd (the card goes to terminal mode if no WM holds a fd, else stays for the WM).
- Pacing (pure, in `game_clock.c`, host-tested; 9.17f2 reuses it for windows): `game_pace` holds "a frame is in flight" and its send time. The loop draws and sends a frame only when none is in flight; a "frame shown" clears it; no "frame shown" within 100 ms clears it too (logged once per run of misses at debug level). Update steps keep their own timer as before (fixed step, at most 4 per iteration).
- Open with `GAME_FULLSCREEN` (`game_main.c`):
  - WM running (`wm_connect` succeeds): create the window as usual (it's where the game returns in e2), wait up to 1 s for `WM_EV_FOCUS` (gained), `wm_fullscreen(win, true)`, then the card backend. A card-backend failure: `wm_fullscreen(win, false)`, then `game_open` fails with that errno and cleans up (staying windowed is e2's, for the run-time switch).
  - no WM (`ENOENT`): the card backend alone; `game_is_fullscreen()` true.
- Ctrl+Alt+Backspace in full screen (the escape hatch; the WM doesn't see keys while lent): log `game: Ctrl+Alt+Backspace: leaving`, `game_close()` (gives the card back), `exit(1)`. Not delivered as an event.
- `game_close` in full screen: card backend close first, then `wm_fullscreen(win, false)` (the order the WM expects: fds closed before off), then the window and the WM connection as in 9.17a.
- Mouse pointer: the card's default (shown when a mouse is connected). No API for it yet (Open).
- `gamedemo -f`: starts full screen.

## Steps

1. `game.h` additions; `game_backend_card.c`; backend choice in `game_main.c` (a pointer to the backend's function table, set at open).
2. Pacing in `game_clock.c`, used by `game_run` with the card backend (the WM backend keeps 9.17a's timer until 9.17f2).
3. Image handles: the card backend allocates its own slots and `game_image.c` maps handles to them (handles are already library numbers, 9.17a).
4. Ctrl+Alt+Backspace; `game_close` order.
5. Host tests (below), with the fake backend extended to stand for a card (frame-shown events scripted).
6. gametest (`programs/tests/gametest/`, `test/board/game.t`): the full-screen checks below. `gamedemo -f`.
7. Docs: `doc/game/game-h.md` (`GAME_FULLSCREEN`, `game_is_fullscreen`, the errors, Ctrl+Alt+Backspace), `doc/game/overview.md` (full screen: what happens to the desktop, pacing on "frame shown", the escape hatch). `.claude/modules/apps/game.md` Code map: `game_backend_card.c`. `.claude/COVERAGE.md`: game.t's new checks.
8. TASKS.md: 9.17e1 done; delete this plan in the same commit.

## Tests

- Host: pacing: a frame in flight blocks the next draw; "frame shown" releases it; 100 ms without one releases it; update steps still run while a frame is in flight (3 steps' time → 3 updates, no draw). Card backend over the fake: an info with mode terminal → mode switch bytes, every live image re-uploaded into its slot, one EXPOSE 0,0,320,240; slot bitmap: lowest free, freed reused; Ctrl+Alt+Backspace is not delivered (the exit itself is checked on the board).
- Board (gametest, under the WM): `game_open(.., GAME_FULLSCREEN)` = 0, `game_is_fullscreen()`; an image upload + draw; `game_run` at 60 fps for 2 s: `game_fps()` >= 55 (record the value in the log); `game_close` → `wm_list` from a second connection answers, and a WM_EV_LOST reached it. Without the WM (a second gametest mode, `gametest nowm`, run by `game.t` before the WM starts): full screen opens directly, runs 1 s, closes; then the card is in terminal mode (sh's prompt answers).
- By hand: `gamedemo -f`: smooth, no tearing, Ctrl+Alt+Backspace returns to the desktop with every window back; kshell from BOOT while full screen and back: the game redraws.

## Open

- A pointer show/hide call (`game_pointer(bool)`, the card's 0xF2): when a game asks for it.
