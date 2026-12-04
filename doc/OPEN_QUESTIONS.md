# Open questions

Provisional choices made in code or tests, waiting for a decision.

- **CR LF from the terminal.** CR and LF each end a line, so a terminal that sends CR LF produces an extra empty line (same as Linux). Alternative: ignore LF right after CR. Lives in `src/kernel/drivers/tty/tty_ldisc.c` (`canonical_input`), test `test_cr_and_lf_both_end_a_line`.
- **Non-ASCII input in canonical mode.** Bytes ≥ 0x80 (so UTF-8) and control characters other than the editing keys are ignored, which keeps Backspace simple (one byte = one column). Lives in `tty_ldisc.c` (`canonical_input`), test `test_control_chars_and_non_ascii_are_ignored`.
- **Input queue full.** A finished line that doesn't fit the 1 KiB queue is dropped whole, with a bell and a warning log; in raw mode, each byte that doesn't fit is dropped. Lives in `tty.c` (`ldisc_deliver`) and `tty_ldisc.c` (`deliver`), test `test_full_queue_drops_line_and_rings`.
- **Output translation in raw mode.** `tty_write` always sends `\n` as `\r\n`, even in raw mode (Linux lets raw programs turn that off). Lives in `tty.c` (`tty_write`).
- **Bell with echo off.** The bell (line full, queue full) still sounds when echo is off. Lives in `tty_ldisc.c` (`bell`).
- **Long dumps can't be stopped.** `ram` has no size limit and there's no Ctrl-C yet, so `ram 3FC88000..3FCFFFFF` prints for minutes. Provisional: no limit. Lives in `src/kernel/kshell/kshell.c` (`cmd_ram`).
- **kshell history details.** 16 entries; blank lines and a repeat of the newest are not stored; editing a recalled line makes it a new line (history entries never change, unlike bash); Up at the oldest and Down at the new line ring the bell. No Left/Right cursor movement yet. Lives in `src/kernel/kshell/kshell_line.c`, tests `test_line_*` in `test/test_kshell.c`.
- **`sdr` dumps the whole sector** (32 lines), which scrolls past a 24-line screen. Alternative: `sdr SECTOR [START..END]` for part of it. Lives in `src/kernel/kshell/kshell.c` (`cmd_sdr`).
- **`sdr` needs `sd` first** instead of starting the card itself, so a card swap is always explicit. Lives in `kshell.c` (`cmd_sdr`).
- **`wram` is silent on success** (Unix rule of silence); it logs the write on the debug console. Lives in `kshell.c` (`cmd_wram`).
