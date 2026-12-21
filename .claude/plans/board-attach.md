# Plan 16.69: attach to the running board without resetting it

## Goal
From the PC, run sh or kshell commands on a board that is already running (`ps`, `heap`,
`tasks`, `memwatch`) without resetting it, so a live fault (16.52, 18.11.3) can be inspected.

## Decisions
DECISIONS "Attach over the debug USB port (16.69)". The debug USB port (native USB) first,
through the existing `kernel/tools/kshell-drive.sh`. The UART tool is written only if the debug
USB port also resets the board.

## Facts (checked)
- `kernel/tools/kshell-drive.sh`: finds `/dev/serial/by-id/usb-Espressif_*`,
  `stty -F port raw -echo`, `cat port > log &`, types each command followed by CR
  (sh's input over the debug USB, `CONFIG_TTY_USB_INPUT`). It prints the `tty0 <`/`>` and
  `con <`/`>` mirror lines from the log. It never touches DTR/RTS itself. Whether the open made
  by `stty`/`cat` resets the chip is not known.
- The UART (CH340/CH343) resets on open from pyserial: `test/board/run.py:186`, TASK_NOTES
  18.11.3.
- kshell is entered with the `kshell` command from sh (or the BOOT button). It freezes the
  computer while it runs (`modules/kernel/kshell.md`).

## Steps
1. Smoke test (stop point). With the board running for a few minutes and the WM up:
   a. Note the uptime from a source that survives no reset: the WM clock's uptime, or `ps`'s
      times, or `cat /proc/...`. Find what the system offers (`doc/user/apps/shell/ps.md`,
      `grep -rn uptime doc/`); the boot banner in the debug log is the fallback signal (no new
      boot banner = no reset).
   b. Run `kernel/tools/kshell-drive.sh -l LOG "ps"` (LOG in the session's scratch folder) three times.
      Check after each: no boot banner in the log, uptime keeps growing, the WM's windows are
      still open.
   c. Also check `make monitor` (idf.py monitor resets on open by default: note it in the doc).
   Report to Andre. If the port resets the board: stop, write the finding under 16.69 in
   `TASK_NOTES.md`, and leave the UART variant for a new plan.
2. `kernel/tools/attach.sh` (bash, like `kshell-drive.sh`; reuse it, don't copy it):
   `attach.sh [-k] [-l LOG] [COMMAND[@SECONDS]...]`. Without `-k`: the commands go to sh.
   With `-k`: it types `kshell` first, then the commands, then kshell's leave command (check
   `modules/kernel/kshell.md` for it), so the computer is not left frozen. Default commands
   with none given: `ps`, then `memwatch` or `heap` (pick what exists in sh; `heap` and `tasks`
   are kshell's). If `kshell-drive.sh` only needs a small option for this (e.g. printing only
   the mirror lines), add it there instead of a second script. Choose the smaller result.
3. Usage line on no arguments with `-h`, as `kshell-drive.sh` does. Clear error when no
   Espressif port exists.
4. Docs: `doc/internals/` or `doc/developer/` page that describes the host tools (find it with
   `grep -rl kshell-drive doc/`; if none, `test/board/README.md`'s tools section): attaching to
   a live board, which port, which commands, and that `make monitor` and the UART runner
   reset it. `STATUS.md` "Notes": one line pointing to `attach.sh`. TASK_NOTES 18.11.3's "next
   time" steps: point to `attach.sh -k`.

## Tests
- `bash -n` and `shellcheck` if installed (don't install it).
- By hand on the board (the smoke test's procedure, with `attach.sh` and with `attach.sh -k`):
  no reset, kshell left afterwards (the WM clock keeps running). Add it to `COVERAGE.md`
  "Checks by hand".
