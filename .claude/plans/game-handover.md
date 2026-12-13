# Plan: WM full-screen handover (9.17d)

## Goal

The WM lends the graphics card to one client and takes it back: a new request `WM_FULLSCREEN` and client call `wm_fullscreen(bool)`. WM and `sdk/wm` only; the game library uses it in 9.17e. After 9.17c (and Andre's OK on its report).

## Decisions

Settled: `modules/apps/game.md`, DECISIONS "Game library: full screen, card features, Lua (9.17b-g)" (Handover). What the code needs beyond it:

- Protocol (`sdk/wm/wm_proto.h`): `WM_FULLSCREEN = 0x37` (request, gets a REPLY; `id` = the client's window that has the focus, `on` = the existing `bool on` field), `WM_PROTO_VERSION` + 1 (9 if nothing else bumped it first; 9.17f1 bumps it again).
- Client (`sdk/wm/wm_client.h`): `int wm_fullscreen(int win, bool on);` 0, or -1 and errno. On success with on, the caller owns the card: it opens `ace_gpu_open(ACE_GPU_EVENTS)` itself (the WM has closed its events fd). Before sending off it must close every gpu fd it opened. While lent, the caller's WM queues stay open and other WM events may still arrive (none from the card).
- Errors: `EPERM` win isn't the caller's or doesn't have the focus; `EBUSY` the card is lent (to anyone, the caller included: on twice) or a screenshot is running; `EINVAL` off while the caller doesn't hold the card; `EIO` the WM could not get a plain gpu fd (nothing changed).
- WM (`programs/wm/`):
  - New pure file `wm_lend.c`, `wm_lend.h` (host-tested): the state (`WM_LEND_NONE`, `WM_LEND_LENT` with the client number, `WM_LEND_RETAKING` with the deadline and next try) and the rules: `wm_lend_ask(state, client, win_owned, win_focused, shot_running, now)` -> errno or 0; `wm_lend_give_back(state, client)` (off or the client gone) -> 0 or EINVAL; `wm_lend_retake_due(state, now)`; `wm_lend_retake_result(state, ok, now)` (EBUSY: try again in 50 ms; after 1 s still busy: log once and keep trying every 1 s).
  - `wm.c`: lend = open a plain fd (`ace_gpu_open(0)`) first, then close the events fd (order matters: the card stays out of terminal mode, `kernel/gfx/gfx.c:378`); reset the grab, key filter and key repeat; close menus, switcher, popup menus, dialogs' drags (the `*_lost()` calls of `recover()`, `wm.c:260`, minus the recreate); `wm_card_write` (`wm.c:112`) drops everything and returns 0 while lent (one gate: clock, bar, clients' DRAW, uploads); the poll loop leaves the card fd out. Retake = `ace_gpu_open(ACE_GPU_EVENTS)` (EBUSY: retry as the rules say), set `O_NONBLOCK`, re-init the parser, close the plain fd, then `recover()` (it switches to GUI mode through `wins_setup`, `wm_windows.c:126`, recreates the windows, sends every client LOST).
  - While lent: clients' requests are answered as usual; UPLOAD is accepted and its card write dropped (the client re-uploads on LOST anyway); `IMAGE_ALLOC` still hands out slots; SHOT gets `EBUSY`; card window commands (create/configure/state) update the WM's table only and reach the card at `recover()`.
  - A client that holds the card and disconnects or dies (`POLLHUP`, `wm.c:623`, or the hung-client drop): give back, then the usual cleanup.
  - Ctrl+Alt+Backspace and kshell while lent: the WM has no events, so neither reaches it; the game library handles Ctrl+Alt+Backspace (9.17e). kshell from the UART/BOOT button: the kernel puts the card in terminal mode; the game sees it (its info), the WM sees nothing until the card is given back. Fine.
  - Logs: `wm: card lent to client <pid> (window <id>)`, `wm: card back from client <pid>`, retry/EBUSY lines.
- `wm list` unchanged (DECISIONS: its flag byte is full).

## Steps

1. Protocol: `WM_FULLSCREEN` pack/unpack and name in `wm_proto.c`; host test in `sdk/wm/test/test_wm_proto.c`.
2. `wm_lend.c/h` + `programs/wm/test/test_wm_lend.c` (wired like `test_wm_shot.c`).
3. WM: lend, gate, retake, client gone, the request in `wm_clients.c`'s request switch.
4. `wm_client.c`: `wm_fullscreen` (a request with REPLY, like `wm_window_state`'s neighbors that wait for one).
5. wmtest (`programs/tests/wmtest/wmtest.c`, run by `test/board/wm.t`): new checks (below), including a child client (wmtest already spawns helpers? if not, spawn itself with a mode argument, as `mqtest child` does).
6. Docs: `doc/developer/gui/wm-client.md` (a "Full screen" section: the call, the order of fds, errors, what other clients see), `doc/internals/graphics-card.md` "Who talks to the card" (the WM can lend the card), the WM's user page if it lists its behaviors (`grep -rl "Ctrl+Alt+Backspace" doc/`). `.claude/modules/apps/gui.md` Code map: `wm_lend.c`. `.claude/COVERAGE.md`: the new wmtest checks.
7. TASKS.md: 9.17d done; delete this plan in the same commit.

## Tests

- Host (`test_wm_lend.c`): ask with focus -> 0, LENT; ask by a non-owner or unfocused window -> EPERM; ask while lent (same client or another) -> EBUSY; ask during a shot -> EBUSY; give back by a non-holder -> EINVAL; give back by the holder -> RETAKING; retake EBUSY -> due again after 50 ms; still busy after 1 s -> due every 1 s and one log flag; retake ok -> NONE. Proto: `WM_FULLSCREEN` round-trips.
- Board (wmtest, under the WM):
  - focused window: `wm_fullscreen(win, true)` = 0; then `ace_gpu_open(ACE_GPU_EVENTS)` succeeds (the WM let go); info query answers; mode switch to 320x240 double works (info says so); close the fd; `wm_fullscreen(win, false)` = 0; a `WM_EV_LOST` arrives within 2 s; `wm_list` still shows the window.
  - a second client's window (not focused) asks: EPERM. Asked twice: EBUSY. Off without holding: EINVAL.
  - another client draws while lent: no `WM_EV_ERROR`; after the give-back it gets LOST too.
  - holder killed while lent (child client, `kill -9`): within 2 s the other client gets LOST and the WM answers `wm_list`.
  - during the lend the screen shows what the holder drew (by hand, once).
- By hand: no flash to the terminal during lend and give-back; the desktop, bar and windows come back.

## Open

- None new. (A hung holder is killed from the UART sh: the give-back path is the same as a death.)
