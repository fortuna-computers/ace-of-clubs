# Test battery: 2026-12-07

Commit tested: 25c253c (master). Tree clean at start.

## Host `make test`
All green (exit 0). `test-sdk` skipped: no ESP-IDF toolchain (`source load-esp32.sh`).

## Board `make board-test` (full, 508 s)
582 passed, 6 failed, 10 skipped. Log: `kernel/` run output, `test/board/out/`.

Failures (no rerun yet; the rerun of these four files was stopped by the user):

1. **tls.t:19** `sleep 1` (and recovery at tls.t:19): sh echoed the typed line wrong 5 times
   (`echo _BT""S_ ...`). Cascade: tls.t:22-46 skipped ("the board doesn't recover").
   Looks like UART garbling (OPEN_QUESTIONS "UART garbling"), not a code fault.
2. **wifi.t: setup**: timeout (5 s) waiting for `_BTS_`; echoed line garbled
   (62 typed lines came back garbled in this run). Same cause as 1 likely.
3. **test_kshell.py: setup**: "the board rebooted". Debug log: `gpio_install_isr_service(568):
   GPIO isr service already installed`. Unknown whether it is a reboot caused by the test or
   by noise; not investigated.
4. **test_vi.py: test_open_line_counts_and_dot**: expected `['a','line','line','line','line']`,
   got `['a']`. Typed input was probably lost or garbled; unverified.
5. **test_vi.py: test_utf8_text**: `u.txt` not created (`cat: open u.txt: No such file`).
   Probably the same input problem as 4; unverified.

Flake or real? Unknown until rerun. Suspects 1, 2, 4, 5 are UART input garbling (the
battery's warning line says so); 3 is open.

Next: rerun `tls.t wifi.t test_kshell.py test_vi.py` once
(`BOARD_TEST_ARGS="tls wifi kshell vi" make board-test` in `kernel/`) to tell flakes from real.

## Caveat: tree not clean during the run
At the start of the run `git status` was clean. Later, uncommitted changes appeared in the
tree (kernel/gfx, kernel/drivers/gpu*, kernel/proc, programs/tests/gfxdemo and gputest,
sdk/fortuna_client, test/board/gfx.t and others), with no DEV.lock. So part of the run may have
tested work in progress, not 25c253c. Treat these results as unverified against 25c253c until
rerun on a clean commit.
