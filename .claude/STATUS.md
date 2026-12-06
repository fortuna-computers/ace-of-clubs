# Status

Short on purpose: it is read at the start of every session. Finished roadmap
sections are in `.claude/DONE.md`; the details of each piece of work are in
its commit message and its module file (`.claude/modules/`). `doc/FEATURES.md`
lists features but is not kept up to date for now. Add only what the next
session needs.

## Where we are
- Firmware boots to `init` → `sh` on the UART terminal (graphics card's terminal on screen); kshell on demand (BOOT button or `kshell`). Programs are ELF files from `/rom` or `/sd`, one process each, with their own memory, fds, environment and current directory.
- Userland: `sh` (line editor, pipes, aliases, `.shrc`), ~40 sbase tools, `vi` (neatvi), Lua 5.5.1 with C modules (`require` of `.so` through the kernel's `dlopen`).
- Program SDK in `sdk/` (programs and Lua C modules, make and CMake).
- Source: kernel (ESP-IDF project; `make` here) in `kernel/`, `/rom`'s programs in `programs/`, Claude's notes in `.claude/`, human docs in `doc/` (DECISIONS 2026-12-06, Repository layout).
- Last done: task 10.1, I2C bus: new driver `drivers/i2c` (one bus, an address per call, one lock per transaction), the DS1307 on top of it; programs get `<ace/i2c.h>` (`ace_i2c_transfer`, `ace_i2c_scan`; 0x68, the clock, refused with EACCES) and the `i2c` command (`scan`, `read`, `write`) (2026-12-06; DECISIONS "I2C bus", `drivers.md` "I2C bus driver", `test/board/i2c.t`). Before that: task 7.1, settings: one INI file, `/rom/etc/system.conf` (built-in, read-only) under `/sd/etc/system.conf` (the user's), merged per key; new kernel module `config`, `<ace/config.h>` (`ace_config_has/get/set/unset/entry`), the `config` command, Lua `ace.config_*`. Nothing applies a setting yet (2026-12-06; DECISIONS "Config storage", `modules/kernel/config.md`, `test/board/config.t`). Before that: task 6.4, `poll()` and `select()` on pipes, terminals and queues (other kinds always ready), woken by a nudge on every change (task notifications; the TTY driver through a change hook), Ctrl-C and kill still reach them; Lua `posix.poll`, neatvi's `poll` restored, `mq recv` on several queues. Sockets plug in with 8.8, so the 6.4 box stays open (2026-12-06; DECISIONS "poll and select", `files.md` "Waiting on several files", `test/board/poll.t`, `/rom/tests/polltest` ~75 checks). Before that: task 6.3, IPC: POSIX message queues (`<mqueue.h>`, an `mqd_t` is an fd), names listed in `/mq`, freed on the last close, the `mq` command and Lua `posix.mq_*`; new kernel module `ipc` (2026-12-06; DECISIONS "IPC message queues", `ipc.md`, `test/board/ipc.t`, `/rom/tests/mqtest` ~75 checks). Before that: task 6.2, threads: a pthreads subset and C11 `<threads.h>`, 8 threads per process and 64 in all; `exit()`, a fault or a kill in any thread ends them all (busy siblings are deleted after 2 s); `ace_proc_info.threads`, kshell `ps` column THR (2026-12-06; DECISIONS "Threads", `processes.md` "Threads", `test/board/threads.t`, `/rom/tests/threadtest` 180 checks). Before that: task 6.1, crash isolation: a CPU fault in a program ends only that process (139/132/135/136, sh names it; details on the debug console), faults in kernel code still panic (2026-12-06; DECISIONS, `processes.md` "Crash isolation", `test/board/crash.t`). Earlier: Lua `posix`/`ace` modules, the repository reorganized, task 5.1.

## Next
- Roadmap: `.claude/TASKS.md`. Milestone 4 done (ABI v1 documented in `.claude/modules/kernel/syscalls.md`, still a draft: when to freeze it is in OPEN_QUESTIONS). Open: 1.5, 1.6 (milestone 1); 3.5, 3.6 (shell); 6.4 (sockets only, with 8.8); 8.1 (Wi-Fi) planned, not started: plan and `ace_wifi_*` interface in `networking.md`. 13.1 (kshell rewrite) planned, not started: stop-the-world monitor, design in `kshell.md` "Rewrite" (DECISIONS 2026-12-06). 5.2 (Lua bindings) waits for 9.0/11 (I2C is ready). 10.2 (external I/O port) open. kshell is frozen (DECISIONS 2026-12-05).
- Ask Andre to try on the real keyboard and screen: `vi` (Esc and arrow keys over the UART with the 20 ms escape wait, the size after a font/resolution change, long and wrapped lines); the BOOT button (enter kshell during `sh`, and while a program draws in graphics mode); the alternate screen when kshell is entered.

## Not checked on the board
- Needs a file copied to the card: a program run from `/sd`; a Lua module from `/sd/lib/lua/` (`make -C sdk/example`, copy `build/hellomod.so`).
- `ace_fs_format` from a program; `ace_tty_is_shown` returning 0 (kshell on screen while the program runs).
- Eject refused with files open, from kshell; non-ASCII file names (kshell; sh's completion).
- sh editor: `VMIN`=0 reads, wide (wrapped) lines redraw wrongly.
- `mv` to another writable volume; big directories; `xargs -P`; `tail -f` on a growing file; a resize while `vi` runs.

## Seen, not fixed
- **Panic on a broken pipe inside `fflush`** (full battery 2026-12-06, after 7.1; file not identified, likely `sbase.t` or `programs.t`): `stream_write` → `proc_pipe_broken` → `end_self` → `proc_close_streams` `fclose`s the stream whose flush is still running; its lock is held, so `_lock_close` asserts (`proc_stream.c:55`, `proc.c:377`, `proc_stream.c:384`). Fix: don't end the process from inside the stream write (fail the write with EPIPE and end on return), or skip closing the stream being flushed. Battery that run: 373 passed, 8 failed (the panic, `test_kshell` setup, `tail -f` and the busy file, the long burst, and the older ones above).
- Found by the board battery (2026-12-06; `make board-test`: 307 passed, 6 failed; after 6.1: 317 passed, the 4 below plus a one-off `test_kshell` setup failure; after 6.2: 333 passed, the 4 below; one run saw a flipped bit in `test_long_burst_input`, as below; after 6.3: 347 passed, the 4 below plus the crash below; after 6.4: 354 passed, the crash, `fs.t`'s 2, the 2 open-for-writing ones, and UART garbling in 2 long Lua lines (`ipc.t:48`, `threads.t:25`), see below; after 10.1: 396 passed, the crash, `fs.t`'s 2, the 2 open-for-writing ones, and the 99-character name in `fs.t:88` again):
  - **Crash since 6.2:** a broken pipe found while flushing stdout (`env NO_COLOR=1 ls /rom/tests | head -n 1`, `sbase.t:261`) panics: `assert failed: _lock_close locks.c:112`. `stream_write` → `proc_pipe_broken` → `end_self` → `proc_close_streams` → `fclose`, which deletes the stream's newlib lock while the dying task itself holds it (taken by `fflush`). 6.2 gave streams their lock back (`proc_stream.c`); `__fsetlocking(BYCALLER)` stops taking it but not `fclose` deleting it. Seen 2 of 2 runs after 6.3 (`ls /rom/tests` has one more line); not fixed, Andre to decide.
  - `env -i printenv` faults (now ends with 139 instead of crashing the chip; `sbase.t` passes only because `wc` gets no lines): a program started with an empty environment gets `environ == NULL` (should be an empty, NULL-terminated array). `sbase.t`.
  - `mkdir("/sd")` (a mount point) fails with EINVAL instead of EEXIST, so `mkdir -p /sd/...` always fails. `fs.t`.
  - A file another process has open for writing can't be opened (`tail -f` of a growing file, `cat` of a file being written): see OPEN_QUESTIONS.
  - **UART input garbling is now frequent:** a long gap-free burst reads as `0xe1` bytes after ~200 bytes (`test_long_burst_input` failed 4 of 7 runs on 2026-12-06, also on the firmware before 6.4, so not software from 6.4); long paced lines got a stray byte too (`ipc.t:48`, `threads.t:25` in one full run; passed on rerun). Likely the wiring/CH340 side; worth a look at the bench.
  - Seen once each, not reproduced: a boot that asked for the date (DS1307 read as not set); writing a 99-character file name failed in `fs.t` (twice now, 2026-12-06).
- neatvi has no arrow keys (upstream reads no `ESC [` sequences): use `hjkl`.
- newlib's `perror` writes to ESP-IDF's fd 2, not the process's stderr: its message is lost. Fix: a kernel `perror` in `symbols.txt`.
- `fdtest` run in a read-only directory crashes the chip (`fputs` on a NULL `FILE *`; the fault is inside newlib, not ROM, so it still panics by design, DECISIONS 2026-12-06 crash isolation).
- Each SD partition allows only 4 open files; `du` and `rm -r` stop at 13 levels (fd limit). See OPEN_QUESTIONS.
- `tty_usb_rx` has only ~500 bytes of stack free.
- Three busy processes each used ~4.3 s of CPU for work that takes ~3.4 s alone (likely PSRAM/cache contention between cores).
- `.xt.prop` sections (Xtensa property tables) survive `strip`: ~35% of every program (100 KB of `lua`'s 276 KB). Removing them may shrink `/rom` and PSRAM per process; not asked for yet.
- Entering kshell makes `ESC[8;32;87t` (a window-size report) arrive on the UART: the graphics card's terminal answering the mode switch.

## Notes
- Board test battery: `make board-test` (in `kernel/`, ~3 minutes; `BOARD_TEST_ARGS="sh vi"` for some files). Rerun it after kernel or userland changes; `test/board/README.md`.
- Board tests: `kernel/tools/kshell-drive.sh "cmd" "cmd2@3"` types into the shown TTY (sh at boot; `kshell` enters kshell) through the debug USB port and prints the `ttyN <`/`>` mirror lines.
- Test programs live in `/rom/tests` (`programs/tests/`): `hello`, `count`, `upper`, `leak`, `fdtest` (50 checks), `pipetest` (41), `acetest` (43; `eject gpu`: 53), `winsize`, `crash` (one CPU fault per mode, `crash.t`), `threadtest` (180; modes for `threads.t`), `mqtest` (~75; modes `child`, `stdin`, `crash`, `fill`), `dltest` (23), `dltest.lua` (12), module `luamod.so`. Rerun them after kernel changes.
