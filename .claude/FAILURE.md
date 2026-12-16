# FAILURE (TEST, 2026-12-16, commit c45a4d8 + docs; Wi-Fi off during the run, restored to yes)

Full `make board-test -v`, Wi-Fi off: 1217 passed, 3 failed, 1 skipped in 1411 s; 28 retyped lines.
Rerun of the 3 failing files: 43 passed, 1 failed.

## Real (intermittent)
- threads.t:6 `/sys/tests/threadtest`: `line 189: counter == (long)ADDERS * ADDS` (185 passed, 1 failed). Failed in 3 of the last 4 runs (passed once on a rerun): a lost update on a counter, looks like a real race in the code or the test.

## Flakes (passed on rerun)
- synth_app.t:24: sh's echo of the typed line was wrong 5 times.
- wm.t:23 `/sys/tests/wmtest`: 343 passed, 2 failed: line 438 `event_for(WM_EV_GEOMETRY...)` (errno 127 Socket is ...) and 440 `card_expose_for`. Passed on rerun.

## Why the battery takes ~1400 s (per-file times from `-v`, sum 1409 s over 62 files)
No single cause: the time is the board doing real work, spread over many files.
git.t 158 s, gzip.t 115, test_kshell.py 60, httpd.t 55, tar.t 52, fetch.t 51, telnetd.t 45, test_tls.py 43, test_terminal.py 43, wm.t 38, fs.t 38, games.t 35, service.t 34, ide.t 34; the other ~48 files take 1-30 s each.
Wi-Fi on/off makes no difference to the time (only to garbling). The README's "~3 minutes" is out of date: it was ~1400 s in all 5 full runs today.
Ideas (DEVELOP/PLAN): git.t and gzip.t alone are 20% (SD I/O and compression on the ESP32); a `% timeout`-sized trim of their data, or splitting a "quick" battery from a "full" one, would cut most of the time.
