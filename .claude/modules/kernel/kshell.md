# kshell (kernel shell)

Part of the kernel. See [design.md](../../design.md) for the overview.

- kshell is built into the kernel and is the first thing built.
- It starts as a simple monitor (e.g. showing memory) and grows into a tool for inspecting the kernel (e.g. listing processes).
- It works from any [terminal](terminal.md) and keeps working if the shell or GUI crash.
- The computer boots to `sh` (through `init`); kshell is entered on demand (BOOT button, or sh's `kshell`) on its own virtual TTY.

Related: [shell](../apps/shell.md) (the full shell that follows kshell).

## Direction

kshell is frozen (DECISIONS 2026-12-05): bug fixes and only the small hooks other tasks need. Quoting, PATH, redirection and new commands go to the userland [shell](../apps/shell.md) (milestone 3), which takes the terminal at boot (task 3.8, done); kshell's file commands move to coreutils (3.6). After that kshell is rewritten as a small low-level monitor for debugging and emergencies, depending on as little as possible (milestone 13).

## Rewrite (task 13.1, planned, not started)

Agreed 2026-12-06 (DECISIONS "kshell rewrite"). What follows replaces the Implementation section below once built.

**Purpose.** (1) An emergency shell to recover from problems; (2) a debugger that reads and changes anything in the kernel; (3) a home for temporary feature tests. It is not a process, starts no processes, and while it runs the computer is frozen; on `exit` everything goes on exactly where it stopped.

**Freezing by starvation.** kshell is a kernel task at the top priority (`configMAX_PRIORITIES-1`), pinned to core 0, created at boot with a static stack (entering needs no memory). On entry it wakes two "hog" tasks, one pinned per core, that spin one priority below it: no other task gets CPU time, and no task's state is touched (no `vTaskSuspend`, so no early wake-ups on resume). Interrupts keep running, so the SD card, the graphics card's SPI and I2C still work. On `exit` the hogs block again; timeouts that expired meanwhile fire then.
- Locks held by a frozen task resolve themselves: when kshell blocks on a mutex, FreeRTOS priority inheritance lifts the holder to kshell's priority until it releases it, so file and card commands don't deadlock. While kshell is blocked like this, the core-0 hog keeps everything else frozen.
- The idle tasks starve, so on entry kshell turns the task watchdog's idle check off (`esp_task_wdt_reconfigure`, `idle_core_mask = 0`) and restores it on exit.
- kshell never sleeps while waiting for keys (that would let lower tasks run): it spins on the console.
- Known limit: if the lock holder is itself wedged (stuck in a driver for ever), the command that needs that lock hangs; a reset is the way out (OPEN_QUESTIONS).

**Entry and exit.** `kshell.h` keeps `kshell_init()` (boot: kshell task, hogs, BOOT button) and `kshell_enter()` (`ace_kshell()`, sh's `kshell`, the BOOT button ISR all notify the kshell task; a request while frozen does nothing). `kshell_run(tty)` and the `tty.h` include go away. Entry order: hogs on, watchdog idle check off, UART RX interrupt off, `gpu_terminal_mode()`, alternate screen on (`ESC[?1049h`), banner, command loop. Exit reverses it, then runs the deferred actions.

**Deferred actions.** A process's tasks must run to end, so `kill PID` only records the pid while frozen (`ps` marks it as to be killed); right after the world resumes kshell calls `proc_kill(pid, 137)` for each.

**Polled console (`kshell_con.c`).** No TTY and no UART driver calls: the UART driver's read lock is held by the frozen `tty_uart_rx` task. Entry turns off UART0's RX interrupt (`uart_disable_rx_intr`) and kshell reads and writes the UART FIFO through `hal/uart_ll.h`; exit turns the interrupt back on, so whatever sh had not read yet stays in the driver's ring buffer. Debug-USB input (for `kshell-drive.sh`) is read without waiting from the USB-Serial-JTAG driver's ring buffer (`usb_serial_jtag_read_bytes(..., 0)`); output is mirrored to the debug console in the `ttyN >` format the script reads. Calls: write (`\n` → `\r\n`), printf, read a key, poll for Ctrl-C, and the terminal size (asks with `ESC[18t`, parses `ESC[8;R;Ct`). The `tty_t *tty` parameter of every command goes away.

**TTY_KSHELL removed.** Nothing else writes while kshell is up, so the virtual TTY, `tty_show`/`tty_is_shown`/`tty_wait_shown`, the show lock and the hidden-write waits in `tty.c` and `file_tty.c` go: one TTY again. `ace_tty_is_shown()` stays in the ABI and always returns 1.

**Commands.**
- Kept: memory/debug `ram wram mmap heap tasks`; processes `ps kill` (kill deferred, above); card rescue `mount eject part sd sdr format`; files, read and write: `ls cat catb cd pwd mkdir rm rmdir cp mv write`; `gpu`; `date`; `help`; `exit`.
- `date` can't use `clock_ask()` (it reads a TTY): it becomes `date` (show) and `date YYYY-MM-DD HH:MM[:SS]` (set, through `clock_set()`), provisional (OPEN_QUESTIONS).
- Dropped: running programs (`kshell_run_program`, jobs, `&`). kshell's current directory is its own; no `proc_chdir`.
- New: `edit FILE`, a small nano-like full-screen editor (`kshell_edit.c`): arrows, Home/End, PgUp/PgDn, typing, Backspace, Delete, Enter, Ctrl-S save, Ctrl-Q quit (asks when the text changed). No search, no cut/paste; long lines scroll sideways. Files up to 64 KB, malloc'd on open (the heap lock is a spinlock, never held by a frozen task). A pure-C buffer core, host-tested, under a thin ANSI screen layer.
- New: a `test` help section for temporary feature tests. One `kshell_test_*.c` per test and one row in the command table; removing a test is deleting both.

**Reused as they are:** `kshell_line.c`, `kshell_parse.c`, `kshell_format.c`, `kshell_banner.c`, `kshell_mem.c`, the command and section tables with the generated `help`.

**Board tests** (`test/board/test_kshell.py`): drop `test_runs_programs` and `test_hidden_tty_waits_for_kshell_to_exit`; add a freeze test (a counting program shows no output while kshell is up and goes on from where it stopped), `ls /sd` while a job writes to `/sd` (priority inheritance), an `edit` round trip, and `kill` taking effect on exit.

## Implementation (`kernel/kshell/`, before the rewrite)

- Interface: `kshell_init()` (boot), `kshell_enter()` (any task; programs: `ace_kshell()`), `kshell_run(tty)` (banner, then commands until `exit`).
- Entering (`kshell_enter.c`, task 3.7): kshell is not started at boot. A launcher task (priority 5) waits for requests: `kshell_enter()` or the BOOT button (GPIO 0, falling-edge interrupt; bounces coalesce into one notification). It switches the graphics card to terminal mode (`gpu_terminal_mode`), shows `TTY_KSHELL` (`tty_show`) and spawns kshell as a process from the kernel task, so its parent is the kernel (freed when it ends; never a child of sh). kshell turns the terminal's alternate screen on (`ESC[?1049h`), runs `kshell_run`, and on `exit` turns it off and shows `TTY_UART` again. Programs on `TTY_UART` meanwhile pause at their next write (the TTY holds hidden writes back) and can be killed from kshell. A request while kshell runs does nothing.
- Boot banner: `kshell_banner.c` (pure C, host-tested) draws the Ace of Clubs card and places info lines beside it; `print_banner()` in `kshell.c` gathers them (version from `PROJECT_VER` in `kernel/CMakeLists.txt` via `esp_app_get_description()`, chip, flash size, free/total internal RAM and PSRAM, build date and ESP-IDF version). Shown each time kshell is entered, no command.
- Commands live in a table (name, help section, handler, help text) in `kshell.c`; `help` is generated from it and from the section table (files, disk, memory, process, graphics, system). Adding a command = one handler + one table row.
- Any other word runs a program: `kshell_run_program` resolves it against the current directory (`hello` in `/rom`, or a path like `/rom/hello`) and calls `proc_spawn_file`. No search path; the later shell gets `PATH`. A trailing `&` runs it in the background; ended background jobs are reported before the next prompt.
- `kshell_mem.c` is kshell's view of the address space: a table of the chip's regions (name, range, access) plus the live MMU mappings. Commands ask it before touching memory.
- `kshell_line.c` is kshell's line editor (pure C, host-tested). kshell puts its TTY in raw mode (`tty_set_mode(tty, 0)`) and feeds every byte to `kshell_line_input()`, which echoes and returns the finished line on Enter. Keys: UTF-8 text (via `utf8.h`; Backspace erases a whole character), Backspace/DEL, Ctrl-U, Ctrl-C (drops the line, returns an empty one), Up/Down for the history (16 lines; blank lines and a repeat of the newest are skipped). Other escape sequences are dropped. Editing a recalled line makes it a new line; history entries never change. It moves out into a readline-style library when the shell needs it (DECISIONS.md, TTY structure).
- `kshell_sys.c` holds the system inspection commands (`heap`, `tasks`).
- Ctrl-C during kshell's own output: while kshell runs a command the TTY has no foreground pid and is in raw mode, so Ctrl-C arrives as a plain byte. `kshell_interrupted()` reads pending input without waiting, between lines (`ram`, `catb`, `ls`) or 512-byte blocks (`cat`); on Ctrl-C it prints `^C` and the command stops. Other keys read there are dropped (no type-ahead).
- `kshell_parse.c` (word splitting, hex numbers, ranges), `kshell_format.c` (dump lines, sizes) are plain C, host-tested in `test/`. Paths are resolved against the current directory with `path_resolve` (`kernel/lib/path.c`, shared with the kernel).
- `kshell_files.c` holds the file commands; it uses plain libc (`opendir`, `stat`, `fopen`) on VFS paths and `fs.h` only to mount, eject and format. kshell keeps its own current directory (starts at `/`) and sets its process's to match (`proc_chdir`), so the programs it starts begin there; `/` is fs's root directory, so `ls /` is a plain `opendir("/")`.

### Commands

| Command | What it does |
| --- | --- |
| `ram ADDR` | hex dump of 256 bytes (16 lines of 16) from ADDR |
| `ram START..END` | hex dump from START to END, both included |
| `wram ADDR BYTE...` | write the bytes from ADDR on; silent on success |
| `mmap` | memory map: the chip's regions and what the MMU maps now |
| `heap` | per heap (internal, PSRAM, DMA): total, free, largest free block, minimum ever free, in KB; then the bytes all programs hold (sum of `proc_list`) |
| `sd` | start the SD card and show its info (type, size, name, serial, date, bus clock) |
| `sdr SECTOR` | hex dump of one 512-byte SD card sector; the address column is the offset in the sector |
| `ls [PATH]` | list a directory: date, size or `<DIR>`, name; `ls /` lists the mount points |
| `cat FILE` | print a file as it is |
| `catb FILE` | hex dump of a file (same layout as `ram`; the address column is the offset in the file) |
| `cd [DIR]` / `pwd` | change / show kshell's current directory; `cd` alone goes to `/` |
| `mkdir DIR` | make a directory |
| `rm FILE` | delete a file; a directory is refused (`use rmdir`) |
| `cp FILE NEWFILE` | copy one file, across volumes too. NEWFILE is the full target name (a directory is refused, no `-r`); an existing file asks `Replace ...? (y/N)`. The same file (names equal ignoring ASCII case, as FAT does) is refused. A failed copy removes the partial target |
| `mv PATH NEWPATH` | `rename()` a file or directory on one volume; same target rules as `cp`. FAT's rename never replaces, so after a yes the old target is removed only once rename says EEXIST. A case-only rename (`a.txt` → `A.txt`) asks nothing. Across volumes: "use cp, then rm" |
| `rmdir DIR` | delete an empty directory; a non-empty one gives `directory not empty` (checked first: FatFs would say "permission denied") |
| `write FILE` | create or replace FILE, then read lines (echo, Backspace) until an empty line; each line is written with `\n`. For testing writes |
| `mount` | mount the SD card if it isn't, then list the mounts (path, slot, type, size, free, mode) |
| `eject [-f]` | unmount the SD card; with files open it refuses and says how many, `-f` closes them first. The current directory falls back to `/` if it was on the card |
| `part` | the SD card's partition table: slot, type byte, start, sectors, size, and where it is mounted or why not |
| `format` | show the card, ask `Erase card? (y/N)` (`y`/`yes` only), then one FAT32 partition over the card, and mount it |
| `ps` | the process table: pid, parent, state, PSRAM and RAM bytes, name |
| `kill PID` | stop a process (exit 137); PID in decimal, as `ps` shows it |
| `tasks` | every FreeRTOS task, sorted by name: state, priority, core (or `any`), stack high-water mark (bytes free), CPU % of one core since boot. Needs `CONFIG_FREERTOS_USE_TRACE_FACILITY` and `CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS` (64-bit counter, so it doesn't wrap after 71 min) |
| `gpu [send BYTE...\|demo\|resync\|clock KHZ]` | the graphics card link: state, raw bytes, test picture, resync, SPI clock (see [drivers](drivers.md)) |
| `date` | show the date and time (or `The clock is not set.`), then `clock_ask()` (see [clock](clock.md)): empty line keeps the clock |
| `help [NAME]` | list the sections and their command names; `help SECTION` shows the usage line of each command in it, `help COMMAND` just that one |

- Addresses are raw CPU addresses. Numbers are always hex; `0x` is optional.
- Every address is checked against the region table before it is touched: reading an unmapped address would panic the CPU. A bad address gives `ram: 00000000 is not readable memory (see mmap)` instead. Checks run once per 4 KiB block (regions and MMU pages are 4 KiB aligned).
- Readable: DRAM, IRAM, ROM, RTC RAM, and pages the MMU maps into the external windows (`3C000000`, `42000000`): flash or PSRAM. Writable: DRAM, RTC RAM, mapped PSRAM. The cache memory (I-cache at the bottom of IRAM, D-cache at the top of DRAM) is refused: reads give zeros, and writes would corrupt the cache.
- Reads always load the aligned 32-bit word and pick the byte, because the instruction buses (ROM, IRAM, flash code) fault on byte loads.
- The MMU lookup uses `mmu_hal_vaddr_to_paddr()` directly: `esp_mmu_vaddr_to_paddr()` logs an error for every unmapped page. The S3 has one MMU table for both windows, so the same offset in `3C…` and `42…` shows the same memory.
- `wram` parses all bytes before writing any, so a typo writes nothing.
- `sd` on a mounted card shows its info without restarting it (restarting under FatFs is unsafe).
- Dump line: `3FC88000  48 65 6C 6C 6F 00 ...  |Hello...|` (address, 16 bytes in two groups of 8, text with `.` for non-printable). An unaligned start begins exactly at that address.
