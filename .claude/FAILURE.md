# FAILURE (TEST, 2026-12-16, commit d4ef886)

Host `make test` green, `make examples-test` 30 Lua OK (C skipped, no toolchain in that shell).
Full `make board-test`: 1216 passed, 3 failed, 2 skipped in 1404 s (expected ~240 s).
Rerun of the 3 failing files: 80 passed, 0 failed, so all three are flakes. No real failures.

## Flakes (passed on rerun)
- fetch.t:200 `fetch http://u:p@x/`: sh's echo of the typed line was wrong 5 times (garbled UART echo).
- game.t:14 `/sys/tests/gametest nowm`: 5 passed, 3 failed: game_open(GAME_FULLSCREEN) errno 19 No such device (line 332), game_is_fullscreen() (333), game_run errno 22 (336). Passed on rerun; maybe the card was not ready / fullscreen state left by the previous file.
- test_git_net.py: setup, "the board rebooted" (also failed in the previous run at a9d58ca, passed on its rerun; suspect).

## Notes
- The earlier real failure (acetest ace_fs_open_files, gpu.t/programs.t) is gone at this commit.
- Still slow: ~1400 s, with many "typed lines came back garbled" retypes in uart.log. Cause not found (Andre suspects telnetd at every boot; not verified).
