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
- Last done: fix-up of known bugs (2026-12-06; DECISIONS "Fix-up of known bugs"): no more panic on a broken pipe inside `fflush`; `env -i` gives an empty `environ`, not NULL; `mkdir` of a mount point is EEXIST (`mkdir -p /sd/...` works); a file being written can be opened for reading (`tail -f`, `cat`), via one shared VFS fd per path (`file_vfs.c`); 16 open files per SD partition; `perror` writes to the process's stderr; `fdtest` refuses a read-only directory instead of crashing; `tty_usb_rx` stack 4096; programs stripped of `.xt.prop`/`.xt.lit` (`lua` 276 → 172 KB); neatvi arrow keys. Battery: 400 passed, 2 failed (UART garbling, both pass on rerun). Before that: task 10.1, I2C bus: new driver `drivers/i2c` (one bus, an address per call, one lock per transaction), the DS1307 on top of it; programs get `<ace/i2c.h>` (`ace_i2c_transfer`, `ace_i2c_scan`; 0x68, the clock, refused with EACCES) and the `i2c` command (`scan`, `read`, `write`) (2026-12-06; DECISIONS "I2C bus", `drivers.md` "I2C bus driver", `test/board/i2c.t`). Before that: task 7.1, settings: one INI file, `/rom/etc/system.conf` (built-in, read-only) under `/sd/etc/system.conf` (the user's), merged per key; new kernel module `config`, `<ace/config.h>` (`ace_config_has/get/set/unset/entry`), the `config` command, Lua `ace.config_*`. Nothing applies a setting yet (2026-12-06; DECISIONS "Config storage", `modules/kernel/config.md`, `test/board/config.t`). Before that: task 6.4, `poll()` and `select()` on pipes, terminals and queues (other kinds always ready), woken by a nudge on every change (task notifications; the TTY driver through a change hook), Ctrl-C and kill still reach them; Lua `posix.poll`, neatvi's `poll` restored, `mq recv` on several queues. Sockets plug in with 8.8, so the 6.4 box stays open (2026-12-06; DECISIONS "poll and select", `files.md` "Waiting on several files", `test/board/poll.t`, `/rom/tests/polltest` ~75 checks). Before that: task 6.3, IPC: POSIX message queues (`<mqueue.h>`, an `mqd_t` is an fd), names listed in `/mq`, freed on the last close, the `mq` command and Lua `posix.mq_*`; new kernel module `ipc` (2026-12-06; DECISIONS "IPC message queues", `ipc.md`, `test/board/ipc.t`, `/rom/tests/mqtest` ~75 checks). Before that: task 6.2, threads: a pthreads subset and C11 `<threads.h>`, 8 threads per process and 64 in all; `exit()`, a fault or a kill in any thread ends them all (busy siblings are deleted after 2 s); `ace_proc_info.threads`, kshell `ps` column THR (2026-12-06; DECISIONS "Threads", `processes.md` "Threads", `test/board/threads.t`, `/rom/tests/threadtest` 180 checks). Before that: task 6.1, crash isolation: a CPU fault in a program ends only that process (139/132/135/136, sh names it; details on the debug console), faults in kernel code still panic (2026-12-06; DECISIONS, `processes.md` "Crash isolation", `test/board/crash.t`). Earlier: Lua `posix`/`ace` modules, the repository reorganized, task 5.1.

## Next
- Roadmap: `.claude/TASKS.md`. Milestone 4 done (ABI v1 documented in `.claude/modules/kernel/syscalls.md`, still a draft: when to freeze it is in OPEN_QUESTIONS). Open: 1.5, 1.6 (milestone 1); 3.5, 3.6 (shell); 6.4 (sockets only, with 8.8); 8.1 (Wi-Fi) planned, not started: plan and `ace_wifi_*` interface in `networking.md`. 13.1 (kshell rewrite) planned, not started: stop-the-world monitor, design in `kshell.md` "Rewrite" (DECISIONS 2026-12-06). 5.2 (Lua bindings) waits for 9.0/11 (I2C is ready). 10.2 (external I/O port) open. kshell is frozen (DECISIONS 2026-12-05).
- Ask Andre to try on the real keyboard and screen: `vi` (Esc and arrow keys, new, over the UART with the 20 ms escape wait, the size after a font/resolution change, long and wrapped lines); the BOOT button (enter kshell during `sh`, and while a program draws in graphics mode); the alternate screen when kshell is entered.

## Not checked on the board
- Needs a file copied to the card: a program run from `/sd`; a Lua module from `/sd/lib/lua/` (`make -C sdk/example`, copy `build/hellomod.so`).
- `ace_fs_format` from a program; `ace_tty_is_shown` returning 0 (kshell on screen while the program runs).
- Eject refused with files open, from kshell; non-ASCII file names (kshell; sh's completion).
- sh editor: `VMIN`=0 reads, wide (wrapped) lines redraw wrongly.
- `mv` to another writable volume; big directories; `xargs -P`; a resize while `vi` runs.

## Seen, not fixed
- **UART input garbling** (likely wiring/CH340, worth a look at the bench): a long gap-free burst reads as `0xe1` bytes after ~200 bytes (`test_long_burst_input`); long typed lines now and then get one wrong byte. It explains the "99-character name" failures in `fs.t:88` (a typed `a` arrived as `e`) and one-off failures elsewhere (`poll.t:30` once on 2026-12-06); they pass on rerun.
- `du` and `rm -r` stop at 13 levels (16 fds per process). See OPEN_QUESTIONS.
- Three busy processes each used ~4.3 s of CPU for work that takes ~3.4 s alone (likely PSRAM/cache contention between cores).
- Seen once, not reproduced: a boot that asked for the date (DS1307 read as not set).

## Notes
- Board test battery: `make board-test` (in `kernel/`, ~3 minutes; `BOARD_TEST_ARGS="sh vi"` for some files). Rerun it after kernel or userland changes; `test/board/README.md`.
- Board tests: `kernel/tools/kshell-drive.sh "cmd" "cmd2@3"` types into the shown TTY (sh at boot; `kshell` enters kshell) through the debug USB port and prints the `ttyN <`/`>` mirror lines.
- Test programs live in `/rom/tests` (`programs/tests/`): `hello`, `count`, `upper`, `leak`, `fdtest` (50 checks), `pipetest` (41), `acetest` (43; `eject gpu`: 53), `winsize`, `crash` (one CPU fault per mode, `crash.t`), `threadtest` (180; modes for `threads.t`), `mqtest` (~75; modes `child`, `stdin`, `crash`, `fill`), `dltest` (23), `dltest.lua` (12), module `luamod.so`. Rerun them after kernel changes.
