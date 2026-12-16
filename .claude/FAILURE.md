# FAILURE (TEST, 2026-12-16, commit ea1eb54)

Run ABORTED: I killed `make board-test` after ~20 min (expected ~4). Last file reached: `notepad.t`;
no log output for 3+ min while the screen was still moving. Files after notepad.t (alphabetical) were NOT run.

- Host `make test`: 0 ran, 151 up to date (green).
- `make examples-test`: 30 Lua checked, 0 failed; C blocks skipped (no toolchain in that shell).
- `make board-test` (partial, ~31 FAIL lines, not rerun, so flake vs. real is unknown):
  - failing files: audio.t (2), calc.t (2), config.t (1), fetch.t (3), files.t (3), games.t (3), game.t (1), gpu.t (1), help.t (4), httpd.t (3), ide.t (2), notepad.t (1)
  - `acetest: 78 passed, 2 failed`; `gametest nowm: 5 passed, 3 failed`
  - ide.t:58: `wc -c < ide2.log` -> expected `0`, got `sh: ide2.log: No such file or directory`
  - notepad.t:33: "sh's echo of the typed line was wrong 5 times" (lua -e spawning /sys/wm/notepad; typed line echoed back garbled)
  - Pattern: the window-program tests (ide, notepad) hit the sh echo check repeatedly, then the run hangs/slows. Looks like a real problem in the wm/card path, or a stuck board; needs a rerun after a board reset.
