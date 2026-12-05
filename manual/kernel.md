# Ace of Clubs kernel internals

> **Snapshot.** This document describes the kernel as of commit `36a5f4c`
> (2026-12-05, version 0.1). It is updated only on request, so it may lag
> behind the code. The headers in `src/kernel/` are the source of truth for
> the interfaces; `doc/modules/` has each module's design notes and open
> questions.

This is for working on the kernel itself: how it is laid out, how the
modules fit together, and what each module's interface offers. For the
system as programs see it, see [programming.md](programming.md).

## The big picture

Ace of Clubs is an ESP-IDF v6.1.1 application for the ESP32-S3 (N16R8: two
Xtensa LX7 cores at 240 MHz, ~512 KB internal RAM, 8 MB PSRAM, 16 MB flash).
FreeRTOS supplies tasks, queues and locks. The kernel adds what a computer
needs on top: a terminal, files, processes and a program loader.

```
  programs (ELF in PSRAM)       kshell (process 1, built in)
        │  symbols.txt                │
        ▼                             ▼
  ┌──────────── proc ─────────────┐   ┌─ fs ─┐ ┌─ clock ─┐
  │ process table, fds, cwd,      │   │      │ │         │
  │ tracked memory, stdio         │   │      │ │         │
  └──┬────────┬────────┬──────────┘   │      │ │         │
     │        │        │              │      │ │         │
   loader    file     mem             │      │ │         │
   (elf_     (open    (tracked        │      │ │         │
   loader)    files)   blocks)        │      │ │         │
              │   │                   │      │ │         │
              │   └──── ESP-IDF VFS ◄─┘      │ │         │
              │          │  /  /rom  /sd     │ │         │
              ▼          ▼   FatFs           │ ▼         │
            tty         sd                   gpu       ds1307
          (UART0)    (SPI3)               (SPI2)       (I2C)
                     ─────── FreeRTOS + ESP-IDF ───────
```

Two serial ports:

- **UART0** ("UART" USB port, `make serial`) is the terminal, tty0. The
  graphics card's terminal mode also shows it.
- **Native USB** ("USB" port, `make monitor`) is the debug console: ESP-IDF
  logs, kernel logs (from any task, processes included), the TTY mirror, and
  optionally input into tty0 for scripted testing.

### Boot (`src/main/main.c`)

`app_main` runs, in order:

1. `tty_init()`: tty0 on UART0.
2. `gpu_init()`, then resync the graphics card and switch it to terminal
   mode (a missing card is only a warning).
3. Clear the screen.
4. `ds1307_init()` and `clock_load()`; if the chip was never set,
   `clock_ask()` asks the user for the date and time.
5. `fs_mount_root()` (`/`), `fs_mount_rom()` (`/rom`).
6. `sd_init()`; if a card is in, `fs_mount_sd()` (`/sd`, `/sd2`...).
7. `proc_init()`, then `proc_spawn("kshell", ...)` on tty0: kshell is
   process 1. If that fails, kshell runs in the boot task without processes.

Every step reports a failure on the terminal and goes on: the computer
boots as far as it can.

## Source layout and conventions

- One ESP-IDF component, `src/main/` (its `CMakeLists.txt` lists every
  module folder).
- **Public interface:** one header per module directly in `src/kernel/`
  (`proc.h`) or `src/kernel/drivers/` (`drivers/tty.h`).
- **Implementation:** `src/kernel/<module>/` or
  `src/kernel/drivers/<driver>/`, with private headers there (`*_own.h`,
  `*_backend.h`) and host tests in `test/`.
- **Pure C where possible.** Logic that needs no hardware (line discipline,
  partition tables, path resolution, process table bookkeeping, memory
  lists, date parsing) lives in its own file with no ESP-IDF includes, so
  `make test` can run it on the host.
- **Errors.** Kernel modules that mirror Unix (`proc`, `file`, `loader`,
  `mem`) return negative errno values (`-ENOENT`). Drivers and modules built
  on ESP-IDF (`tty`, `sd`, `gpu`, `ds1307`, `fs`, `clock`) return
  `esp_err_t`.
- **Mechanism vs. policy.** Drivers move bytes; what bytes mean belongs to
  the module above. The TTY knows the foreground pid only as a number; proc
  decides what Ctrl-C does. The file module asks proc's check before
  terminal I/O but doesn't know what stopping a process means.
- **Logging.** Modules log with `ESP_LOG*` under their own tag. Logs always
  go to the debug console, never to a process's terminal.
- **Programs** are in `src/rom/<name>/` and are built by
  `src/main/rom.cmake` into the ROM disk.

## How a program runs, end to end

1. kshell resolves the name to a path and calls
   `proc_spawn_file(path, argc, argv, tty)`.
2. proc calls `loader_load()`: elf_loader reads the file through the VFS,
   copies code and data into PSRAM, and resolves every undefined symbol
   through the table generated from `src/kernel/loader/symbols.txt`.
3. proc takes a slot in the process table, copies `argv`, gives the process
   the parent's current directory, opens tty0 as one `file_t` held by fds 0,
   1 and 2, and creates a FreeRTOS task (`xTaskCreateWithCaps`, stack size
   from `loader_stack_size()`, internal RAM up to 16 KB, PSRAM above).
4. The task builds its `stdin`/`stdout`/`stderr` (`funopen` streams on fds
   0/1/2) and calls `main`.
5. A call such as `fopen("a.txt", "w")` goes to `proc_fopen` (the symbol
   table maps it), which resolves the path against the cwd
   (`path_resolve`), opens a `file_t` (`file_open_path` → ESP-IDF VFS →
   FatFs → `fs_disk.c` → `sd_write`), puts it on a free fd and wraps it in a
   stream listed in the process record.
6. When `main` returns, `exit` is called, or the process is killed,
   `proc_take_leftovers` takes its memory, streams and fds out of the record
   under the table lock. They are freed and closed after the lock is
   released, and the debug console logs what was left and how much stack was
   used. The process becomes a zombie until the parent's `proc_wait`; then
   its slot and its loaded image are freed.

**Ctrl-C:** the TTY's input task sees 0x03 while a foreground pid is set
(kshell sets it around `proc_wait`), drops pending input, and calls the
handler proc installed: `proc_kill(pid, 130)`. The process stops at its
next terminal read or write (reads wake every 100 ms to check, through
`file_set_tty_check`), or is deleted by force after 2 s.

## Concurrency

- **proc:** one table lock guards the process table and every process's
  memory list, fd table and stream list, so a force stop never finds them
  half updated. Closing files (which may wait on the SD card) happens outside
  the lock.
- **tty:** one mutex for state and output, one so only one reader waits at a
  time, and a binary semaphore to wake the reader. The UART RX task
  (priority 5) feeds input.
- **file:** reference counts are atomic; any task may drop the last
  reference.
- **mem:** no lock of its own; the caller serializes (proc does it under its
  lock).
- **gpu:** one transfer at a time; one task waiting for IRQ at a time.
- **Force stop:** a task deleted by force leaves any lock it held taken (a
  warning is logged). Program streams have stdio locks off for this reason.

Processes run at priority 1. Programs are trusted: there is no memory
protection, and a CPU fault in a program restarts the chip (task 6 plans
crash isolation).

## Module reference

Each module lists its role and its public interface. Details and design
history are in `doc/modules/kernel/<module>.md`.

### tty: terminal (`drivers/tty.h`)

An abstract terminal like a Unix TTY, in three layers: a **backend** that
moves bytes (only `tty_uart.c`, UART0 at 115200 8N1), the **line
discipline** (`tty_ldisc.c`, pure C: canonical editing, echo, UTF-8,
Ctrl-C, Ctrl-D) with a 1 KiB input queue (`tty_queue.c`), and the locked
core (`tty.c`). Also the **mirror** (every byte in and out logged on the
debug console, `CONFIG_TTY_MIRROR`) and **debug USB input**
(`CONFIG_TTY_USB_INPUT`: bytes from the debug console go into tty0).

| Call | Does |
| --- | --- |
| `tty_init()` | Set up every TTY and start its backend. Once at boot. |
| `tty_get(n)` | The TTY numbered `n` (`TTY_UART` = 0; `TTY_COUNT` = 1), or NULL. |
| `tty_read(tty, buf, len, timeout)` | Read up to `len` bytes, waiting up to `timeout` ticks. Canonical mode: at most one line. Returns bytes, 0 for end of file (Ctrl-D), `TTY_TIMEOUT` (-1). |
| `tty_write(tty, buf, len)` | Write; `\n` becomes `\r\n`. |
| `tty_set_mode(tty, mode)` / `tty_get_mode` | `TTY_CANONICAL`, `TTY_ECHO`; default both. |
| `tty_set_interrupt_handler(fn)` | What Ctrl-C calls with the foreground pid (proc installs it). |
| `tty_set_foreground(tty, pid)` | The pid Ctrl-C stops; 0 for none (Ctrl-C is then a plain byte). |

### sd: SD card (`drivers/sd.h`)

The card as an array of 512-byte sectors, over SPI3 (CLK 4, MISO 5, MOSI
6, CS 7, card detect 17). The board boots without a card.

| Call | Does |
| --- | --- |
| `sd_init()` | Set up the bus and card-detect pin. Does not touch the card. |
| `sd_present()` | Whether a card is in the slot. |
| `sd_start()` | Power up and identify the card (again after a swap). |
| `sd_info(&info)` | Type, sector count, bus clock, CID fields. |
| `sd_read(sector, buf, count)` / `sd_write(...)` | Read or write whole sectors. |

### gpu: graphics card link (`drivers/gpu.h`)

The byte pipe to the Fortuna Graphics Card (a Raspberry Pi Pico 2): SPI2
mode 3, default 1.2 MHz, plus IRQ (14, low = events waiting), BUSY (18,
high = can't take more) and RESYNC (21, low pulse drops unrun bytes). Full
duplex: each byte sent brings one event byte back (0xFF = nothing).
Mechanism only; the card's protocol is documented in its own project.

| Call | Does |
| --- | --- |
| `gpu_init()` | Set up SPI2 and the side pins. Sends nothing. |
| `gpu_transfer(tx, rx, n)` | Exchange `n` bytes in 1 KB chunks, waiting on BUSY (`ESP_ERR_TIMEOUT` after 2 s, also the "no card" error). `tx` NULL sends 0xFF; `rx` NULL drops replies. |
| `gpu_irq()` / `gpu_busy()` | Read the side pins now. |
| `gpu_wait_irq(ms)` | Sleep until the card has events. |
| `gpu_resync()` | Pulse RESYNC. |
| `gpu_set_clock(khz)` / `gpu_clock()` | Set (100–80000 kHz) or read the SPI clock. |

### ds1307: real-time clock chip (`drivers/ds1307.h`)

The DS1307 on I2C (SDA 8, SCL 9, address 0x68), read and written as a
`struct tm` in local time, years 2000–2099.

| Call | Does |
| --- | --- |
| `ds1307_init()` | Set up I2C and check the chip answers. |
| `ds1307_get(&tm)` | Read the date and time; `ESP_ERR_INVALID_STATE` if never set. |
| `ds1307_set(&tm)` | Write and start the clock (weekday computed). |

### clock: system clock (`clock.h`)

Links libc's clock (`time()`, file dates) to the chip, like `hwclock`.
Local time, no time zone. Date parsing is in `clock_parse.c` (pure C).

| Call | Does |
| --- | --- |
| `clock_load()` | Chip → system clock, at boot. |
| `clock_ask(tty)` | Ask for date and time on the TTY, set both clocks. Empty line: `ESP_ERR_NOT_FINISHED`. |

### fs: file system (`fs.h`)

Mounts filesystems into ESP-IDF's VFS, which routes a path to the entry
with the longest matching prefix. After mounting, files are plain libc.

- `/` (`fs_root.c`): read-only, lists the mount points; registered at the
  empty prefix so it gets every unclaimed path.
- `/rom` (`fs_rom.c`, `fs_rom_dir.c`): the files of `src/rom/` embedded in
  the firmware with C23 `#embed` (a generated `fs_rom_files[]` table). The
  data stays in flash, mapped through the cache. Flat, read-only, 8 open
  files.
- `/sd`, `/sd2`...: one FatFs drive per FAT partition of the MBR (or the
  whole card with no MBR). `fs_mbr.c` (pure C) reads and builds MBRs;
  `fs_disk.c` is FatFs's disk I/O on `sd.h`, one window per partition.
  Read-write, 4 open files per partition, file locks on, UTF-8 names.

| Call | Does |
| --- | --- |
| `fs_mount_root()` / `fs_mount_rom()` | Mount `/` and `/rom`, once at boot. |
| `fs_mount_sd()` | Start the card and mount every FAT partition. |
| `fs_sd_mounted()` | Whether the card is mounted. |
| `fs_sd_open_files()` | Files open on the card now (read from the VFS's fd dump). |
| `fs_unmount_sd(force)` | Unmount; refuses with files open unless `force`, which closes them. |
| `fs_format_sd()` | New MBR and one FAT32 partition at sector 8192. Does not mount. |
| `fs_mounts(out, max)` | What is mounted: path, slot, type, size, free, read-only. |
| `fs_partitions(out, &count)` | The card's partition table and why slots are skipped. |

### file: open files (`file.h`)

What a file descriptor points to, like Linux's `struct file`: an
operations table per kind (terminal in `file_tty.c`, VFS file in
`file_vfs.c`; pipes later) and a reference count. Returns `-errno`.

| Call | Does |
| --- | --- |
| `file_open_path(path, flags, mode, &f)` | Open an absolute VFS path (one holder). |
| `file_open_tty(tty)` | A file on a terminal (one holder). |
| `file_read` / `file_write` / `file_lseek` | The kind's operation. Terminal reads wait for input. |
| `file_is_tty(f)` | Whether it is a terminal. |
| `file_ref(f)` / `file_close(f)` | Add a holder / let go; the last one closes. |
| `file_set_tty_check(fn)` | The check a terminal read or write asks before it starts and every 100 ms while waiting (proc installs it to stop killed processes). |

### mem: tracked memory (`mem.h`)

Allocations that remember their owner, so everything a process took can be
freed at once. Each block has a 24-byte header linking it into its owner's
`mem_list_t`. Kinds: `MEM_PSRAM` and `MEM_FAST` (internal RAM; refused when
it would leave less than `MEM_FAST_RESERVE`, 64 KB). Knows nothing of
processes; the caller locks. `mem_raw_esp.c` is the `heap_caps_malloc`
layer below it. The kernel itself still uses plain `malloc`.

| Call | Does |
| --- | --- |
| `mem_alloc(list, kind, size)` | A new block owned by `list`. |
| `mem_realloc(list, ptr, size)` | Resize, keeping the kind; NULL if `ptr` isn't the list's. |
| `mem_free(list, ptr)` | Free; `-EINVAL` if `ptr` isn't a live block of `list`. |
| `mem_owns(list, ptr)` | Whether `ptr` is a live block of `list`. |
| `mem_free_all(list)` | Free every block; returns how many. |

### loader: program loader (`loader.h`)

Loads an ELF into PSRAM with Espressif's `elf_loader` (managed component,
2.1.0) and links it against **one** symbol table, generated by
`symbols.cmake` from `symbols.txt`. Each load is a separate copy: Xtensa
literal pools hold absolute addresses of the program's globals, so code
can't be shared between processes. `loader_stack.c` reads the declared
stack from `PT_GNU_STACK`.

| Call | Does |
| --- | --- |
| `loader_load(path, &image, &entry)` | Load and link; `-ENOENT`, `-ENOEXEC`, `-ENOSYS` (unexported symbol, named on the debug console), `-ENOMEM`. |
| `loader_image_size(image)` | PSRAM bytes it takes. |
| `loader_stack_size(image)` | Declared stack size, 0 if none. |
| `loader_free(image)` | Free it (its code must not be running). |

**Exporting a symbol:** add a line to `src/kernel/loader/symbols.txt`.
`name` passes newlib's function through; `name kernel_function` makes the
program's `name` call the kernel's function. Only add lines, never remove or
change one (the ABI rule). A missing target fails the firmware link; a
program using an unlisted name fails its build (`check_program.cmake`).

### proc: processes (`proc.h`)

The process table (`PROC_MAX` 16 slots, zombies included) on FreeRTOS
tasks, one task per process for now. A process owns its memory (`mem`
list), its fd table (`PROC_FILES_MAX` 16), its stdio streams and its
current directory. pids grow from 1 and wrap. Zombies wait for their parent's
`proc_wait`; children of the kernel and orphans are freed when they end.
Files: `proc_table.c` (bookkeeping, pure C), `proc.c` (tasks, lock, wait,
kill), `proc_mem.c`, `proc_fd.c`, `proc_files.c`, `proc_stream.c` (what a
process owns, the exported `malloc`/`open`/`fopen`...), `proc_libc.c`
(overrides of libc functions that would act on the whole chip).

| Call | Does |
| --- | --- |
| `proc_init()` | Set up the table, install the Ctrl-C handler and tty check, route logs to the debug console. |
| `proc_spawn(name, entry, argc, argv, tty)` | Run a function as a process (8 KB internal stack). Returns the pid or `-EAGAIN`/`-EINVAL`/`-ENOMEM`. |
| `proc_spawn_file(path, argc, argv, tty)` | Load an ELF and run its `main`; also the loader's errors. |
| `proc_wait(pid, &code)` | Wait for a child, get its exit code, free it. `-ECHILD` if not a child. |
| `proc_kill(pid, code)` | Stop a process with that exit code (may block up to 2 s for the force stop). |
| `proc_exit(code)` | End the calling process. |
| `proc_self()` | The caller's pid, 0 for a kernel task. |
| `proc_list(out, max)` | Rows for `ps`: pid, parent, name, state, exit code, PSRAM and internal RAM in use. |
| `proc_chdir(path)` / `proc_getcwd(buf, size)` | The caller's current directory. |

Exit codes: `PROC_EXIT_INTERRUPTED` 130 (Ctrl-C), `PROC_EXIT_ABORTED` 134
(`abort`, bad `free`), `PROC_EXIT_KILLED` 137 (`kill`).

### lib: helpers (`path.h`, `utf8.h`)

Pure C, no ESP-IDF, shared by modules.

| Call | Does |
| --- | --- |
| `path_resolve(cwd, path, out, size)` | Absolute, clean path (no `.`, `..`, double or trailing slashes). `PATH_SIZE` is 256. |
| `utf8_reset(&d)` / `utf8_feed(&d, c)` | Build characters from typed bytes, dropping invalid ones. |
| `utf8_last_start(text, len)` | Where the last character starts (for Backspace). |

### kshell: kernel shell (`kshell.h`)

`kshell_run(tty)` prints the banner and runs commands forever. It needs only
the TTY, so it works when the rest has failed. It has its own raw-mode line
editor with history (`kshell_line.c`), and runs as process 1, starting
programs as its children. Commands are in [kshell.md](kshell.md). kshell is
frozen: only bug fixes and small hooks; new features go to the userland
shell.

## Debugging

- **Debug console** (`make monitor`): every kernel log, the TTY mirror
  (`tty0 < "ls\r"`, `tty0 > "..."`), and per process at its end: stack
  used, and memory and files left behind.
- **Scripted tests on the board:** `src/tools/kshell-drive.sh "cmd" "cmd2@3"`
  types commands into tty0 through the debug USB port and prints the mirror
  lines.
- **kshell inspection:** `ps` (processes and their memory), `heap` (RAM
  totals), `tasks` (FreeRTOS tasks, stack high-water marks, CPU %), `ram`
  (read memory), `mount`, `part`, `sd`, `gpu`.
- **Crash backtraces in programs:** use the unstripped
  `build/.../programs/<name>.debug` to map addresses to source lines.
- **Host tests:** `make test` in `src/` runs every module's pure-C tests.
