# FAILURE (TEST, 2026-12-16, commit c45a4d8, Wi-Fi off via `config set wifi.enabled no`; restored to yes afterwards)

Host `make test` green. Full `make board-test` with Wi-Fi off: 1218 passed, 1 failed, 2 skipped in 1398 s.
Rerun of the failing file: passed (7 passed), so a flake. No real failures.

## Flake
- threads.t:6 `/sys/tests/threadtest`: 185 passed, 1 failed: `line 189: counter == (long)ADDERS * ADDS` (a race in the test's counter; passed on rerun).

## Slowness
- Wi-Fi off cut the retyped (garbled) lines from 235 to 19 and the failures from 3-13 to 1, but the run still took 1398 s (1404 s with Wi-Fi on). So Wi-Fi/garbling is NOT the main cost of the time; it only causes flakes.
- Boot is ~1.5 s to the prompt, static sleeps in the .t files ~150 s. The ~1000 s that remain are unexplained: next step is `run.py -v` or per-file timing to find the slow files.
