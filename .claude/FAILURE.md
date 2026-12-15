# Test battery: 2026-12-14, commit 90e5507 (unattended, DEV.lock held by the driver)

Host `make test`: all passed. `make examples-test`: 27 C, 16 Lua checked, 0 failed.
Board `make board-test`: 1080 passed, 6 failed, 1 skipped (1222 s). Rerun of config, threads, wm: 55 passed, 4 failed.

## Failures (real: repeat on rerun)

- **config.t:19, :21, :24, :30** (4 checks): `config | grep bt` also matches `sd  ide.recent1 = /sd/tmp/bt/idetest` (the IDE test's recent-file entry, left in /sd/etc/system.conf, whose path contains "bt"). Expected only the `bt.*` keys; `grep -c bt /sd/etc/system.conf` gives 2, not 1; the last check's grep exits 0 instead of 1. Test-state/pattern problem: grep `bt\.` instead of `bt`, or have the IDE test not leave `ide.recent1`.

## Flakes (passed on rerun)

- threads.t:6 `/sys/tests/threadtest`: "FAIL line 189: counter == (long)ADDERS * ADDS" (179 passed, 1 failed). Passed on rerun. A lost update in a counter test: possibly a real race, check if it recurs.
- wm.t:23 `/sys/tests/wmtest`: "FAIL line 389: exists(\"/mq/wm\") && file_has(LOG, \"wm: running\")", timeout 90 s. Passed on rerun; the known WM startup glitch (16.4).

## Skips

- test_destructive.py: by design.

## Warnings

- "10 typed lines came back garbled and were typed again" (known UART garbling).
