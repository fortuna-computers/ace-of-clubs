# FAILURE (2026-12-15, commit 184f05f)

Host `make test` green; `make examples-test` green (30 Lua blocks; C blocks skipped, no toolchain in that shell).
`make board-test`: 1221 passed, 6 failed, 1 skipped (1390 s). (An earlier run hung with no output; after a board reset it ran fine.) Rerun of the failing files:

Real failures (failed again):
- boot.t:28 `ls /sys | grep -c .`: expected 8, got 9. Likely a new program in /sys (the test count is stale).
- luasocket.t:6 `ls /sys/lualib`: got an extra `game.so` not in the expected list. Same cause: stale expectation.
- gpu.t:6 `acetest gpu`: FAIL line 252 `b.busy_us[c] >= a.busy_us[c]` (errno 14 Bad address); 83 passed, 1 failed.
- synth.t:7 `synthtest`: FAIL line 64 `ace_synth_set(h, 440, 1) == 0` (errno 133); 27 passed, 1 failed.

Flakes (passed on rerun):
- gfx.t:8 `gputest`: FAIL line 415 `card_mode() == FC_MODE_TERMINAL` (56 passed, 1 failed); passed on rerun.
- test_git_net.py: setup failed, "the board rebooted" (gpio isr service already installed in debug log); passed on rerun.
