# Test battery: 2026-12-13, commit 3ff2db9

Host `make test`: all passed (test-sdk skipped: no ESP-IDF toolchain in this run).

Board `make board-test`: 690 passed, 1 failed, 2 skipped (552 s).

## Failures

- **test_kshell.py: setup** (flake, passed on rerun)
  - Expected: setup completes and the kshell tests run.
  - Seen: "the board rebooted" during setup. Debug log: `E (1716) gpio: gpio_install_isr_service(568): GPIO isr service already installed`.
  - Rerun (`BOARD_TEST_ARGS="kshell"`): 9 passed, 0 failed.
  - Verdict: flake. The reboot during setup is not explained; the gpio ISR-service error line is new to this report (check whether it recurs).

## Skips

- test_destructive.py: skipped by design (needs `--destructive`).
- test_terminal.py: `test_long_burst_input` skipped because the link garbled bytes in the burst (none lost); the known UART garbling (STATUS.md).

## Warnings

- "9 typed lines came back garbled and were typed again" (the runner's echo-check workaround, STATUS.md).
