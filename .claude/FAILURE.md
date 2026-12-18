# Failures

Date: 2026-12-18. Commit tested: 50f30b2. Host `make test` and `make examples-test` green.
Board battery: 1401 passed, 3 failed, 1 skipped (1565 s). Board was fully reset by Andre before the run.

Reruns were NOT possible: test mode stayed on and `make board-test-off` fails ("TEST MODE IS STILL ON", debug USB port not answering). Flake vs real is unknown.

- ftpwin.t:70 `$ export HOME=$PWD` and :72 `$ sleep 5; wm list`: `export` does not exist in sh (same as the 8c42e96 run, so real; the test needs fixing, not the board).
- gamelua.t:9 `lua /sys/tests/gamelua.lua`: "FAIL: the WM refused nothing" (17 passed, 1 failed). Earlier run failed here too with game_open(GAME_FULLSCREEN) ENODEV; now fewer symptoms. Probably real (WM fullscreen handover / protocol 11).

Fixed since 8c42e96 run: game.t:22, gfx.t:8, help.t:36, ntp.t:46, wm.t:23 now pass.
Also: "13 typed lines came back garbled and were typed again" (debug link noisy).
