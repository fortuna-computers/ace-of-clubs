# Failures

2026-12-18, commit 8c42e96 (no DEV.lock). Host `make test` and `make examples-test` green.

First `make board-test` (after a `make reset`): 1397 passed, 7 failed, 1 skipped in 1593 s. 17 typed lines came back garbled and were retyped. Reruns of the failing files could NOT be done: `set_test_mode(True)` fails on the debug USB port (garbled kshell echo), so no failure below is confirmed as flake or real.

- ftpwin.t:70 `export HOME=$PWD`: `sh: export: command not found` (exit 127). Likely real (the shell has no `export`), or a garbled-typing effect.
- game.t:22 gametest: 6 failed. `game_open(GAME_FULLSCREEN)` got ENODEV (19) at line 302, then lines 303, 305, 313, 317 and 318 follow from it.
- gamelua.t:9: "the WM refused nothing" (1 of 18 failed). Same fullscreen cause probable.
- gfx.t:8 gputest line 375: `card_mode() == FC_MODE_TERMINAL` false. Probably an effect of the fullscreen failures above.
- help.t:36: `grep -ci 'refused\|error' wm.log` gave 1, expected 0. Probably the same WM refusal.
- ntp.t:46: `ntp | grep '^state'` gave `synced`, expected `off`. The test assumes Wi-Fi/NTP is off; the board had it synced. Looks like environment, not a bug.
- wm.t:23 wmtest line 725: `error_event(EINVAL, WM_MENU_POPUP, win, 1000)` got errno 122 (EMSGSIZE). Possibly a real regression from WM protocol 11 (16.46b/c).

Tool problem: test mode turns on only some of the time (the first run after a hard reset worked; the others aborted at `test/board/run.py:683`, garbled kshell echo). After the last attempt the board is probably still in test mode and `make board-test-off` fails: needs a hand reset/USB replug. Needs a DEVELOP look at `set_test_mode`.
