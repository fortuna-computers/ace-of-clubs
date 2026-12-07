# Test battery: 2026-12-07

Commit tested: 236da62 (master). Tree clean at start.

## Host `make test`
All pass (exit 0). `test-sdk` skipped: no ESP-IDF toolchain in this shell.

## Board `make board-test` (619 passed, 3 failed, 2 skipped, 488 s)

### Real failure
- **boot.t:21** `$ ls /sys/tests | sort`: the output lists `wmdemo`, which the expected list
  in `test/board/boot.t` does not have. The program was added with task 9.0.3 (236da62), but
  the test was not updated. Real failure (reproduced on rerun). Fix: add `wmdemo` to the
  expected list (test file change, for DEVELOP).

### Flakes (passed on rerun)
- **test_kshell.py: setup**: "the board rebooted"; the debug log showed
  `gpio_install_isr_service(568): GPIO isr service already installed`. Passed on rerun.
- **test_terminal.py: test_ctrl_c_stops_a_program_with_busy_threads**: "no ^C echo after 5
  Ctrl-Cs". Passed on rerun. Same test flaked on 2026-12-07 before (see STATUS).

### Skipped
- test_destructive.py (needs `--destructive`).
- test_terminal.py: test_long_burst_input (the link garbled bytes in the burst; none lost).
  Known UART garbling, see OPEN_QUESTIONS.

### Notes
- The run also reported "9 typed lines came back garbled and were typed again" (the runner's
  echo-check workaround, known UART garbling).
- Logs: `kernel/../test/board/out/` (debug.log, uart.log).
