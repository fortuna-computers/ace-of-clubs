# Test battery: 2026-12-07

Commit tested: 64878e4 (master; code from 1e7df08 "16.1: faster development tasks", the later commit is docs only). Tree clean at start. Run by the TEST session under TEST.lock (task 16.1).

## Host `make test`
- Passed: all host unit tests (config parse, net policy, addrinfo, TLS errors, wm proto, wm parts, wm menu, wm start, wm states).
- `test-sdk`: skipped (no ESP-IDF toolchain in this shell; `source load-esp32.sh` not run). Not checked this run.

## Board `make board-test`
- Result: 636 passed, 1 failed, 2 skipped (530 s, graphics card: yes).
- Skipped: `test_destructive.py` (needs `--destructive`); `test_terminal.py: test_long_burst_input` (the link garbled bytes in the burst, none lost).

### Failure 1: `test_terminal.py: test_program_reads_typed_lines`
- Expected: `SHOUT` printed by the program from typed input.
- Seen: timeout (3 s) waiting for `SHOUT`; the typed line was garbled on the way in (`/sys/we{ts/uppewMshout`, then `sh: ... no such file`). The runner warned "13 typed lines came back garbled and were typed again" in the same run.
- Classification: **flake**. Rerun (`BOARD_TEST_ARGS="terminal"`): 31 passed, 0 failed, 1 skipped (40 s). Same UART input garbling as in STATUS "Seen, not fixed" (OPEN_QUESTIONS "UART garbling and the shared GPIO44").
