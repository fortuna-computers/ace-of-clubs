# Plan: game windows double-buffered and paced (9.17f2)

## Goal

The game library's windows use the card's back buffer and "frame shown" events (9.17f1): no flicker, frames paced like full screen, `game_scroll` working in a window. Library only. After 9.17e1 (pacing in `game_clock.c`) and 9.17f1.

## Decisions

Settled: `modules/apps/game.md`, DECISIONS "Game library: full screen, card features, Lua (9.17b-g)" (Library, Double-buffered windows). What the code needs beyond it:

- `game_backend_wm.c`: the window is created with `WM_WINDOW_FIXED | WM_WINDOW_MOTION | WM_WINDOW_DOUBLE | WM_WINDOW_FRAMES`; every frame's DRAW batch ends with `fc_swap_window(win)`; `WM_EV_FRAME` feeds the pacing (`game_pace`, 9.17e1). An error event `ENOMEM` for the create (no memory for the buffers) is logged once (`game: no card memory for a back buffer: the window flickers`) and nothing else changes: the swap still paces.
- Exposes: a double-buffered window gets one whole-area Expose when its buffers are made and none after (the card repaints from the front buffer); a single-buffered one keeps getting them. Both pass through as `GAME_EV_EXPOSE` as in 9.17a: no change.
- `game_scroll` in a window: sends 0x2E like full screen (drop 9.17a's `ENOTSUP`). Returns 0.
- Minimized: DRAW dropped by the WM, so no frame events: the 100 ms pacing fallback keeps the loop running (update steps continue; draw at most every 100 ms).

## Steps

1. Flags, swap, `WM_EV_FRAME` → pacing, ENOMEM log, `game_scroll`.
2. Host tests (fake WM backend: frame events scripted).
3. gametest: the checks below (replace 9.17a's ENOTSUP check); `gamedemo`: no code change expected; check it by hand.
4. Docs: `doc/game/overview.md` (windows are double-buffered when the card has the memory; pacing; the even x), `doc/game/game-h.md` (`game_scroll` in a window). `.claude/COVERAGE.md`.
5. TASKS.md: 9.17f2 done (and 9.17f); delete this plan in the same commit.

## Tests

- Host: a frame's batch ends with the swap's 3 bytes for the window; no second frame is sent before `WM_EV_FRAME` or 100 ms; ENOMEM error for the create: logged, loop unchanged; `game_scroll` queues the 0x2E bytes (equal `fc_scroll`'s).
- Board (gametest, under the WM): `game_run` at 60 fps for 2 s in a window: `game_fps()` >= 50 (log the value); `game_scroll(0, 1, 0)` = 0 and no WM_EV_ERROR; minimized for 1 s with `wm_window_state`: update still called ~60 times, no error.
- By hand: `gamedemo` in a window: no flicker; dragging the window over and around it leaves no holes; fps shown near 60 with 20 sprites (record it in the module file's Open, replacing the window-fps line).

## Open

- None.
