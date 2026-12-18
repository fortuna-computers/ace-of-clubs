# 16.46c: The WM switches to 848x480 on a 16:9 monitor

## Goal
The WM's desktop is 848x480 while the monitor is 16:9 and 640x480 while it is 4:3, at start
and whenever the aspect changes (card event 12), with windows kept on screen and programs
told the new size (`WM_SCREEN`, 16.46b).

Decision entry: `.claude/modules/apps/gui.md` "Desktop follows the monitor's aspect (16.46)":
the rules (which resolution, when to check, shrinking/growing, fallback, games) are there.
After 16.46a and 16.46b.

## Facts from the code
- The WM asks for 640x480 at `programs/wm/wm/wm_windows.c:133` (`wins_setup`).
- `screen_from_info()` (`wm.c:239`) sets `wm_screen_now` from the info answer's resolution;
  21 uses of `wm_screen_now` in `wm.c`, `wm_clients.c`, `wm_dialog.c`, `wm_menubar.c`,
  `wm_monitor.c`, `wm_switcher.c`, `wm_windows.c`: they read it live, so check each still
  behaves after a change (cached copies, e.g. the monitor panel's position, the
  minimize-offset "a screen's width right", need a refresh in `recover`).
- `recover()` (`wm.c:300`) recreates windows, desktop, bar; it runs after kshell (via the
  `FC_EV_INFO` case, `wm.c:640`) and at retake from full screen (`wm.c:370`).
- 16:9 capability: `FcInfo.resolutions_single` bit 3 (`FC_RESOLUTION_848X480`), set by the
  card only while the monitor is 16:9.

## Steps
1. One pure function (host-testable, e.g. in a small new `wm_aspect.c` or in an existing
   plain-C file): `want_resolution(const FcInfo *)` → `FC_RESOLUTION_848X480` when bit 3 of
   `resolutions_single` is set, else `FC_RESOLUTION_640X480`. If the card refused 848x480
   once (fallback flag), always 640x480 until the WM restarts.
2. `wins_setup` switches to `want_resolution(&card_info)` instead of the constant.
3. The `FC_EV_INFO` case: in GUI mode, if `card_info.resolution != want_resolution(...)`
   (or the card left GUI mode, as today), call `recover()`. After an info answer that
   follows our own switch to 848x480 but shows 640x480 (the card refused it): set the
   fallback flag, log "the card refused 848x480 GUI: staying at 640x480" once. Guard against
   a loop: at most one switch per info answer, and only when the target differs from the
   resolution just asked for.
4. `recover()` (or a step right after `wins_recreate`) when the size changed: refresh
   `wm_screen_now` from the new info, refit windows (one plain-C function, host-tested):
   - shrink: x so the window ends inside the screen, narrowed when wider than it; y likewise;
     each moved window's program gets `WM_EV_GEOMETRY` as on any configure;
   - maximized: the new work area (see 9.20's frameless rule if already built);
   - minimized and on another desktop: the off-screen spot from the new width;
   - grow: normal windows unchanged, maximized grow.
   Then `clis_screen_changed()` (16.46b). The bar and the desktop are rebuilt by
   `bar_setup`/`desktop_setup` already.
5. Event 12 itself stays as 16.46a made it: log, then the info query; the info case does
   the rest. The retake from full screen and kshell return go through the same info case.
6. Code map in `.claude/modules/apps/gui.md`: add any new file.

## Tests
- Host (new `programs/wm/wm/test/test_wm_aspect.c`): `want_resolution` with bit 3 set/clear
  and with the fallback flag; refit: a 300-wide window at x 700 on 848→640 ends at x 340; a
  700-wide window narrowed to the screen; a window at x 0 untouched; maximized gets the new
  work area; growing leaves a normal window alone; a minimized window's spot is width-based.
- Board battery: runs without the WM's aspect changing (no way to press Ctrl+F12); must
  still pass (the board's monitor may be 16:9: then `wm.t` runs at 848x480; check its
  expectations don't hard-code 640).
- By hand (COVERAGE "Checks by hand"): with notepad and a maximized window open, Ctrl+F12
  4:3→16:9: the desktop becomes 848x480, windows back, the maximized one wide; a message box
  opened afterwards is centered on 848. Back to 4:3: windows past 640 moved in. A full-screen
  game during a change: the game keeps running pillarboxed; on quitting, the WM comes back
  at the right size.

## Docs
- `doc/user/apps/gui/wm.md`: the desktop follows the monitor's aspect (848x480 on 16:9),
  set with the card's Ctrl+F12 menu; windows past the edge are moved in.
- `doc/developer/gui/wm-client.md`: the screen is 640x480 or 848x480; don't assume 640.

## Open
- Card memory at 848x480 with many windows: unmeasured; the fallback (step 3) covers a
  refused switch, not a later out-of-memory window. Report the info answer's free memory
  at 848x480 in the commit message.
