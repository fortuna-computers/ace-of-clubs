# 16.46a: Card protocol 7 and the WM's answer to event 12 (smoke)

## Goal
The graphics card's protocol 7 adds event 12, "aspect ratio changed", sent when the user
changes the monitor's aspect in the card's setup menu (Ctrl+F12, graphics and GUI modes).
Update to the protocol 7 client library so every reader of card events (kernel framing,
WM, game library, test programs) parses it. Make the WM log it and ask the card for its
info. Then **stop and report to Andre** (first use of a new card protocol: smoke first).
16.46b and 16.46c build the 16:9 desktop on top.

Decision entry: `.claude/modules/apps/gui.md` "Desktop follows the monitor's aspect (16.46)".

## Prerequisite (check first)
The card repo must have committed protocol 7 in `client/`:
`grep FC_PROTOCOL_VERSION ~/prj/fortuna-graphics-card/client/fortuna_client.h` says 7 and
an `FC_EV_ASPECT_CHANGED`-style event 12 exists. If not, stop and tell Andre (on
2026-12-17 the card repo was still at 6, commit 783fca0).

## What event 12 is (card's description, protocol 7)
3 bytes: type 12, flags (modifiers, 0), aspect (0 = 4:3, 1 = 16:9, as in command 0x02).
Sent when the setup menu closes and the aspect actually changed. Not sent for the host's own
0x02, in terminal mode, in the demo, or when only the keyboard layout changed. When it
arrives the card has already: 4:3→16:9: signal 848x480, a 4:3 resolution pillarboxed,
nothing to redraw; 16:9→4:3 with a 4:3 resolution: bars gone, nothing else; 16:9→4:3 with
a 16:9 resolution: switched to the matching 4:3 resolution in the same mode (848x480→640x480,
848x240→640x240, 424x240→320x240), like a host mode switch (screen cleared, GUI windows
gone). The info query (0x00) then gives mode, resolution and capabilities (bits 3-5 only
while the monitor is 16:9). While the menu is open the host gets no keyboard/mouse events
(held keys still send their releases); host commands keep running; Ctrl+F12 never reaches
the host.

## Why it matters today
The protocol 6 parser (`sdk/fortuna_client/fortuna_client.c:479`, `event_size` default 0)
takes byte 12 as an error and the following 0 as the start of a keyboard event: the stream
goes out of step and swallows the next events. The kernel frames events with the same parser
(`kernel/gfx/gfx.c:91`).

## Steps
1. `sdk/fortuna_client/update.sh` (copies the client unchanged, writes `SOURCE`). Check the
   new event's name and union member in `fortuna_client.h`; use the library's names below.
2. Kernel: nothing to change in code beyond the vendored file; the version checks in
   `kernel/gfx/gfx.c:278-297` compare against `FC_PROTOCOL_VERSION`, now 7. Build.
3. WM `programs/wm/wm/wm.c` event dispatch (the `switch` near line 630): a case for event
   12 that logs `wm_log("the monitor is now %s: asking the card", 16:9 or 4:3)` and sends the
   info query (`WM_CMD(c, fc_info)` as at `wm.c:160`). The existing `FC_EV_INFO` case
   already recovers when the card left GUI mode (`wm.c:640`). Add to it: if the answer's
   resolution differs from the one on screen (`wm_screen_now`), `recover()` too (the card
   switched resolution and cleared the windows). The WM still asks only for 640x480
   (`wm_windows.c:133`), so this branch is defensive until 16.46c.
4. Game library `sdk/game/game_backend_card.c:255`: event 12 falls into `default` (ignored);
   add an explicit case with a comment saying why (320x240 is 4:3; the card pillarboxes it).
5. Test programs that print events (`programs/tests/gfxdemo`, `gputest`): only if they
   switch on every type; otherwise nothing.
6. Host tests: `make test` in `kernel/` (the gfx ring) and the SDK/WM host tests; add a
   parser case to an existing host test that feeds an event-12 byte sequence between two
   keyboard events and checks all three come out (e.g. `kernel/gfx/test/test_gfx_events.c`
   if it uses the parser, else the WM's tests).
7. Board battery as usual (`gpu.t`, `wm.t` pass; `gputest` checks the protocol version).
8. Docs: `doc/internals/graphics-card.md` (protocol 7, event 12 and the Ctrl+F12 menu, in a
   few lines pointing to the card's `protocol.md`), `doc/user/apps/gui/wm.md` (Ctrl+F12
   opens the card's setup menu; for now the desktop stays 640x480).
9. Smoke by hand, then stop and report: start the WM, Ctrl+F12, change the aspect both ways
   and the keyboard layout. Expected: one WM log line per aspect change, none for the layout,
   no "out of sync" lines, input works after the menu closes. Report what was seen.

## Tests
- Host: event 12 between keyboard events parses whole (step 6).
- Board battery passes; Andre's hand smoke (step 9), recorded in COVERAGE "Checks by hand".

## Open
- None. If the card's event name differs from the description above, follow the card.
