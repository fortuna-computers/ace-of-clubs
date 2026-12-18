# Failures

2026-12-18, commit 8c42e96 (no DEV.lock). The board battery did not run.

- Host `make test`: green. `make examples-test`: 33 C, 30 Lua, 3 Teal checked, 0 failed.
- `make board-test` aborted twice (rerun gave the same result) in `test/board/run.py:683` `set_test_mode(True)`: "can't turn test mode on (kshell over the debug USB port)". The kshell console output was garbled (interleaved ESP log lines and echo), so the runner never saw "test mode is on". The log showed the card leaving GUI mode while kshell ran (WM recreating its buffer).
- `make board-test-off` also failed: "TEST MODE IS STILL ON". Test mode is left on, so the board needs a manual reset or `make board-test-off` once the debug USB port is quiet. Real failure (not a flake), probably the kshell/WM log interleaving on the debug port.
