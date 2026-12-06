# Features

Everything implemented so far, by layer. Keep it up to date: add, change or remove an entry whenever a feature lands or changes.

## 1. Platform and build
- ESP-IDF v6.1.1 project for the ESP32-S3 N16R8, wrapped in a Makefile (`make`, `make test`, `make monitor`, `make serial`).
- The firmware is one ESP-IDF component; public headers in `src/kernel/`, sources in one folder per module.
- Custom partition table: the firmware takes the whole 16 MB flash. CPU at 240 MHz.
- Firmware version 0.1, with a build time stamped on every build.
- Host unit tests for most modules (`make test`).
- Board test tool `src/tools/kshell-drive.sh`: types commands into kshell over the debug USB port and prints the replies.

## 2. Drivers (`src/kernel/drivers/`)
| Driver | What it does |
|---|---|
| **tty** | Terminal on UART0, with two virtual TTYs (tty0 everyday, tty1 kshell's) shown one at a time: keys go to the shown one, the hidden one's writes wait. Canonical (line) mode with echo, Backspace, Ctrl-U; raw mode. Ctrl-C stops the foreground process group (exit 130); Ctrl-D is end of file. UTF-8 input. All terminal traffic mirrored to the debug console. Optional input from the debug USB port (for automated tests). |
| **sd** | SD card over SPI3: start, card info, read and write sectors. |
| **ds1307** | Real-time clock chip over I2C (GPIO 8/9). |
| **gpu** | Link to the Pico graphics card: SPI2, full-duplex transfers in 1 KB chunks with BUSY flow control, IRQ wait, resync, adjustable clock. Boot and entering kshell switch the card to terminal mode (`gpu_terminal_mode`). |

## 3. Kernel services
- **clock**: system time loaded from the DS1307 at boot; asks for the date if the chip was never set. Files get real dates.
- **fs**: one directory tree with mount points (`/`, `/sd`, `/sd2`..., `/rom`). FAT partitions on the SD card, read-write (FatFs): partition table, format, eject (refused with files open unless forced), free space, UTF-8 names. **ROM disk** `/rom`: the `src/rom/` folder packed into the firmware, read-only; one subdirectory level (`test`).
- **mem**: tracks every block a program allocates. `malloc` in PSRAM, `malloc_fast` in internal RAM (64 KB reserve) (`<ace.h>`, which also has `ace_kshell()`). All freed when the process ends; a bad `free` ends it with 134.
- **proc**: process table on FreeRTOS tasks. `spawn`, `wait`/`waitpid`, `kill`, `exit`, `self`, `list`; zombies and orphans. Process groups: Ctrl-C stops the terminal's foreground group (a whole pipeline). Per-process environment, copied from the parent at spawn (`getenv`, `setenv`, `unsetenv`, `putenv`, `environ`). Per-process C library state (newlib). On exit, memory freed and files closed; stack high-water mark logged.
- **file** and per-process environment: reference-counted open files (kinds: terminal, VFS file, pipe, directory). Per-process fd table (16 entries, fds 0/1/2 on its TTY) and current directory inherited from the parent. Exported to programs: `open read write close lseek isatty fileno fdopen chdir getcwd pipe`. Opening a directory read-only gives a **directory fd** (holds only its path), used by the `*at` calls: `openat fstatat faccessat unlinkat fdopendir` (`AT_FDCWD` too).
- **Pipes**: 4 KB buffer in PSRAM; reads see end of file once the write end closes; writes up to 512 bytes are atomic. Writing to a pipe no one reads ends the writer with 141. `proc_spawn` takes three fds that become the child's stdin/stdout/stderr.
- **Terminal control for programs** (termios subset, `<termios.h>` from `src/programs/include/`): `tcgetattr`/`tcsetattr` honor `ICANON`, `ECHO` and `VMIN`/`VTIME` (read returns at once or after a timeout with 0 bytes); other flags are accepted and ignored, `TCSADRAIN`/`TCSAFLUSH` act as `TCSANOW`. Ctrl-C follows the foreground group (`tcsetpgrp`), not `ISIG`. A program that ends in raw mode leaves the terminal raw; `sh` restores it before each command. No window size yet.
- **More C library for programs** (tasks 3.3.12-3.3.36): `fstat` (VFS files; terminals `S_IFCHR`, pipes `S_IFIFO`), `fmemopen` (read-only, `"r"`/`"rb"`; reads a copy through an fd, closed with the process), `clock_settime` (sets the system clock and the DS1307; `EINVAL` outside 2000..2099, `EIO` if only the system clock took it), `sysconf` (`_SC_ARG_MAX` 16384, `_SC_OPEN_MAX` 16), `getpwnam`/`getgrnam` (NULL), `strtoll`, `strnlen`, `strcasecmp`, `strncasecmp`, `fnmatch`, and the wide-character functions musl's regex uses. `stat`'s `st_blocks` is the size in 512-byte units (FAT's stat leaves it 0). `sleep`/`usleep` wait in 100 ms steps, so Ctrl-C or `kill` stops a sleeping program at once.
- **Program-facing spawn**: a `posix_spawn`/`posix_spawnp` subset (`adddup2` onto 0–2, `POSIX_SPAWN_SETPGROUP`), `waitpid` (`WNOHANG`), `getpid`, `tcsetpgrp`/`tcgetpgrp`; also `stat`, `access`.
- **Files and directories for programs**: `stat`/`lstat` (with `st_dev`/`st_ino` made up from the path: hash of the mount point / of the whole path, as FAT has no inodes), `opendir`/`readdir`/`closedir`, `mkdir`, `rmdir` (`ENOTEMPTY`, `ENOTDIR`), `unlink` (`EISDIR` on a directory), `creat`, `rename` (replaces an existing file or empty directory, as POSIX says; not atomic on FAT), `utimensat` (modification time; `UTIME_NOW`/`UTIME_OMIT` as on Linux). FAT has no owners, modes or links: `chmod`/`chown`/`lchown` succeed doing nothing, `umask` is always 022, `symlink`/`mknod` fail with `EPERM`, `readlink` with `EINVAL`.
- **loader**: loads ELF programs into PSRAM (Espressif `elf_loader`). Programs see only the symbols in `symbols.txt` (build fails on a missing one). Stack size declared in the ELF file. Workaround for an `elf_loader` bug.
- **lib**: UTF-8 helpers, path resolver.

## 4. kshell (kernel shell, frozen)
Not started at boot. Entered with the **BOOT button** (GPIO 0) or from a program (`ace_kshell()`, sh's `kshell`): it switches the graphics card to terminal mode and takes the serial terminal over on its own virtual TTY (tty1), on the terminal's alternate screen, with the banner. Meanwhile the shell and its programs keep running but pause at their next terminal write; `exit` brings the previous screen back and they go on. Runs as a process whose parent is the kernel. Own line editor with history (kept between visits); the prompt shows the current directory.
- Inspection: `ram`, `wram`, `mmap`, `heap`, `tasks`, `ps`, `part`, `sd`, `sdr`, `gpu`.
- Files: `ls`, `cat`, `catb`, `cd`, `pwd`, `mkdir`, `rm`, `rmdir`, `cp`, `mv`, `write`, `mount`, `eject`, `format`.
- System: `date`, `kill`, `help`, `exit`.
- Runs programs by name or path, each in its own process group; `&` for background. Ctrl-C stops long output.

## 5. Programs (`src/rom/`, installed in `/rom`)
- **init** (`/rom/init`), process 1, started at boot: sets `PATH=/rom` and runs `/rom/sh` on the terminal, starting a new one whenever it exits (after a 5 s pause if it ended within 2 s). If init can't start, boot enters kshell.
- `/rom/tests/` (a fixed directory of the ROM disk, not on `sh`'s PATH): `hello`, `count`, `upper` (demos), `leak`, `fdtest`, `pipetest` (kernel test programs), `hello.txt`.
- **Lua 5.5.1**: REPL, scripts, `require`; all standard libraries.
- **sh**, the shell (started by init at boot): quotes, variables (`NAME=value`, `$NAME`, `${NAME}`, `$?`), PATH lookup (current directory first, default `/rom`), `|`, `<`, `>`, `>>`, `&`, `;`, built-ins `cd pwd exit unset set jobs kshell`, background job notices, `PS1` prompt (`\w`). Ctrl-C stops the whole foreground pipeline, never the shell. Line editor (raw terminal while typing, line mode while a command runs): cursor keys, Home/End, Delete, Backspace, Ctrl-A/E/K/U, Up/Down history (32 lines), **Tab completion** (first word: built-ins and programs in the current directory and `PATH`; other words: files and directories, spaces escaped with `\`; one match completes, several complete the common prefix, a second Tab lists them), **Ctrl-L** clears the screen, Ctrl-C drops the line, Ctrl-D on an empty line exits. Lines that wrap past the screen edge are not redrawn correctly (the TTY has no size yet).
- **sbase tools** (`src/sbase/`, suckless sbase `c546c3a`, unchanged except small patches marked `ACE PATCH`): the build makes one ELF per tool named in `sbase_tools` in `main/rom.cmake`: `echo`, `true`, `false`, `cat`, `ls`, `pwd`, `mkdir`, `rmdir`, `rm`, `cp`, `mv`, `touch`, `head`, `tail` (`-f` too), `wc`, `grep`, `sed`, `sort`, `uniq`, `cut`, `tr`, `tee`, `od`, `cmp`, `basename`, `dirname`, `date` (shows the time; `date mmddHHMM[[CC]yy]` sets the system clock and the DS1307), `sleep`, `printf`, `test` and `[`, `env` (`env CMD` runs the command and ends with its status), `printenv`, `which`, `find` (`-exec ... ;` and `+`; quote the `;` in sh), `xargs`, `du`, `seq`, `strings`. Not supported by sbase: GNU `od -t x1z` (use `od -A x -t x1 -t c`), `test -a`/`-o`. Port code in `src/sbase-port/`: a header forced into every file (newlib gaps: `SSIZE_MAX`, `_POSIX_ARG_MAX`, `UTIME_NOW/OMIT`, `mknod`, `<sys/sysmacros.h>`; `PATH_MAX` is 256, the kernel's limit); `strndup`, `getline`, `getdelim`, `tsearch` on the program's own `malloc`, so the kernel tracks their memory; POSIX `basename`/`dirname`; a fixed-width `strptime` (`touch -t`); **musl 1.2.5's regular expressions** (`regcomp`/`regexec`, POSIX basic and extended, for `grep` and `sed`; `src/sbase-port/musl/`). Patches: `fork`+`execvp` replaced by `posix_spawnp` in `env`, `find`, `xargs`; `env -i` empties the environment through `unsetenv`; `touch` sets a new file's time by name (no `futimens`); `od -t x1` reads its size digit. Tree walks (`ls -R`, `rm -r`, `cp -r`, `mv`, `du`, `find`) have stacks sized for the deepest possible tree; `rm -r`, `du` (and `mv` across volumes) stop at 13 directory levels (one fd per level, 16 fds); `find` keeps no fds open and goes deeper.

## 6. Docs
- Design docs per module (`doc/modules/`), decision log, open questions, roadmap (`doc/TASKS.md`).
- System documentation snapshots: `manual/programming.md`, `manual/kernel.md`.
- Kernel API reference, kept up to date: `manual/kernel-api.md`.

- **Directories for programs**: `opendir`/`readdir`/`closedir` read the whole listing into the program's tracked memory (a snapshot; FAT has no `.`/`..` entries, so `ls -a` doesn't show them), `lstat` is `stat`, `readlink` fails with `EINVAL` (no links), `getpwuid`/`getgrgid` return NULL (`ls -l` prints numbers). `ls` (sbase) lists files, `-l` with mode, size and date, `-R`, and so on; on a terminal (not in a pipe, and not with `NO_COLOR` set) directories are bold blue and links cyan (a patch in `src/sbase/ls.c`; the file system has no execute bits, so programs are not colored).
- **sbase error messages** print the reason (`cat: open /x: No such file or directory`).
