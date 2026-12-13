# kshell (kernel shell)

Part of the kernel. See [design.md](../../design.md) for the overview.

- kshell is built into the kernel: a monitor that freezes the computer while it runs.
- It talks to the serial terminal (UART0) itself, without the [terminal](terminal.md) layer, so it keeps working when the shell or the TTY have failed.
- The computer boots to `sh` (through `init`); kshell is entered on demand (BOOT button, sh's `kshell`, `ace_kshell()`), and its `exit` lets everything go on.

Related: [shell](../apps/shell.md) (the full shell that follows kshell).

## Direction

kshell is an emergency shell, a kernel debugger and a home for temporary feature tests (task 13.1, DECISIONS "kshell rewrite"). The everyday shell is `sh`; kshell stays small and depends on as little as possible. It is not a process and starts no programs.

## Implementation (`kernel/kshell/`)

**Interface** (`kshell.h`): `kshell_init()` at boot (the kshell task, the hogs, the BOOT button) and `kshell_enter()` (programs' `ace_kshell()`, sh's `kshell`; the BOOT button ISR notifies the task directly). A request while kshell runs is dropped.

**Freezing by starvation** (`kshell_freeze.c`). kshell is a kernel task at `configMAX_PRIORITIES-1` (24), pinned to core 0, created at boot with a static 8 KB stack (entering needs no memory; ~4 KB stay free). On a request it wakes two hog tasks (`kshell_hog0`/`1`, priority 23, one pinned per core, static stacks) that spin while `frozen` is set: no other task gets CPU time and none is suspended or touched, so on exit each goes on where it stopped (a `sleep` that ran out meanwhile ends at once; nothing catches up). kshell waits until the other core's hog spins; its own core's hog runs only when kshell blocks.
- Interrupts keep running (SD, the graphics card's SPI, I2C, the USB console).
- Locks held by frozen tasks: when kshell blocks on one, priority inheritance lifts the holder above the hogs until it lets go (tested: `ls` on the card while `tee` writes there). If the holder is itself wedged, the command hangs (OPEN_QUESTIONS).
- The task watchdog's idle check is off while frozen (`esp_task_wdt_reconfigure`, `idle_core_mask` 0) and back on (from `CONFIG_ESP_TASK_WDT_CHECK_IDLE_TASK_CPU0/1`) on exit.
- Session order: hogs on, watchdog idle check off, console taken, `gpu_terminal_mode()`, alternate screen on, banner and commands; then alternate screen off, console given back, hogs off, watchdog on, stale requests dropped, deferred kills.
- **Deferred kills.** A process's tasks must run to stop, so `kill` only records the pid; `kshell_apply_kills()` calls `proc_kill(pid, 137)` for each once the world runs again. A busy process (no terminal or pipe I/O) is stopped by force after proc's 2 s wait; kshell takes new requests meanwhile.

**Polled console** (`kshell_con.c`). No TTY and no UART driver calls (the driver's reader is frozen). `kshell_con_start()` turns UART0's RX interrupt off (`uart_disable_rx_intr`; what sh had not read stays in the driver's buffer) and writes UART0's FIFO directly (`hal/uart_ll.h`, spinning while it is full); `kshell_con_stop()` waits for the FIFO to drain and turns the interrupt back on. Input: UART0's RX FIFO, then the debug USB driver's ring buffer without waiting (`usb_serial_jtag_read_bytes(..., 0)`, `CONFIG_TTY_USB_INPUT`), so `kshell-drive.sh` works. Waiting for a key spins.
- Calls: `kshell_write` (`\n` → `\r\n`), `kshell_print`, `kshell_getc`/`kshell_getc_timeout`, `kshell_interrupted` (Ctrl-C between lines of long output; other keys read there are dropped), `kshell_con_size`.
- An ESC is followed by the rest of its sequence (20 ms per byte at most) and handed out one byte per call, so keys arrive whole. Size reports (`ESC[8;R;Ct`, `kshell_parse_size_report`) are taken out and update the size; entry starts from the TTY's last known size and asks the terminal (`ESC[18t`).
- Mirror: what kshell writes and reads is logged on the debug console as `kshell: con > "..."` / `con < "..."` lines (input gathered, flushed before waiting and with each output line).

**Session** (`kshell.c`, `kshell_session()`): banner, then lines from `kshell_line.c` (fed by `kshell_getc`) run through the command table until `exit`. Unknown words: `NAME: no such command (try help)`. History and current directory stay between sessions.

**Commands.** A table (name, help section, handler, help text) in `kshell.c`; `help` is generated from it and from the section table (files, disk, memory, process, graphics, system, test). Adding a command = one handler + one table row. Handlers take `(argc, argv)`.
- `kshell_files.c`: file and card commands with plain libc on VFS paths (kshell is a kernel task: the ESP-IDF VFS directly, not the per-process fd layer), `fs.h` only to mount, eject, format. kshell's current directory is its own (starts at `/`); paths through `path_resolve`.
- `kshell_proc.c`: `ps`, deferred `kill`, `kshell_apply_kills`. `kshell_sys.c`: `heap`, `tasks`. `kshell_gpu.c`: `gpu`. `kshell_mem.c`: the region table and MMU lookups behind `ram`/`wram`/`mmap`.
- Pure C, host-tested (`make test`): `kshell_line.c`, `kshell_parse.c` (words, hex, ranges, size reports, `date`'s arguments), `kshell_format.c`, `kshell_banner.c`, `kshell_edbuf.c`.

**`edit FILE`** (`kshell_edit.c` over `kshell_edbuf.c`). A nano-like full-screen editor: text rows above, a reverse-video status line below (path, `(changed)`, line L/N, column, key help; messages replace it until the next key). Keys: arrows, Home/End (`ESC[H`/`F`, `ESC[1~`/`4~`, `7~`/`8~`), PgUp/PgDn (a screenful less one line), typing (UTF-8 through `utf8_feed`), Tab, Backspace (joins lines), Delete, Enter (CR, LF or CR LF), Ctrl-S save, Ctrl-Q quit (asks `Quit without saving? (y/N)` when the text changed). No search, no cut/paste. Long lines: all rows scroll sideways together by half a screen when the cursor leaves the view.
- The buffer is one 64 KB array (malloc'd on open: the heap lock is a spinlock, never held by a frozen task) with the cursor as an offset; edits `memmove`. Bigger files are refused; a missing file opens empty (`New file`) and is created on save. Columns: a UTF-8 character is one cell, Tab runs to the next multiple of 8, other control bytes show as `?`. Up/Down keep a goal column.
- Redraw: only the cursor's row and the status line per key; from the cursor's row down when the line count changes; everything when the view scrolls or the terminal size changes. Needs at least 3x20.

**`test` section** (`kshell_test.h`): one `kshell_test_NAME.c` and one table row per temporary feature test; removing a test is deleting both. Empty now.

**Boot banner**: `kshell_banner.c` (pure C) draws the Ace of Clubs card with info lines beside it; `print_banner()` in `kshell.c` gathers them (version from `PROJECT_VER`, chip, flash, free/total RAM and PSRAM, build date, ESP-IDF version). Shown on every entry.

**Board tests** (`test/board/test_kshell.py`): banner and exit, inspection commands, file commands, `ps` and deferred `kill`, the freeze (`count` prints nothing while kshell is up and goes on with the next number), card access while a job writes there, an `edit` round trip, the alternate screen, `gpu`.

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
| `ps` | the process table: pid, parent, state (`to kill` after `kill`), threads, PSRAM and RAM bytes, name |
| `kill PID` | stop a running process (exit 137) when kshell exits; until then `ps` shows it as `to kill`. PID in decimal, as `ps` shows it |
| `tasks` | every FreeRTOS task, sorted by name: state, priority, core (or `any`), stack high-water mark (bytes free), CPU % of one core since boot. Needs `CONFIG_FREERTOS_USE_TRACE_FACILITY` and `CONFIG_FREERTOS_GENERATE_RUN_TIME_STATS` (64-bit counter, so it doesn't wrap after 71 min) |
| `gpu [send BYTE...\|demo\|resync\|clock KHZ]` | the graphics card link: state, raw bytes, test picture, resync, SPI clock (see [drivers](drivers.md)) |
| `date` | show the date and time (or `The clock is not set.`) |
| `date YYYY-MM-DD HH:MM[:SS]` | set both clocks through `clock_set()` (see [clock](clock.md)); years 2000..2099, checked by `kshell_parse_datetime` |
| `edit FILE` | the full-screen editor (below) |
| `help [NAME]` | list the sections and their command names (`(none)` for an empty one, like `test` now); `help SECTION` shows the usage line of each command in it, `help COMMAND` just that one |

- Addresses are raw CPU addresses. Numbers are always hex; `0x` is optional.
- Every address is checked against the region table before it is touched: reading an unmapped address would panic the CPU. A bad address gives `ram: 00000000 is not readable memory (see mmap)` instead. Checks run once per 4 KiB block (regions and MMU pages are 4 KiB aligned).
- Readable: DRAM, IRAM, ROM, RTC RAM, and pages the MMU maps into the external windows (`3C000000`, `42000000`): flash or PSRAM. Writable: DRAM, RTC RAM, mapped PSRAM. The cache memory (I-cache at the bottom of IRAM, D-cache at the top of DRAM) is refused: reads give zeros, and writes would corrupt the cache.
- Reads always load the aligned 32-bit word and pick the byte, because the instruction buses (ROM, IRAM, flash code) fault on byte loads.
- The MMU lookup uses `mmu_hal_vaddr_to_paddr()` directly: `esp_mmu_vaddr_to_paddr()` logs an error for every unmapped page. The S3 has one MMU table for both windows, so the same offset in `3C…` and `42…` shows the same memory.
- `wram` parses all bytes before writing any, so a typo writes nothing.
- `sd` on a mounted card shows its info without restarting it (restarting under FatFs is unsafe).
- Dump line: `3FC88000  48 65 6C 6C 6F 00 ...  |Hello...|` (address, 16 bytes in two groups of 8, text with `.` for non-printable). An unaligned start begins exactly at that address.

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-03, kshell interface.** `void kshell_run(tty_t *tty)`: one call, runs forever on the given TTY. Why: simplest; later each terminal can get a task calling it on its own TTY.
- **2026-12-03, kshell memory commands.** `ram`/`wram` take raw CPU addresses, checked against kshell's region table and the MMU so bad ones give an error instead of a panic. Numbers are always hex (`0x` optional); `START..END` includes END; dumps use the classic hexdump layout. Why: a real monitor that can see DRAM and PSRAM but can't crash the kernel by a typo.
- **2026-12-03, kshell flash and mmap.** `ram` reads flash at its mapped CPU addresses (only pages the MMU maps), plus IRAM and ROM; no raw-offset flash command. Default dump is 16 lines (256 bytes), to fit a 24-line screen. `mmap` prints the chip's regions with their access plus the live MMU-mapped blocks. Why: one address space for everything the CPU sees.
- **2026-12-04, kshell file commands.** `ls`, `cat`, `catb` (file as a `ram`-style hex dump), `cd`, `pwd`, `mount`, `eject`, `format`. kshell keeps its own current directory. Why: Unix names to match the Unix-style paths.
- **2026-12-04, kshell `part`.** Shows the SD card's partition table through a new `fs_partitions()` in `fs.h`; the MBR parsing stays private to fs. Named `part`, not `fstab` (on Unix that is the mount config file) or `fdisk`. Why: a neutral name with no Unix expectations; kshell does not learn the MBR layout.
- **2026-12-04, kshell write commands.** `md DIR`, `rm FILE` (files only), `rmdir DIR` (empty directories), `write FILE` (replaces the file, then takes typed lines until an empty line). No `>` redirection in kshell. *`md` renamed `mkdir` (2026-12-04).* Why: enough to test writing; redirection belongs in the real shell.
- **2026-12-04, `mkdir`.** kshell's `md` is renamed `mkdir`. Why: Unix names, like the other file commands.
- **2026-12-04, Boot banner.** At boot kshell shows the Ace of Clubs card drawn in ASCII, with name and version, chip, flash, RAM/PSRAM free of total, build date and ESP-IDF version beside it; it replaces "Welcome to kshell!". Boot only, no command. Why: identity for the computer; the facts most useful at a glance.
- **2026-12-04, kshell and programs.** Programs run by name (`hello a b`), `&` runs in the background; kshell reports ended jobs before the prompt; `ps` and `kill PID`. Built-ins `hello`, `count`, `upper` in `src/programs/`. Table size 16. *Built-ins now ELF files in `/sys` (2026-12-04, Running programs from kshell).*
- **2026-12-04, Running programs from kshell.** A command name without `/` runs that file from the current directory (`cd /sys`, then `hello`); a name with `/` runs that exact path. No search path in kshell; the later shell gets `PATH`. Built-ins are gone: `hello`, `count`, `upper` live in `programs/<name>/` and use plain `main`. Why: one way to run a program; kshell stays minimal.
- **2026-12-04, ps memory columns.** `ps` shows `PSRAM` (malloc + loaded image) and `RAM` (`malloc_fast`) per process (`proc_info_t.mem_psram`, `mem_fast`). Why: makes leaks and memory hogs visible.
- **2026-12-05, kshell `heap` and `tasks`.** `heap`: one row per heap (internal, PSRAM, DMA) plus what programs hold; `tasks` includes CPU % (run-time stats on, 64-bit counter). Why: fragmentation and stack/CPU use are what we need to see; the per-switch cost of run-time stats is small.
- **2026-12-05, Ctrl-C in kshell's own commands drops other keys.** Keys typed during long output are read and thrown away, not kept as type-ahead. Why: simplest, and nothing typed during output is expected to count.
- **2026-12-05, kshell is a test tool for now.** Its current choices stay: history details, `sdr` dumps a whole sector and needs `sd` first, `date` always asks, `wram` silent, `kill` PID in decimal, `ps` sizes in bytes, one "no such command" message, ASCII-only same-file check in `cp`/`mv`. Why: much of kshell moves to the shell later (milestone 3), so it gets no polish now.
- **2026-12-05, kshell takes the whole terminal.** Entering kshell switches the graphics card to terminal mode (`gpu_terminal_mode()`, moved from `main.c` into the gpu driver) and uses the terminal's alternate screen (`ESC[?1049h`/`l`), so `exit` brings back the previous screen. kshell runs as a process with the kernel as parent (spawned by a launcher task), so it is never sh's child. The banner shows on entering kshell only, not at boot. `ace_kshell()` returns at once (the caller's next write waits). Why: one screen owner at a time; the shell's screen survives a visit to kshell.
- **2026-12-06, kshell rewrite (13.1) planned.** kshell becomes an emergency shell, a kernel debugger and a home for temporary feature tests. It is a top-priority kernel task, not a process, and starts no programs. Entering it freezes the computer by starvation: two hog tasks spin one priority below it, one per core, so no other task runs but none is suspended; interrupts keep running (SD, SPI, I2C work), locks held by frozen tasks are released through priority inheritance, the task watchdog's idle check is off while it runs, and on exit everything resumes exactly where it stopped. `kill` is applied on exit. Its console polls UART0's FIFO (RX interrupt off while it runs) and the debug-USB ring buffer; no TTY. `TTY_KSHELL` and the TTY show/hide machinery are removed (`ace_tty_is_shown()` stays, always 1). Commands: memory, tasks, heap, ps/kill, mount/eject/part/sd/sdr/format, all file commands, gpu, date, plus a small nano-like `edit` and a `test` section for temporary tests (one file + one table row each). Replaces "Virtual TTYs for kshell" (2026-12-05); that entry rejected `vTaskSuspend`, a different mechanism. Why: a monitor that owns the whole machine, can't be disturbed while you look, and still has the drivers needed to rescue a card or fix a file. Andre's choices; design in `kshell.md` "Rewrite".
- **2026-12-06, kshell rewrite done (task 13.1).** Built as planned ("kshell rewrite (13.1) planned"; `kshell.md`). Choices made while building it: the kshell task has an 8 KB static stack and the hogs 1.5 KB each; stale requests are dropped right after the world resumes, before the deferred kills (a forced kill takes up to 2 s and new requests must count); `kill` of a pid that isn't running is refused at once; the console mirror logs `kshell: con >`/`con <` lines (`kshell-drive.sh` greps them); `edit` redraws only the changed row and the status line per key, scrolls sideways by half a screen, and its buffer core (`kshell_edbuf.c`) is pure C with host tests. `main.c` no longer runs kshell on the TTY when `kshell_init` fails (it can't fail now but for a second call). Why: the plan left these open; each is the simplest that works.
