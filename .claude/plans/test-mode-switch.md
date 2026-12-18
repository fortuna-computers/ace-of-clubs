# 16.55 The board runner switches test mode reliably

## Goal

`make board-test`, `make board-test-off` and the queue's board check
(`.claude/skills/dev/queue.sh` `board_check`, which runs `make
board-test-off`) fail again and again with "can't turn test mode on/off
(kshell over the debug USB port)". Every queue item that needs the board
then skips (queue of 2026-12-18; also `baea37e`, `dfc1111`).

Cause, from the transcripts: `set_test_mode` (`test/board/run.py:631`) runs
`kernel/tools/kshell-drive.sh` and accepts only the exact text "test mode
will be on after the next reset" in the debug USB log. That log loses and
mixes up bytes (worst in normal mode, with the WM running). The log shows
kshell received `testmode on`: the command works, the confirmation gets lost.
Other tries "timed out": the bash script hangs writing to the debug port
while it is gone (it re-enumerates on every reset).

## Decisions

DECISIONS "Test mode switch confirmed on the UART (16.55)". What the code
needs:

- The proof is the UART boot line `Test mode is on: /sd/etc/system.conf is
  ignored, ...` (`kernel/main/main.c:99`, printed on tty0 at every boot in
  test mode, before init starts). The UART's board-to-host direction is clean
  (garbling is host to board only: `test/board/README.md` "Typing").
- kshell is driven through the runner's own debug `Port`
  (`Board.debug`, `run.py:164`, already reopened after each reset), not
  through `kshell-drive.sh`. `kshell-drive.sh` stays for hand use.

## Steps

1. **`Port.write(data)`** in `run.py`: write to the open port with a
   `write_timeout` of 2 s; if the port is gone (`ser is None`), wait up to
   15 s for the reader thread to reopen it, then 1 s more to settle; raise
   `TestFailure("debug USB port not back")` after that. Never blocks forever.
2. **`Board.send_kshell(commands)`**: for each command, `debug.write(cmd +
   "\r")` and sleep 1 s (the same sequence and pacing as today:
   `kshell`, `testmode on|off`, `exit`). No reading of the debug log.
3. **`Board.test_mode_shown()`**: True if the UART text between the last
   boot (`boot_at`) and the prompt contains `Test mode is on:`.
4. **`Board.set_test_mode(on)`**: up to 3 tries: `send_kshell(...)`, then
   `reset()` (UART RTS, waits for the prompt), then check
   `test_mode_shown() == on`. Done when it matches; after 3 misses raise
   `TestFailure` naming what the last boot showed (the boot lines up to the
   prompt, cleaned).
5. **`main()`**: create `Board` first (opening the UART resets the board, as
   now), then `board.set_test_mode(True)`, run the battery, and in the
   `finally` `board.set_test_mode(False)` before `board.close()` (the off
   path's reset replaces today's `reboot@3`). `--test-mode-off`: create
   `Board`, if `test_mode_shown()` is already False after its boot, stop
   (nothing to do), else `set_test_mode(False)`; exit status and the
   `STILL_ON` message as today. Remove the old module-level `set_test_mode`.
   Assumption to check first: in normal mode (session = wm) sh still reads
   tty0 on the UART, so `after_boot` finds a prompt there (kshell-drive's
   first command, `kshell`, is typed to that sh). If it does not, give
   `reset()` a mode that waits only for init's start (the `proc: 1 init
   started` line is on the debug log; on the UART use the end of the boot
   lines) and skip `sync()` in normal mode.
6. **Docs**: `test/board/README.md` (how test mode is switched and
   confirmed); `doc/` pages that describe `board-test-off` (grep
   `board-test-off doc/`); the `.claude/skills/dev/SKILL.md` "Hand drives in
   test mode" line keeps `kshell-drive.sh` (unchanged).

## Tests

No host test exists for `run.py`'s board side; test on the board:

1. `make board-test-off` with the board in normal mode: exits 0 (nothing
   to do), under 30 s.
2. `BOARD_TEST_ARGS="sh" make board-test`: test mode turns on (the run log
   shows the boot line), `sh.t` runs, test mode turns off at the end; then
   `make board-test-off` says nothing to do. Note: `sh.t` may fail its setup
   until 16.54 lands (sh's echo); that is not this task's failure: check only
   the switch, and run `BOARD_TEST_ARGS="i2c"` or another short file if
   needed to see a full pass.
3. Five times in a row: `make board-test-off` after leaving test mode on by
   hand (`kernel/tools/kshell-drive.sh kshell@1 "testmode on@1" exit@1
   reboot@3`): each turns it off on the first or second try. Report the
   number of tries in the commit message.
4. Kill a run with Ctrl-C in the middle: the `finally` turns test mode off.
5. The queue's board check: run `board_check` from `queue.sh` once by hand
   (or `make board-test-off`, which it calls): answers.

## Open

- Why the debug USB log loses bytes is not investigated (likely the
  USB-Serial-JTAG console's buffer while the WM logs a lot). It no longer
  matters for the runner; kshell-drive's output is still unreliable for
  hand use.
