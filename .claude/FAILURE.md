# Test battery: 2026-12-07

Commit tested: f8f7c89 (master). Tree clean at start.

## Host `make test`
- Passed (all host unit tests; `test-sdk` passed once the ESP-IDF env was loaded: `source load-esp32.sh`).

## Board `make board-test` (full battery)
- 629 passed, 1 failed, 2 skipped in 520 s.

### Failure 1: `test/board/boot.t:21` (real, reproduced on rerun)
- Command: `$ ls /sys/tests | sort`
- Expected: the list in `boot.t` ends at `wmdemo`.
- Seen: the board also has `wmtest` in `/sys/tests` (after `wmdemo`), which the expectation does not list.
- Flake or real: real. Reran `BOARD_TEST_ARGS="boot"`: same failure (9 passed, 1 failed).
- Likely cause: the expectation was updated for `wmdemo` (f8f7c89) but not for `wmtest`.

### Skipped
- 2 skipped (not investigated here).

## Notes
- Full run: UART echo check retyped 14 garbled lines (the known UART garbling, see STATUS "Seen, not fixed"). It did not cause a failure.
