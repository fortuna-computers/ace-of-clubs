# Plan: double-buffered windows and frame events in the WM (9.17f1)

## Goal

WM clients can ask for a window with the card's back buffer (0x9B) and for "frame shown" events (0x9D), swap by ending a DRAW batch with 0x9C, and receive `WM_EV_FRAME`. WM and `sdk/wm` only; the game library adopts it in 9.17f2. After 9.17c (the card features seen working) and 9.17d (its protocol bump comes first).

## Decisions

Settled: `modules/apps/game.md`, DECISIONS "Game library: full screen, card features, Lua (9.17b-g)" (Double-buffered windows). Card: `protocol.md` "Window double buffer (0x9B, 0x9C)", "Frame events (0x9D)", "Scroll in GUI mode (0x2E)". What the code needs beyond them:

- Protocol (`sdk/wm/wm_proto.h:41-44`): `WM_WINDOW_DOUBLE 0x10`, `WM_WINDOW_FRAMES 0x20` (create flags); `WM_PROTO_VERSION` + 1. No new message: "frame shown" travels as a `WM_CARD_EVENT` like keys and Exposes.
- Client (`sdk/wm/wm_client.h`): `WM_EV_FRAME` (new `wm_event_type` at the end) with `frame.vsync` (uint16_t, the card's count) and `window`; `wm_client.c` turns a card event of type `FC_EV_FRAME_SHOWN` into it. The swap: the client appends `fc_swap_window(id)` to its DRAW batch (no wrapper call; documented in `wm-client.md`). `WM_WINDOW_DOUBLE` with a resizable window is allowed (the card remakes the buffers on resize).
- WM (`programs/wm/`):
  - `win_t` gets `double_wanted`, `double_on`, `frames`.
  - After the create (and in `wins_recreate`, `wm_windows.c:976`, after each window's create): `frames` → `fc_frame_events(id, true)`; `double_wanted` → ask the card's memory: send `fc_info` and mark the window pending; when `FC_EV_INFO` arrives (`wm.c:506`), for each pending window: if the info's available memory >= 2 x ((w + 1) / 2) x h and its largest free block >= ((w + 1) / 2) x h (card `protocol.md`, "Memory"), send `fc_double_buffer(id, true)` and set `double_on`; else the client gets an error event (`ENOMEM`, request `WM_WINDOW_CREATE`, the window id) and the window stays single-buffered (it still swaps: 0x9C then only waits for the VSync, and still sends "frame shown"). Log either way.
  - `FC_EV_FRAME_SHOWN` (in `handle_event`, `wm.c:450`): to the window's owner as a card event (as Exposes go, `cli_card_event`).
  - Even x: for a window with `double_wanted`, when its client part's screen x is odd (after the card's auto-placement or a drag: `FC_EV_CONFIGURED`; a client `WINDOW_CONFIGURE`), the WM configures it 1 pixel left (right if that would put the outer frame off the screen's left edge). Logged at debug.
  - Minimized (and later hidden desktops): DRAW dropped as today (`wm_clients.c:497`), swaps included, so no frame events: nothing new.
  - The 0x9C in a batch makes the card's stream wait for a VSync: the WM's write may block up to ~16 ms then; no change, but note it in `doc/internals/` (the GUI internals page that describes drawing, find it with `grep -rl "set_target" doc/internals`).
- 0x2E in a DRAW batch already reaches the card (the WM doesn't filter opcodes): nothing to do; documented as working since protocol 5.

## Steps

1. Protocol constants, `WM_EV_FRAME` in `wm_client.h/.c`; proto host test (flags round-trip).
2. WM: flags at create, pending info check, recreate path, FRAME_SHOWN routing, even x.
3. wmtest checks (below), `test/board/wm.t`.
4. Docs: `doc/developer/gui/wm-client.md` (flags, swapping with `fc_swap_window`, `WM_EV_FRAME`, ENOMEM, even x, scroll), `doc/developer/gui/gui-overview.md` if it lists window kinds; the GUI internals page (the VSync wait). `.claude/modules/apps/gui.md` (no new file: nothing for the Code map unless a file is added). `.claude/COVERAGE.md`.
5. TASKS.md: 9.17f1 done; delete this plan in the same commit.

## Tests

- Host: proto: create with `WM_WINDOW_DOUBLE | WM_WINDOW_FRAMES` round-trips; the memory rule (a pure helper `wm_double_fits(avail, largest, w, h)` in `wm_alloc.c`, tested at the edge: exactly enough, one byte short in either figure, odd width).
- Board (wmtest, under the WM): a 320x240 window with both flags: one EXPOSE of the whole client area; 30 DRAWs of clear + `fc_swap_window`: 30 `WM_EV_FRAME`s within 1 s, vsync strictly increasing, average gap <= 2 VSyncs (record fps in the log); the client part's x (from `WM_EV_GEOMETRY`) is even, also after `wm_window_configure` to an odd x; a window without `WM_WINDOW_FRAMES` gets no `WM_EV_FRAME` after a DRAW with `fc_swap_window`; minimized double window: DRAW + swap give no event and no error; a DRAW with `fc_scroll` into the window: no error; memory: create 320x240 double windows until one gets an `ENOMEM` error event (at most 10), that one still draws (no error), destroy all, then one more double window works again (memory freed).
- By hand: `gamedemo`-like flicker check waits for 9.17f2.

## Open

- None.
