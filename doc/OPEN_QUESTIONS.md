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
- **A FAT partition that fails to mount keeps its name.** If slot 1 is corrupt and slot 2 mounts, slot 2 is `/sd2` and there is no `/sd`. Alternative: names only for partitions that mount. Lives in `src/kernel/fs/fs.c` (`fs_mount_sd`).
- **GPT and exFAT cards are not read.** A GPT card shows as one non-FAT slot (type EE); exFAT is off in ESP-IDF's FatFs (it would need `FF_FS_EXFAT` and 64-bit LBA). Lives in `src/kernel/fs/fs_mbr.c`, test `test_non_fat_slots_are_skipped`.
- **Files with no date.** FAT dates start in 1980; a file written without a clock has date 0, which `ls` shows blank. With the clock unset (no DS1307, or the date skipped at boot), files kshell writes get 1980-01-01 plus the time since boot. Lives in `src/kernel/kshell/kshell_files.c` (`print_entry`).
- **Clock set when the chip write fails.** `clock_ask()` sets the system clock first; if writing the DS1307 then fails (or there is no chip), it says the time is lost at power-off, but the system clock keeps the new time. Alternative: change nothing. Lives in `src/kernel/clock/clock.c` (`ask_and_set`).
- **Clock prompts and CR LF.** The date/time prompts read lines in the TTY's canonical mode, so a terminal sending CR LF gives an extra empty line, which cancels the time prompt (see "CR LF from the terminal"). Lives in `src/kernel/clock/clock.c` (`read_answer`).
- **`date` always asks.** `date` shows the time then asks for a new one (Enter keeps it); there's no `date` that only shows, and no `date YYYY-MM-DD HH:MM` in one line. Lives in `src/kernel/kshell/kshell.c` (`cmd_date`).
- **`format` prompt reads its own answer.** It accepts `y`/`yes` (any case); a terminal sending CR LF leaves the LF for kshell, which shows one extra prompt. Lives in `kshell_files.c` (`ask_yes`).
- **`format` on very small cards.** FAT32 needs about 65525 clusters; smaller cards (under ~32 MB) get "too small for FAT32" instead of falling back to FAT16. Lives in `src/kernel/fs/fs.c` (`fs_format_sd`).
- **`write` CR LF handling.** `write` and the `format` prompt read lines with `read_line()`, which skips an LF right after a CR so a CR LF terminal doesn't end `write` early. kshell's own line editor still treats both as Enter. Lives in `src/kernel/kshell/kshell_files.c` (`read_line`).
- **ROM file names.** At most 31 characters, and no `"` or `\` (they would break the generated C); a longer or bad name fails the build. Lives in `src/main/CMakeLists.txt` (ROM disk section) and `FS_ROM_NAME_MAX` in `src/kernel/fs/fs_rom_dir.h`.
