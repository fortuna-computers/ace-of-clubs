# 16.46b: WM_SCREEN, programs learn a new screen size

## Goal
A new WM→program message tells programs the screen size changed; the client library
refreshes the size `wm_screen()` returns and passes the message up as an event. Nothing
sends it yet except a test path; 16.46c sends it on a real resolution change.

Decision entry: `.claude/modules/apps/gui.md` "Desktop follows the monitor's aspect (16.46)".
After 16.46a.

## Interfaces (exact)
- `sdk/wm/wm_proto.h`: `WM_SCREEN = 0x9F` (next free after `WM_SHOT_DATA = 0x9E`), payload
  width (u16), height (u16), max_windows (u8): reuse the `welcome` payload fields if
  `wm_pack`/`wm_unpack` make that clean (version left 0), else a `screen` member.
  `WM_PROTO_VERSION` 10 → 11 (`wm_proto.h:18`).
- `sdk/wm/wm_client.h`: `WM_EV_SCREEN` appended to the event enum after `WM_EV_FRAME`,
  comment "the screen's size changed: wm_screen() has the new one". No payload in `wm_event`
  (programs call `wm_screen()`), like `WM_EV_THEME_CHANGED`.
- `sdk/wm/wm_client.c`: the `WM_SCREEN` case (next to `WM_THEME_CHANGED`, line ~193)
  updates `conn.info` (the cache `wm_screen()` returns, set from WELCOME at line ~437),
  then reports `WM_EV_SCREEN`.
- WM `programs/wm/wm/wm_clients.c`: `clis_screen_changed(void)`, like
  `clis_theme_changed` (line ~502): sends `WM_SCREEN` with the same numbers WELCOME sends
  (`wm_clients.c:424-428`: max_windows less the root and `WM_OWN_WINDOWS`). Factor the
  max computation into one helper both use. Declare in `wm.h`.
- `sdk/ui`: `uib_screen` already reads `wm_screen()` on demand (`ui_backend_wm.c:37`);
  nothing to do. The ui event loop must ignore `WM_EV_SCREEN` without warning (check its
  `switch` on wm events; add a case if it logs unknown events).

## Steps
1. Proto: type, pack/unpack, version. Host test in `sdk/wm/test/test_wm_proto.c`: pack and
   unpack a `WM_SCREEN` round trip; a short message is refused.
2. Client library case and event; a host test if the library has one for message→event
   (else covered by the board test below).
3. WM helper `clis_screen_changed` (not called yet except by step 4).
4. Board test: wmtest can't change the monitor. Add to `programs/tests/wmtest` only what
   can run: the WELCOME version check passes at 11 (all programs rebuilt). The real send is
   tested in 16.46c.
5. Docs: `doc/developer/gui/wm-client.md`: `WM_EV_SCREEN` in the events table (near
   `WM_EV_THEME_CHANGED`, line ~244) and one sentence where `wm_screen()` is described
   (the size can change while the program runs: on a monitor aspect change).
6. Update the WM's Code map only if a file is added (none expected).

## Tests
- Host: proto round trip; build of all programs at version 11; battery passes.

## Open
- None.
