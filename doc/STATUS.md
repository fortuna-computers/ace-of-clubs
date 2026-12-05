# Status

## Done
- CLAUDE.md created.
- Design doc split into per-module files (`doc/modules/`), with `doc/design.md` as overview + index.
- Toolchain: ESP-IDF v6.1.1 project in `src/`, building for the ESP32-S3 N16R8 (16 MB flash, octal PSRAM). The needed ESP-IDF components are linked. `main.c` prints "Hello World!". Builds cleanly; not yet flashed to the board.
- Serial ports split, checked on the board: `printf` and ESP-IDF logs on native USB ("USB" port, `make monitor`); the terminal on UART0 ("UART" port, `make serial`), written directly with the UART driver. `main.c` clears the screen (ANSI) and prints "Hello World!" there.
- TTY driver (`src/kernel/drivers/tty/`, first kernel module): UART0 backend, canonical mode with echo/Backspace/Ctrl-U, raw mode. `main.c` echoes typed lines. Host tests pass (`make test`); checked on the board through the USB-serial bridge.
- User manual started in `manual/`.
- TTY mirror: all terminal traffic is logged on the debug console (`make monitor`), checked on the board.
- kshell (`src/kernel/kshell/`): boots to "Welcome to kshell!" with `ram`, `wram`, `mmap` and `help`. `ram` reads DRAM, IRAM, ROM, RTC RAM and MMU-mapped flash/PSRAM. Host tests pass; checked on the board.
- kshell command history: Up/Down recall earlier commands (`kshell_line.c`, own line editor in raw TTY mode). Host tests pass; checked on the board.
- SD card: pins decided (SPI3, GPIO 4–7, 15–17), `tty` moved to `src/kernel/drivers/`, SD block driver in `src/kernel/drivers/sd/` (start, info, read sectors), kshell `sd` and `sdr`. Checked on the board (16 GB SDHC card) through the Pi's UART (`/dev/serial0`).

- File system (`src/kernel/fs/`): drive letters dropped for Unix-style VFS mount points. SD FAT partitions mount read-only at boot as `/sd`, `/sd2`...; `sd_write()` added; kshell `ls`, `cat`, `catb`, `cd`, `pwd`, `mount`, `eject`, `format`. Host tests pass; checked on the board through the USB bridge (16 GB card), except `format`.
- kshell prompt shows the current directory (`/sd> `). Builds; not yet checked on the board.
- kshell `part`: the SD card's partition table (`fs_partitions()` in fs). Builds, host tests pass; not yet checked on the board.
- Renamed to Ace of Clubs. Build reorganized: one ESP-IDF component (`main/`), public headers in `src/kernel/` and `src/kernel/drivers/`, sources in module folders. Builds, host tests pass; flashed and kshell answers on the board.
- SD mounts are read-write. kshell `md`, `rm`, `rmdir`, `write FILE` (type lines, empty line ends). Host tests pass; checked on the board (16 GB card).
- Debug USB input (`CONFIG_TTY_USB_INPUT`): kshell can be driven from the debug USB port, with replies read from the TTY mirror. Used for automated tests on the board. Checked on the board.
- TTY mirror logs output one terminal line at a time (typed echo is one log line; prompts still show before a read). Checked on the board.
- kshell `md` renamed `mkdir`; boot banner (Ace of Clubs card + version, chip, memory, build); firmware version 0.1 in `src/CMakeLists.txt`. Host tests pass; checked on the board.
- ROM disk `/rom`: the `src/rom/` folder packed into the firmware (C23 `#embed` + generated table), read-only VFS driver `fs_rom.c`, mounted at boot, listed by `mount`/`ls /`. Custom partition table: the firmware partition takes the whole 16 MB. Host tests pass; checked on the board (ls, cat, catb, cd, write refused, eject keeps `/rom`).

- Banner "Built" time is stamped on every build (`main/build_time.cmake` → `kshell_build_time`), no longer ESP-IDF's stale stamp. CPU at 240 MHz (`sdkconfig.defaults`). Checked on the board. `format`, `sd`/`mount` with no card, and a card with no MBR checked on the board by Andre.

- Real-time clock: DS1307 driver (`src/kernel/drivers/ds1307/`, I2C on GPIO 8/9) and clock module (`src/kernel/clock/`): the system clock is loaded from the chip at boot; if the chip was never set, boot asks for the date and time; kshell `date` shows and sets it. Files get real dates. Host tests pass; checked on the board (new chip, bad input, cancel, reset keeps the time, file dates).

- File handling gaps closed: FatFs file locks on; `eject` refuses with files open (`eject -f` closes them, `fs_unmount_sd(force)`, `fs_sd_open_files()`); free space in `fs_mount_t.free` and `mount`; kshell `cp` and `mv` (ask before replacing); a real root `/` (`fs_root.c`, empty VFS prefix); UTF-8 file names. Host tests pass; checked on the board (ls /, mount, cp, mv incl. replace/case/cross-volume, eject). Not checked on the board: the eject refusal with files open (kshell can't leave a file open), and a non-ASCII name (kshell's line editor takes only ASCII).

- Processes, milestone 1 (`src/kernel/proc.h`, `src/kernel/proc/`, see `doc/modules/kernel/processes.md`): process table on FreeRTOS tasks, `proc_spawn`/`wait`/`kill`/`exit`/`self`/`list`, zombies, orphans freed. C library switched to newlib (per-task stdio); each process's stdin/stdout/stderr are on its TTY; kernel logs always go to the debug console. kshell runs as process 1 and runs built-in programs (`src/programs/`: `hello`, `count`, `upper`) by name, `&` for background, `ps`, `kill`. Host tests pass; checked on the board (args, stdout, stdin, foreground/background, exit codes, kill of a sleeping and of a reading process, full table, kill errors). Not checked on the board: the force-stop after 2 s.

- Programs as ELF files, milestone 2 (`src/kernel/loader.h`, `src/kernel/loader/`, see `doc/modules/kernel/loader.md`): Espressif's `elf_loader` 2.1.0 (managed component) loads programs into PSRAM; programs see only our exported symbols (`src/kernel/loader/symbols.txt`, generated table, build fails on a missing one). `hello`, `count`, `upper` moved to `src/rom/<name>/` with plain `main`, built by `src/main/rom.cmake` without ESP-IDF libraries into `/rom/<name>`. `proc_spawn_file()` loads, spawns and frees the image with the process. kshell runs a program from its current directory (`cd /rom`, `hello`) or by path; built-ins and `help programs` are gone. Worked around an elf_loader bug (`.rodata` read through the instruction bus; `src/programs/rodata_align.c`). Host tests pass; checked on the board (args, stdout, stdin, background, kill of a sleeping and a reading program, paths, not-a-program, directory); a program copied to the SD card runs from there (checked by Andre).

- Programs and ROM disk files moved from `rom/` to `src/rom/`. Builds, host tests pass.

- Ctrl-C stops the foreground program (exit 130): the TTY holds the foreground pid (`tty_set_foreground`) and calls proc's handler; `proc_kill(pid, exit_code)`. At kshell's prompt Ctrl-C drops the line. UTF-8 input in both line editors (new `src/kernel/lib/utf8.c`, `utf8.h`): invalid bytes dropped, Backspace erases a whole character. Host tests pass; checked on the board (Ctrl-C on a sleeping and a reading program, at the prompt, background job untouched; UTF-8 in `upper`, kshell, a `café` directory on the SD card). Not checked: Ctrl-C on a busy program that never reads or writes (the 2 s force-stop).

- Per-process memory and files: new `mem` module (`src/kernel/mem.h`, tracked blocks); a program's `malloc` family is in PSRAM and `malloc_fast` (`<ace.h>`) in internal RAM with a 64 KB reserve; `fopen` streams are tracked. When a process ends, however it ends, its memory is freed and its files closed (logged on the debug console); a bad `free` ends it with 134. `ps` shows PSRAM and RAM per process. Test program `/rom/leak`. Host tests pass; checked on the board (ps during and after, normal end, kill with a file open: data written, `eject` works, bad free).

- Code sharing between processes: not for now (Xtensa literal pools tie code to one copy of the globals; see `doc/modules/kernel/loader.md`).

- Graphics card link driver `gpu` (`src/kernel/drivers/gpu.h`, `src/kernel/drivers/gpu/`): SPI2 mode 3 at 1.2 MHz, full-duplex `gpu_transfer()` with BUSY flow control in 1 KB chunks, IRQ/BUSY pin reads, `gpu_wait_irq()`, `gpu_resync()`, `gpu_set_clock()`. Side pins IRQ 14, BUSY 18, RESYNC 21. kshell `gpu` (state, `send`, `demo`, `resync`, `clock`; `demo` draws a test picture in 320x240 graphics mode for 5 s, then returns to terminal mode). Builds, host tests pass; **not yet checked on the board** (nothing wired to SPI2).

- Lua 5.5.1 (`src/rom/lua/`, upstream sources copied unchanged; see `doc/modules/apps/interpreter.md`, `manual/lua.md`): `/rom/lua` runs the REPL, scripts with arguments, `-e`; all standard libraries; `require` of `.lua` files. Kernel work for it: newlib functions added to `symbols.txt`, with kernel versions where newlib's would hit the whole chip (`proc_libc.c`: `abort`, `setlocale`, `signal`, `system`, `tmpfile`, `tmpnam`; `freopen` tracked); stdin reads flush the process's stdout (prompts show). Programs declare their stack size in the ELF file (`-z stack-size`, `PT_GNU_STACK`; `loader_stack.c`, `loader_stack_size()`): default 8 KB, up to 16 KB in internal RAM, larger in PSRAM, at most 1 MB; `rom.cmake` sets `program_stack_size_lua 65536`; Lua's `LUAI_MAXCCALLS` is 80 so deep C recursion is a Lua error, not a halted chip. Every process logs its stack high-water mark when it ends. Build: programs link a libgcc copy without `.eh_frame` (GNU ld 2.45 crashes on it) and with `-Bsymbolic`. Host tests pass; checked on the board (REPL, math, strings, 100k-element table, os.date, files and `require` on /sd, script arguments and input, exit codes, stubs, deep-recursion errors at 48.6 KB peak, Ctrl-C on a busy loop with a PSRAM stack, a file left open closed by the kernel, `hello`/`upper` unchanged). PSRAM stack measured no slower than internal RAM.

## Next
- TTY: end of file (Ctrl-D) in canonical mode; today no program can see end of input from the terminal (Lua's REPL is left with `os.exit()`).
- kshell: quoted arguments (`lua -e "print(1)"` is split at the spaces); finding programs in `/rom` from any directory (a search path).
- Per-process current directory, so programs take relative paths (`lua t.lua`, Lua's `./?.lua`).
- Report the ld `.eh_frame` crash to Espressif (`doc/modules/kernel/loader.md`).
- Check `gpu` on the board: loopback jumper GPIO 11→13 with BUSY (18) to GND (`gpu send` returns what it sent), then the real card (`gpu send f3 2a ff ff` → `2A` back; `gpu demo`).
- Graphics card protocol module on top of `gpu` (info query, events, drawing commands); VSync pin still to assign (free: GPIO 1, 38, 39, 47).
- Audio: the Lonely Binary I2S kit is on order (wiring in DECISIONS.md and `doc/modules/kernel/drivers.md`). When it arrives: wire it, check the amp's L/R pad, then write the I2S driver and design the audio API for programs (including speaker on/off).
- NTP over Wi-Fi to correct the DS1307's drift (optional).
- Board tests: `src/tools/kshell-drive.sh "cmd" "cmd2@3"` drives kshell through the debug USB port and prints the `tty0 <`/`>` mirror lines.
- Bench: UART0 goes either to the Fortuna Graphics Card (testing video) or to the Pi/USB bridge (working remotely over SSH), so the wiring changes back and forth. Possible help: a `make` target per wiring, or the debug USB port (`CONFIG_TTY_USB_INPUT` + mirror) as the remote terminal.
- Possible: Espressif QEMU to run the firmware without the board (needs OK for a new tool).
- Processes, next: per-process fd table (with exporting `open`/`read`/`write`); threads; OS calls in `symbols.txt` (none yet besides `exit`).
- Future: shared libraries for programs (`doc/modules/kernel/loader.md`, open questions).
- elf_loader: report the `.text` rounding bug upstream (`doc/modules/kernel/loader.md`).
- kshell: more inspection commands (heap, tasks); Ctrl-C to stop its own long output (`ram`, `cat`).
- Review `doc/OPEN_QUESTIONS.md` (TTY input choices, kshell choices).
