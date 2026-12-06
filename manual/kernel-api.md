# Ace of Clubs kernel API

> **Living document.** It is updated in the same commit as any change to a
> public kernel header (`src/kernel/*.h`, `src/kernel/drivers/*.h`). If it
> and a header disagree, the header wins and this file has a bug.

The interfaces the kernel modules offer each other: every public function,
type and constant, with what it does and how it fails. For how the modules
fit together and why, see [kernel.md](kernel.md) (a snapshot) and
`doc/modules/kernel/`. For the calls programs see (libc, `<ace.h>`), see
[programming.md](programming.md).

## Conventions

- **Includes:** module headers by name (`#include "proc.h"`), drivers with
  their folder (`#include "drivers/tty.h"`).
- **Errors:** two styles, one per module.
  - Drivers and boot-time modules (`tty`, `sd`, `gpu`, `ds1307`, `clock`,
    `fs`) return `esp_err_t`: `ESP_OK` or an `ESP_ERR_*` code.
  - Process-level modules (`file`, `mem`, `loader`, `proc`) return a
    negative errno (`-ENOENT`, `-EAGAIN`...); 0 or a positive value is
    success.
- **Kernel task vs process:** some calls act on "the calling process".
  Called from a plain FreeRTOS task (pid 0) they fail with `-ESRCH` or
  `-EBADF`, as noted.
- **Paths** given to the kernel are absolute unless noted; `path_resolve`
  makes them so.

## Boot order

`src/main/main.c` brings the modules up in this order; each `*_init` is
called once.

1. `tty_init()`: the terminal is first, so everything after can report.
2. `gpu_init()`, then the card is switched to terminal mode.
3. `ds1307_init()`, `clock_load()` (or `clock_ask()` if the chip was never set).
4. `fs_mount_root()`, `fs_mount_rom()`.
5. `sd_init()`; `fs_mount_sd()` if a card is present.
6. `proc_init()`, `kshell_init()` (launcher task and BOOT button; if it
   fails, `kshell_run()` runs on the boot task), then
   `proc_spawn_file("/rom/init", ...)` as process 1. If init can't start,
   `kshell_enter()`.

## Modules

| Header | Module | Layer |
| --- | --- | --- |
| `drivers/tty.h` | Terminal | driver |
| `drivers/sd.h` | SD card block device | driver |
| `drivers/gpu.h` | Graphics card link | driver |
| `drivers/ds1307.h` | Real-time clock chip | driver |
| `clock.h` | System clock | kernel |
| `fs.h` | Mounts (root, ROM disk, SD) | kernel |
| `file.h` | Open files (terminal, VFS file, pipe) | kernel |
| `mem.h` | Tracked memory | kernel |
| `loader.h` | ELF program loader | kernel |
| `proc.h` | Processes | kernel |
| `path.h`, `utf8.h` | Helpers (pure C) | lib |
| `kshell.h` | Kernel shell | kernel |

---

## tty: terminal (`drivers/tty.h`)

An abstract terminal like a Unix TTY, between readers/writers and a backend
that moves bytes (UART0 now). Canonical mode edits the line and returns
whole lines; raw mode passes bytes through. The TTYs are virtual terminals
on the one UART, shown one at a time (`tty_show`), like Linux's Alt-F1/F2
consoles.

**Constants**

| Name | Value | Meaning |
| --- | --- | --- |
| `TTY_UART` | 0 | Everyday terminal (init, sh); shown at boot |
| `TTY_KSHELL` | 1 | kshell's own; shown while kshell runs |
| `TTY_COUNT` | 2 | Number of TTYs |
| `TTY_CANONICAL` | bit 0 | Line editing; reads return whole lines |
| `TTY_ECHO` | bit 1 | Echo typed input |
| `TTY_SIGNALS` | bit 2 | Ctrl-C stops the foreground group (termios `ISIG`) |
| `TTY_CRNL` | bit 3 | Raw mode: Enter (`\r`) reaches readers as `\n`, echoed `\r\n` (termios `ICRNL`) |
| `TTY_DEFAULT_MODE` | all four | Mode at start |
| `TTY_TIMEOUT` | -1 | `tty_read` timed out |

**Types:** `tty_t` (opaque); `tty_interrupt_handler_t` = `void (*)(int pgid)`.

**`esp_err_t tty_init(void)`**
Set up every TTY and start its backend. Once at boot.

**`tty_t *tty_get(int number)`**
The TTY numbered `number`, or NULL (logged) if there is none.

**`ssize_t tty_read(tty_t *tty, char *buf, size_t len, TickType_t timeout)`**
Read up to `len` bytes, waiting up to `timeout` ticks (`portMAX_DELAY`:
forever). Canonical mode: at most one line, `\n` included; a longer line
comes over several reads; Ctrl-D ends a line without `\n`.
Returns bytes read; 0 for end of file (Ctrl-D on an empty line, once per
Ctrl-D); `TTY_TIMEOUT`.

**`size_t tty_write(tty_t *tty, const char *buf, size_t len)`**
Write `len` bytes; `\n` goes out as `\r\n`. Returns `len`. While `tty` is
hidden it waits until it is shown again.

**`void tty_show(tty_t *tty)`**
Show `tty` on the serial terminal: typed keys go to it, its writes go out.
The TTY shown before keeps its input and state (mode, foreground group);
its writes wait. Nothing is redrawn.

**`bool tty_is_shown(tty_t *tty)`**
Whether `tty` is the one shown.

**`bool tty_wait_shown(tty_t *tty, TickType_t timeout)`**
Wait until `tty` is shown, at most `timeout` ticks. Returns whether it is.
(`file_tty.c` waits in 100 ms steps, so a process stopped while hidden is
noticed.)

**`void tty_set_timing(tty_t *tty, unsigned vmin, unsigned vtime)`** /
**`void tty_get_timing(const tty_t *tty, unsigned *vmin, unsigned *vtime)`**
How a program's read behaves outside canonical mode (termios `VMIN`/`VTIME`, `vtime` in tenths of a second): `vmin` 0 with `vtime` 0 returns at once with what is queued (0 bytes if none); `vmin` 0 with a `vtime` waits that long for a first byte, then returns 0; `vmin` 1 or more waits for at least one byte. The TTY only stores them; `file_tty.c` does the waiting. Default 1, 0.

**`esp_err_t tty_set_mode(tty_t *tty, unsigned mode)`** /
**`unsigned tty_get_mode(const tty_t *tty)`**
Set or read the `TTY_*` flags. Leaving canonical mode hands a half-typed
line to readers as is. `ESP_ERR_INVALID_ARG` on unknown flags.

**`void tty_get_size(const tty_t *tty, unsigned *rows, unsigned *cols)`**
The terminal's size in character cells, 24 x 80 until the terminal reports
one. Size reports (`ESC [ 8 ; rows ; cols t`) are taken out of the input in
every mode and never reach readers; `tty_init` asks for one (`ESC [ 18 t`),
and the graphics card also sends one on its own at start, on its return to
terminal mode and after a font or resolution change. All TTYs share the one
terminal's size.

**`void tty_set_interrupt_handler(tty_interrupt_handler_t handler)`**
What Ctrl-C calls, for every TTY (proc installs it). NULL: Ctrl-C only
echoes and drops input.

**`void tty_set_foreground(tty_t *tty, int pgid)`** /
**`int tty_get_foreground(tty_t *tty)`**
The foreground process group, 0 for none. With a group set and
`TTY_SIGNALS` in the mode, Ctrl-C (any mode) echoes `^C`, drops the half-typed line and unread input, and calls the
handler with the group from the TTY's input task (the handler may block but
must not call back into this TTY). With none, or `TTY_SIGNALS` off, Ctrl-C is an ordinary byte
(passed on in raw mode, ignored in canonical mode).

---

## sd: SD card (`drivers/sd.h`)

The card as an array of 512-byte sectors on SPI3. The board boots without
a card.

**Constants:** `SD_SECTOR_SIZE` 512.

**`sd_info_t`**: `type` ("SDSC", "SDHC/SDXC"), `sector_count`, `freq_khz`,
and CID fields `manufacturer`, `oem[3]`, `name[6]`, `revision` (BCD),
`serial`, `year`, `month`.

**`esp_err_t sd_init(void)`**
Set up SPI3 and the card-detect pin. Once at boot. Does not touch the card.

**`bool sd_present(void)`**
Whether a card is in the slot (card detect, GPIO 17).

**`esp_err_t sd_start(void)`**
Power up and identify the card; again after a swap. `ESP_ERR_NOT_FOUND`:
slot empty.

**`esp_err_t sd_info(sd_info_t *info)`**
Info about the started card. `ESP_ERR_INVALID_STATE`: not started.

**`esp_err_t sd_read(uint32_t sector, void *buf, size_t count)`** /
**`esp_err_t sd_write(uint32_t sector, const void *buf, size_t count)`**
Read or write `count` whole sectors. `ESP_ERR_INVALID_STATE`: not started;
`ESP_ERR_INVALID_SIZE`: past the end of the card.

---

## gpu: graphics card link (`drivers/gpu.h`)

The byte pipe to the Fortuna Graphics Card: SPI2 mode 3 plus side pins IRQ
(low = events waiting), BUSY (high = can't take more) and RESYNC (low pulse
drops unrun bytes). Full duplex: each byte sent brings one event byte back
(0xFF = nothing). Mechanism only; the card's protocol lives in its own
project.

**Constants:** `GPU_DEFAULT_CLOCK_KHZ` 1200.

**`esp_err_t gpu_init(void)`**
Set up SPI2 and the side pins. Once at boot. Sends nothing.

**`esp_err_t gpu_transfer(const void *tx, void *rx, size_t n)`**
Exchange `n` bytes in chunks of up to 1 KB, waiting while BUSY is high
before each. `tx` NULL sends 0xFF; `rx` NULL drops replies. One transfer at
a time; others wait. `ESP_ERR_TIMEOUT`: BUSY high for 2 s (also "no card");
bytes already sent are not taken back, so resync before sending more.
`ESP_ERR_INVALID_STATE`: before `gpu_init`.

**`bool gpu_irq(void)`** / **`bool gpu_busy(void)`**
Pin levels now: events waiting / can't take bytes. False before `gpu_init`.

**`esp_err_t gpu_wait_irq(uint32_t timeout_ms)`**
Sleep until the card has events (at once if it already has).
`ESP_ERR_TIMEOUT` after `timeout_ms`; 0 only checks. One waiter at a time.

**`esp_err_t gpu_resync(void)`**
Pulse RESYNC, after any transfer in progress: the card drops unrun bytes
and waits for a new opcode.

**`esp_err_t gpu_set_clock(uint32_t khz)`** / **`uint32_t gpu_clock(void)`**
Set the SPI clock (`ESP_ERR_INVALID_ARG` outside 100–80000 kHz) / read the
clock in use (the nearest the chip makes; 0 before `gpu_init`).

**`esp_err_t gpu_terminal_mode(void)`**
Put the card in terminal mode (it shows the UART terminal): resync, send the
mode switch (`01 00`), then wait 100 ms for its terminal to start. Used at
boot and by `kshell_enter`. `ESP_ERR_INVALID_STATE` when BUSY stays high
after the resync (no card), or `gpu_transfer`'s errors. Moves to the gpu
protocol module in task 9.0.1.

---

## ds1307: real-time clock chip (`drivers/ds1307.h`)

The DS1307 on I2C (SDA 8, SCL 9, address 0x68), read and written as a
`struct tm` in local time. Copying it into `time()` is `clock`'s job.

**`esp_err_t ds1307_init(void)`**
Set up I2C and check the chip answers. Once at boot. `ESP_ERR_NOT_FOUND`:
no chip.

**`esp_err_t ds1307_get(struct tm *t)`**
Read date, time and weekday (`tm_isdst` 0). `ESP_ERR_INVALID_STATE`: clock
never set (oscillator halted, invalid registers) or `ds1307_init` failed.

**`esp_err_t ds1307_set(const struct tm *t)`**
Write date and time and start the clock; the weekday is computed.
`ESP_ERR_INVALID_ARG`: not a real date, or year outside 2000–2099.

---

## clock: system clock (`clock.h`)

Links libc's clock (`time()`, `gettimeofday()`, file dates) to the chip,
like `hwclock`. Local time, no time zone.

**`esp_err_t clock_load(void)`**
Chip → system clock. At boot, after `ds1307_init`.
`ESP_ERR_INVALID_STATE`: chip never set (or init failed); other errors if
it couldn't be read.

**`esp_err_t clock_ask(tty_t *tty)`**
Ask on `tty` for the date (`YYYY-MM-DD`) and time (`HH:MM[:SS]`), asking
again on bad input; set both clocks. Restores the TTY's mode.
`ESP_OK`; `ESP_ERR_NOT_FINISHED`: empty line or Ctrl-D, nothing changed;
the RTC's error if only the system clock was set.

**`esp_err_t clock_set(time_t seconds)`**
Set both clocks to `seconds` since 1970 (local time); programs'
`clock_settime()`. `ESP_OK`; `ESP_ERR_INVALID_ARG`, nothing changed, for a
year outside the chip's 2000..2099; the RTC's error if only the system
clock was set (logged).

---

## fs: file system (`fs.h`)

Mounts into ESP-IDF's VFS; after that, files are plain libc on Unix paths.
`/` lists mount points (read-only), `/rom` is the read-only ROM disk (one subdirectory, `test`),
`/sd`, `/sd2`... are the card's FAT partitions (read-write, UTF-8 names).

**Constants**

| Name | Value | Meaning |
| --- | --- | --- |
| `FS_PARTITION_MAX` | 4 | MBR slots on one card |
| `FS_MOUNT_MAX` | 5 | Card partitions plus `/rom` |
| `FS_SLOT_NONE` | 0xFF | `fs_mount_t.slot` of a mount not on the card |

**`fs_mount_t`**: `path[8]`, `slot` (1–4, 0 = no MBR, `FS_SLOT_NONE`),
`type` ("FAT12", "FAT16", "FAT32", "ROM"), `size`, `free` (bytes), `read_only`.

**`fs_partition_t`**: `slot`, `type` (partition type byte), `start`,
`count` (sectors), `skip` (NULL if mounted, else why not: "empty",
"not FAT", "outside the disk").

**`esp_err_t fs_mount_root(void)`** / **`esp_err_t fs_mount_rom(void)`**
Mount `/` / `/rom`. Once at boot; they stay mounted.
`ESP_ERR_INVALID_STATE`: already mounted. Under `/`, a path no mount
claims is `ENOENT` (writes `EROFS`).

**`esp_err_t fs_mount_sd(void)`**
Start the card and mount every FAT partition. `ESP_ERR_NOT_FOUND`: no card;
`ESP_ERR_INVALID_STATE`: already mounted; `ESP_ERR_NOT_SUPPORTED`: no FAT
partition. A partition that fails is logged and skipped; its name stays
unused.

**`bool fs_sd_mounted(void)`**
Whether any SD partition is mounted.

**`int fs_sd_open_files(void)`**
Files open on the card now; -1 if the VFS's table couldn't be read
(logged). Directories are not counted.

**`esp_err_t fs_unmount_sd(bool force)`**
Unmount every SD partition. With files open: `ESP_ERR_INVALID_STATE` and
nothing unmounted, unless `force`, which closes them first (FatFs data is
written; a `FILE`'s own buffer is lost; their handles become invalid).
Nothing mounted: `ESP_OK`.

**`esp_err_t fs_format_sd(void)`**
Unmount (closing files), then write a new MBR with one FAT32 partition over
the whole card. Does not mount. `ESP_ERR_NOT_FOUND`: no card;
`ESP_ERR_INVALID_SIZE`: too small for FAT32.

**`size_t fs_mounts(fs_mount_t *out, size_t max)`**
What is mounted (`/rom` included, `/` not), in path order, up to `max`.
Returns the count. The first call after a FAT mount may scan the FAT for
free space.

**`esp_err_t fs_partitions(fs_partition_t out[FS_PARTITION_MAX], size_t *count)`**
The card's partition table: 4 entries for an MBR (empty slots included), 1
for a card with no MBR. Starts the card if nothing is mounted.
`ESP_ERR_NOT_FOUND`: no card; `ESP_ERR_NOT_SUPPORTED`: sector 0 is neither
an MBR nor a FAT boot sector.

---

## file: open files (`file.h`)

What a file descriptor points to, like Linux's `struct file`: one open
terminal, VFS file, pipe end, directory or memory buffer, reference-counted. proc keeps each
process's fd table on top. Errors: `-errno`.

**Types:** `file_t` (opaque).

**`int file_open_path(const char *path, int flags, mode_t mode, file_t **out)`**
Open an absolute VFS path with `open()`'s flags and mode. 0 and the file
(one holder) in `*out`, or the VFS's error (`-ENOENT`, `-EACCES`,
`-ENFILE`...), `-ENOMEM`.

**`file_t *file_open_tty(tty_t *tty)`**
A file on a terminal (one holder); NULL when memory runs out.

**`int file_open_pipe(file_t **read_end, file_t **write_end)`**
A new 4 KB pipe, one holder per end. Reads wait for data and return 0 once
the pipe is empty and the write end closed; writes wait for room and return
`-EPIPE` once the read end is closed. Writes up to 512 bytes are atomic.
0 or `-ENOMEM`.

**`int file_open_dir(const char *path, file_t **out)`**
A directory, opened only to name paths relative to it (the `*at` calls). It
holds just the absolute path, no FatFs handle. Reads give `-EISDIR`, writes
`-EBADF`, lseek `-ESPIPE`. 0 and the file (one holder) in `*out`;
`-ENOTDIR` (not a directory), `-ENOENT`, `-ENAMETOOLONG`, `-ENOMEM`.

**`const char *file_dir_path(const file_t *f)`**
The absolute path of the directory `f` is open on, or NULL when `f` is not
a directory. Valid while `f` is.

**`int file_open_mem(const void *buf, size_t size, file_t **out)`**
A read-only file holding a copy of `size` bytes at `buf` (`fmemopen`'s
`"r"`): reads stop at `size`, writes give `-EBADF`, lseek may not pass
the end (`-EINVAL`). 0 and the file (one holder) in `*out`, or `-ENOMEM`.

**`int file_open_tmp(file_t **out)`** · **`FILE_TMP_MAX`** (1 MB)
An empty read/write file in memory (PSRAM), for `tmpfile()`. Grows as
it is written, up to `FILE_TMP_MAX` bytes (then writes give `-EFBIG`, or
`-ENOSPC` when memory runs out first); freed when its last holder closes
it. lseek may pass the end; a write there fills the gap with zeros. 0 and
the file (one holder) in `*out`, or `-ENOMEM`.

**`ssize_t file_read(file_t *f, void *buf, size_t len)`**
Bytes read, 0 at end of file, or `-errno`. Terminal and pipe reads wait
(see `file_set_wait_check`).

**`ssize_t file_write(file_t *f, const void *buf, size_t len)`**
Bytes written or `-errno` (`-EPIPE`: no reader left; `-EBADF`: a pipe's
read end).

**`off_t file_lseek(file_t *f, off_t offset, int whence)`**
Like `lseek()`. New position, or `-errno` (`-ESPIPE` on a terminal or pipe).

**`int file_stat(file_t *f, struct stat *st)`**
What `fstat()` gives: a VFS file's own, a directory's path's; a terminal
`S_IFCHR`, a pipe `S_IFIFO` (size 0), a memory file `S_IFREG` with its
size. Fields a kind doesn't know are 0. 0 or `-errno`.

**`int file_truncate(file_t *f, off_t length)`**
Cut or extend (with zeros) a file to `length` bytes, like `ftruncate()`;
the position stays. Only VFS files and temporary files (`file_open_tmp`)
can; others, and a negative length, give `-EINVAL`. 0 or `-errno`.

**`bool file_is_tty(const file_t *f)`** / **`tty_t *file_tty(const file_t *f)`**
Whether `f` is a terminal / its TTY (NULL if not one).

**`file_t *file_ref(file_t *f)`**
One more holder. Returns `f`.

**`int file_close(file_t *f)`**
Let go; the last holder closes it. 0, or the close error (buffered VFS
data couldn't be written).

**`void file_set_wait_check(bool (*check)(void))`**
The check a terminal or pipe read/write calls before starting and every
100 ms while waiting: true to go on; false drops the write and makes the
read return end of file. It may not return (proc ends a stopped process
there). NULL: always go on. Set once at boot by proc.

---

## mem: tracked memory (`mem.h`)

Allocations that remember their owner, so everything an owner took can be
freed at once. Knows nothing of processes; the caller keeps one list per
owner and serializes calls on it.

**Constants and types**

| Name | Meaning |
| --- | --- |
| `MEM_PSRAM` | 8 MB PSRAM: plenty, slower |
| `MEM_FAST` | Internal RAM: fast, small, shared with the kernel |
| `MEM_FAST_RESERVE` | 64 KB: a `MEM_FAST` allocation that would leave less free is refused |
| `mem_list_t` | One owner's blocks: `head`, `used[MEM_KINDS]` (bytes asked for, per kind) |
| `MEM_LIST_INIT` | Zero initializer for a list |

**`void *mem_alloc(mem_list_t *list, mem_kind_t kind, size_t size)`**
A new block owned by `list`. Size 0 gives a unique pointer. NULL when that
RAM runs out.

**`void *mem_realloc(mem_list_t *list, void *ptr, size_t size)`**
Resize, keeping kind and contents. `ptr` NULL: `mem_alloc(list, MEM_PSRAM,
size)`. NULL when memory runs out (`ptr` stays valid) or `ptr` isn't the
list's.

**`int mem_free(mem_list_t *list, void *ptr)`**
Free; NULL does nothing. 0, or `-EINVAL` if `ptr` isn't a live block of
`list` (nothing freed).

**`bool mem_owns(const mem_list_t *list, const void *ptr)`**
Whether `ptr` is a live block of `list`.

**`size_t mem_free_all(mem_list_t *list)`**
Free every block; returns how many.

---

## loader: program loader (`loader.h`)

Loads a position-independent ELF into PSRAM and links it against the
kernel's symbol table (`sdk/symbols.txt`, the program ABI). A module (a Lua
C module, through `dlopen`) is linked against its program's exported
functions first. Each load is a separate copy. Errors: `-errno`.

**Types:** `loader_image_t` (opaque; a program or a module).
**Constants:** `LOADER_NAME_MAX` (64), the longest missing-symbol name
`loader_load_module` reports, NUL included.

**`int loader_load(const char *path, loader_image_t **image, proc_main_t *entry)`**
Load and link. 0, the image and its `main`. `-ENOENT` (or another open
error), `-ENOEXEC` (not a program for this kernel), `-ENOSYS` (uses an
unexported symbol, named on the debug console), `-ENOMEM`.

**`int loader_load_module(const char *path, const loader_image_t *program, loader_image_t **module, char *missing, size_t missing_size)`**
Load the module at `path` (absolute) for `program` (NULL: only kernel
names). Its names resolve against `program`'s exported functions, then the
kernel's table; `environ` is `program`'s. Errors as `loader_load`; on
`-ENOSYS`, `missing` gets the first name not found. Free it with
`loader_free` before `program`.

**`void *loader_find_function(const loader_image_t *image, const char *name)`**
Address of the global function `name` defined in `image`, or NULL. Functions
only (elf_loader keeps no other symbols).

**`size_t loader_image_size(const loader_image_t *image)`**
PSRAM bytes it takes (code and data).

**`size_t loader_stack_size(const loader_image_t *image)`**
Declared stack size (`PT_GNU_STACK` `p_memsz`, from `-z stack-size=N`);
0 if none.

**`char ***loader_environ(loader_image_t *image)`**
The address of the image's own `environ` variable (NULL until set; proc
keeps it pointing at the process's environment).

**`void loader_free(loader_image_t *image)`**
Free the image. Its code must not be running.

**Exporting a symbol to programs:** add a line to `sdk/symbols.txt`: `name`
passes newlib's function through; `name kernel_function` routes the
program's `name` to a kernel function. Only add lines, never remove or
change one. A missing target fails the firmware link; a program using an
unlisted name fails its build.

---

## proc: processes (`proc.h`)

The process table on FreeRTOS tasks (one task per process). A process owns
its memory, fd table, stdio streams, current directory and environment;
whatever is left is freed when it ends. An ended process is a zombie until
its parent waits for it; children of the kernel (pid 0) and orphans are
freed at once. Errors: `-errno`.

**Constants**

| Name | Value | Meaning |
| --- | --- | --- |
| `PROC_MAX` | 16 | Table slots, zombies included |
| `PROC_STACK_MAX` | 1 MB | Largest stack a program may declare |
| `PROC_NAME_MAX` | 15 | Longer names are cut |
| `PROC_FILES_MAX` | 16 | fds per process, 0/1/2 included |
| `PROC_EXIT_INTERRUPTED` | 130 | Ctrl-C (SIGINT) |
| `PROC_EXIT_ABORTED` | 134 | `abort`, freeing memory it didn't own (SIGABRT) |
| `PROC_EXIT_KILLED` | 137 | `kill` (SIGKILL) |
| `PROC_EXIT_PIPE` | 141 | Wrote to a pipe no one reads (SIGPIPE) |
| `PROC_PGID_INHERIT` | -1 | Join the caller's group (kernel's children: a new one) |
| `PROC_PGID_NEW` | 0 | A new group named after the new pid |

A `pgid` > 0 joins that existing group (zombies count).

**Types**

- `proc_main_t` = `int (*)(int argc, char **argv)`: a program's `main`.
- `proc_state_t`: `PROC_RUNNING`, `PROC_EXITED` (zombie, ended itself),
  `PROC_KILLED` (zombie, stopped by `proc_kill`).
- `proc_info_t` (one `ps` row): `pid`, `parent` (0 = kernel), `pgid`,
  `name`, `state`, `exit_code` (once ended), `mem_psram` (malloc blocks and
  loaded code), `mem_fast` (`ace_malloc_fast` blocks).

**`void proc_init(void)`**
Set up the table, make Ctrl-C stop a TTY's foreground group, install the
file wait check. Once at boot, after `tty_init`, before any other `proc_`
call.

**`int proc_spawn(const char *name, proc_main_t entry, int argc, char *const argv[], tty_t *tty, const int stdio[3], int pgid)`**
Run `entry(argc, argv)` as a child of the caller, on an 8 KB internal
stack. `argv` is copied (`argv[argc]` is NULL). fds 0/1/2: all on `tty` if
`stdio` is NULL, else the caller's fds `stdio[0..2]` shared (as after
`dup2`; `tty` may then be NULL); no other fds. Starts in the caller's
directory with a copy of its environment, in group `pgid`.
Returns the pid (> 0), `-EAGAIN` (table full), `-EINVAL`, `-EBADF` (a
stdio fd not open in the caller, or the caller is a kernel task), `-EPERM`
(no process in group `pgid`), `-ENOMEM`.

**`int proc_spawn_file(const char *path, int argc, char *const argv[], tty_t *tty, const int stdio[3], int pgid)`**
Load the ELF at absolute `path` and run its `main` like `proc_spawn`. Named
after the file (`/rom/hello` → `hello`); the image is freed with the
process. Stack: the declared size, at least 8 KB, at most
`PROC_STACK_MAX`. Errors: `proc_spawn`'s and the loader's (`-ENOENT`,
`-ENOEXEC`, also for a stack over the limit, `-ENOSYS`...).

**`int proc_wait(int pid, int *exit_code)`**
Block until child `pid` ends, store its exit code (if non-NULL), free it.
0, or `-ECHILD` (not a child of the caller).

**`int proc_waitpid(int pid, int *exit_code, bool nohang)`**
Like `proc_wait` for child `pid`, or any child with -1. `nohang`: return 0
at once if none has ended. Returns the freed pid, 0, or `-ECHILD`. The
wait can be stopped by `proc_kill`.

**`int proc_kill(int pid, int exit_code)`**
Stop a process with `exit_code` and free what it holds. It stops at its
next terminal or pipe read/write; otherwise it is forced after a short wait
(this call may block that long). If already asked to stop, the first code
stays. 0, `-ESRCH` (no such running process), `-EINVAL` (the caller itself,
or `pid` <= 0).

**`int proc_kill_group(int pgid, int exit_code)`**
`proc_kill` every running process in group `pgid` (the caller skipped);
what Ctrl-C does. 0, or `-ESRCH` if none is running.

**`void proc_exit(int code)`** (noreturn)
End the calling process. Returning from `main` does the same.

**`int proc_self(void)`**
The caller's pid; 0 for a kernel task.

**`size_t proc_list(proc_info_t *out, size_t max)`**
Up to `max` rows, by pid. Returns how many.

**`int proc_chdir(const char *path)`**
Change the caller's current directory (absolute or relative). 0,
`-ENOENT`, `-ENOTDIR`, `-ENAMETOOLONG` (over `PATH_SIZE` - 1 resolved),
`-ESRCH` (kernel task).

**`int proc_getcwd(char *buf, size_t size)`**
Copy the caller's current directory. 0, `-ERANGE` (doesn't fit), `-ESRCH`
(kernel task).

---

## lib: helpers (`path.h`, `utf8.h`)

Pure C, no ESP-IDF; host-tested.

**`PATH_SIZE`** 256: bytes for a path, `\0` included; the longest the
kernel takes.

**`bool path_resolve(const char *cwd, const char *path, char *out, size_t size)`**
Resolve `path` (absolute, or relative to `cwd`) to a clean absolute path:
no `.`, `..`, repeated or trailing slashes; `..` at the root stays there;
empty `path` gives `cwd`. False if it doesn't fit in `size` at any step
(even one a later `..` undoes); `out` is then undefined.

**`UTF8_MAX`** 4; **`utf8_decoder_t`**: `buf[UTF8_MAX]`, `len`, `need`
(0 between characters).

**`void utf8_reset(utf8_decoder_t *d)`**
Start with no character under way.

**`size_t utf8_feed(utf8_decoder_t *d, char c)`**
Add a byte. Returns the length of the character now complete in `d->buf`,
or 0 (still under way, or dropped). Silently drops malformed input: stray
continuation bytes, invalid lead bytes, overlong forms, surrogates, code
points above U+10FFFF; a byte that cuts a character short starts over.

**`size_t utf8_last_start(const char *text, size_t len)`**
Where the last character of valid UTF-8 `text[0..len)` starts; 0 if empty.

---

## kshell: kernel shell (`kshell.h`)

Not started at boot: entered on demand, on its own TTY (`TTY_KSHELL`).

**`esp_err_t kshell_init(void)`**
Start the launcher task that brings kshell up on request, and make the BOOT
button (GPIO 0, falling edge) such a request. Once at boot, after
`proc_init`. A button that can't be set up is logged, not an error;
`ESP_ERR_NO_MEM` when the task can't be created.

**`void kshell_enter(void)`**
Switch the graphics card to terminal mode, start kshell as a process (parent:
the kernel) on `TTY_KSHELL`, and show that TTY. Nothing if kshell is
running already. Returns at once; any task. Exported to programs as
`ace_kshell()` (`<ace.h>`).

**`void kshell_run(tty_t *tty)`**
Print the banner, then read and run commands from `tty` until `exit`. The
history and current directory stay for the next run. Boot calls it directly
only if `kshell_init` failed.
