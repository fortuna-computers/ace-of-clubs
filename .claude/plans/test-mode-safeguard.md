# Test mode safeguard (task 16.45)

## Why
On 2026-12-17 the board stayed in test mode after the queue's 8.18h board runs failed:
on every power-up the session was `sh` with no WM or services, and Andre saw kshell.
The kernel keeps the flag in NVS (16.43), so it survives power-off. `run.py` turns it off
in a `finally`, but that does not run when:
- the runner is killed: a SIGTERM (Claude Code's Bash timeout, Ctrl-C of `make`, a closed
  terminal) or a SIGKILL skips Python's `finally`;
- turning it off fails: the debug USB port dropped (over-current on the Pi's ports), so the
  three `kshell-drive.sh` tries all failed and `set_test_mode(False)` raised.
Nothing on the board said test mode was on, so the cause was hard to see.

## What
1. **Runner: survive signals.** `test/board/run.py` installs handlers for SIGTERM and SIGHUP
   that raise `KeyboardInterrupt`, so the existing `finally` (board close, test mode off) runs.
   If turning test mode off fails, the runner prints one loud last line:
   `TEST MODE IS STILL ON: run 'make board-test-off' (kernel/) when the debug USB port is back`.
   SIGKILL can't be caught: item 2 covers it.
2. **A way to turn it off by hand.** `run.py --test-mode-off` only calls `set_test_mode(False)`
   (which also reboots the board) and exits; `make board-test-off` in `kernel/Makefile` runs it.
3. **Kernel: say it at boot.** When `config_test_mode()` is true, `kernel/main/main.c` prints
   on tty0 (the UART, and the card's terminal) before starting init:
   `Test mode is on: /sd/etc/system.conf is ignored, session = sh (kshell: testmode off)`.
   The debug console gets the same line through `ESP_LOGW`.
4. **Skills.** `.claude/skills/dev/SKILL.md` and `.claude/skills/test/SKILL.md`: after a
   board run that was killed or ended with "TEST MODE IS STILL ON", run `make board-test-off`
   before releasing `TEST.lock`; if that fails too, say so in the report (unattended: in the
   QUEUE_REPORT entry and the Slack message).

## Tests
- Host: none (runner and boot text).
- Board: `BOARD_TEST_ARGS="boot" make board-test`, then `kill -TERM` of `run.py` during a second
  run: the board must come back with the WM (`kshell` → `testmode` says off). `make
  board-test-off` on a board left in test mode by hand (`kshell`, `testmode on`, reset): the
  boot line shows before, the WM after. `boot.t` may need the new line in its expected boot
  output.

## Docs
`test/board/README.md` (Test mode paragraph: signals, `make board-test-off`, the boot line),
`doc/user/kshell.md` (`testmode`: the boot line), `doc/internals/build.md` if it lists the
make targets.

## Needs
Nothing outside the repo.

## Effort
S. Model: Sonnet.
