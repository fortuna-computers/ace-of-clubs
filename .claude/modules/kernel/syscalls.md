# System calls (the program ABI)

Part of the kernel. See [design.md](../../design.md) for the overview.

The ABI is everything a program built with the SDK (`sdk/`) relies on: the symbols it may call, the headers that declare them, and the shape of the program file. This page is the ABI's documentation (task 4.1). Related: [loader](loader.md) (resolves the symbols), [processes](processes.md), [files](files.md).

## Status: v1, draft

`ACE_API_VERSION` is 1. v1 is **not frozen**: until it is, a symbol may still be removed or change meaning, recorded in DECISIONS (as `malloc_fast` → `ace_malloc_fast` and `clock()` were). When v1 freezes is an open question (OPEN_QUESTIONS, "ABI v1 freeze").

## Where the ABI lives

- **`sdk/symbols.txt`** is the source of truth: one exported symbol per line. A bare name passes newlib's function through (`strlen`); `NAME TARGET` makes `NAME` mean the kernel's `TARGET` (`fopen proc_fopen`). The firmware build generates the loader's table from it (`kernel/loader/symbols.cmake`); the SDK's recipes check every program against it after linking and fail naming any symbol that is not there. This page doesn't repeat the list.
- **`sdk/include/`**: newlib's headers cover standard C and the POSIX calls; on top, `<ace.h>` (core), `<ace/AREA.h>` per kernel area, and the system's own `<termios.h>`, `<sys/ioctl.h>`, `<dlfcn.h>`. A header comment states each call's errors and limits.
- **The program file** (`sdk/README.md`): an ELF shared object for the ESP32-S3 (Xtensa), entry `main(argc, argv)`, linked with no C library (every undefined name goes to the loader), libgcc linked into each program, `rodata_align.c` linked in. Stack 8 KB by default, set in the `PT_GNU_STACK` header, at most 1 MB. Build flags `-std=gnu23 -Os -Wall -Wextra -Werror` (DECISIONS 2026-12-05, final).
- **Lua C modules** (`.so`): built the same way; they may also use `lua_*`, `luaL_*`, `luaopen_*`, which the loader finds in the `lua` process that loads them ([loader](loader.md)). Lua's C API is Lua's ABI, not ours.

## Versioning

- `ACE_API_VERSION` in `<ace.h>` is for checks at build time (`#if ACE_API_VERSION >= 2`). There is no version call at run time: a program that uses a symbol the running kernel lacks is refused by the loader, naming the symbol (DECISIONS 2026-12-05, `<ace.h>`).
- Once v1 is frozen: lines in `symbols.txt` are only added, never removed; an exported call never changes its signature or meaning; each release that adds calls raises `ACE_API_VERSION`. An ABI struct never changes either: a new field means a new struct and a new call.

## Conventions

- **Standard names first.** Where C or POSIX has the call, programs get it under its standard name, with the standard meaning (`kill`, `posix_spawn`, `dlopen`, `clock_settime`). The system's own calls start with `ace_`, so none clashes with a program's names.
- **Errors**: `ace_` calls return -1 and set `errno` (a call that returns a count returns the count; a `bool` call can't fail).
- **ABI types of their own**: `ace_` calls take and fill structs defined in the SDK headers (`ace_proc_info_t`, `ace_mount_t`, `ace_partition_t`, `ace_sd_info_t`, `ace_config_entry_t`, `ace_wifi_status_t`, `ace_wifi_ap_t`, `ace_ntp_status_t`, `ace_tls_opts_t`, `ace_tls_info_t`, `ace_utf8_decoder_t`), never the kernel's, so the kernel's structs can change (`proc_ace.c` copies across and checks the sizes of the types mapped straight in).
- **A process owns what it gets.** `malloc`, `open`, `fopen`, `opendir`, `dlopen` and the rest are the kernel's tracked versions, freed and closed when the process ends. A call that would hold a resource the kernel doesn't track is not exported (`symbols.txt` header).
- **Paths**: every call that takes a path is the kernel's, so a relative path starts at the process's current directory.
- **Machine-wide calls are open to every program** (no ownership; DECISIONS 2026-12-06): ejecting or formatting the card closes other programs' files; the header says so.
- **Calls with nothing behind them stay exported** when they fail the way the standard allows, so they can be filled in later without breaking a program (DECISIONS 2026-12-05).

## What v1 contains

| Area | Header | What | Notes |
|------|--------|------|-------|
| C library | `<stdio.h>`, `<stdlib.h>`, `<string.h>`, `<ctype.h>`, `<math.h>`, `<time.h>`, `<setjmp.h>`, `<locale.h>`, `<wchar.h>`, `<wctype.h>` | Common stdio, stdlib, string, ctype, math, time; a few wide-char calls (for musl's regex) | Plus newlib internals the macros expand to: `__errno`, `__getreent` (the process's own `stdin`/`stdout`/`stderr`), `_ctype_`. `environ` is the process's own. |
| Memory | `<stdlib.h>`, `<ace.h>` | `malloc` family in PSRAM; `ace_malloc_fast` in internal RAM | [memory](memory.md) |
| Files | `<fcntl.h>`, `<unistd.h>`, `<sys/stat.h>`, `<dirent.h>` | File descriptors, `*at` calls, directories, `stat`, `ftruncate`, `fcntl` (`F_DUPFD`, `F_GETFD`/`F_SETFD`, `F_GETFL`/`F_SETFL`), `dup`, `dup2` | FAT has no links, devices or permissions: see below. [files](files.md) |
| Terminal | `<termios.h>`, `<sys/ioctl.h>`, `<pty.h>`, `<ace/tty.h>` | `tcgetattr`/`tcsetattr`, `tcgetpgrp`/`tcsetpgrp`, `openpty`, `ioctl` (`TIOCGWINSZ`, `TIOCSWINSZ` on a pty; `FIONBIO`, `FIONREAD` on sockets), `ace_tty_is_shown` | [terminal](terminal.md) |
| Processes | `<spawn.h>`, `<sys/wait.h>`, `<signal.h>`, `<stdlib.h>`, `<ace/proc.h>` | `posix_spawn` subset, `waitpid`, `getpid`, `exit`, `abort`, `system`, `kill`, `ace_proc_list`, `ace_reboot`, `ace_halt` | [processes](processes.md) |
| Time | `<time.h>`, `<unistd.h>` | `time`, `clock_gettime`, `clock_settime` (also sets the DS1307), `clock` (the process's CPU time), `sleep`, `usleep`, `nanosleep` (killable; `*remaining` always 0), `gettimeofday` | [clock](clock.md) |
| Threads | `<pthread.h>`, `<sched.h>`, `<threads.h>` | pthreads subset (threads, attributes for stack size and detach state, mutexes, condition variables, `pthread_once`, keys), `sched_yield`; all of C11 `<threads.h>` | Calls return an errno value. 8 per process, 64 in all. Cancellation, thread signals, scheduling and `setstack` fail with ENOTSUP; no `thread_local`. [processes](processes.md) |
| Message queues | `<mqueue.h>` | `mq_open`, `mq_close`, `mq_unlink`, `mq_send`, `mq_receive`, `mq_timedsend`, `mq_timedreceive`, `mq_getattr`, `mq_setattr`, `mq_notify` | `mqd_t` is an fd (`read`/`write` are one message); freed on its last close; priority 0 only; `mq_notify` ENOSYS. [ipc](ipc.md) |
| Waiting on fds | `<poll.h>`, `<sys/poll.h>`, `<sys/select.h>` | `poll`, `select` | Pipes, terminals, queues and sockets wait; other kinds are always ready; at most 64 entries per `poll`, `FD_SETSIZE` 64. [open files](files.md) |
| Sockets | `<sys/socket.h>`, `<netinet/in.h>`, `<netinet/tcp.h>`, `<arpa/inet.h>`, `<netdb.h>` | `gethostname` (the `wifi.hostname` setting, or `ace-of-clubs`), `socket`, `bind`, `listen`, `accept`, `connect`, `shutdown`, `send`, `recv`, `sendto`, `recvfrom`, `sendmsg`, `recvmsg`, `getsockopt`, `setsockopt`, `getsockname`, `getpeername`; `getaddrinfo`, `freeaddrinfo`, `gai_strerror`, `getnameinfo`, `gethostbyname`; `inet_pton`, `inet_ntop`, `inet_addr`, `inet_aton`, `inet_ntoa` | lwIP's structs and numbers (`net_abi.h`); a socket is an fd; IPv4, IPv6, raw; 16 in the system; no SIGPIPE; `getnameinfo` numeric only; no `socketpair`, `gethostbyaddr`, `h_errno`. [networking](networking.md) |
| Modules | `<dlfcn.h>` | `dlopen`, `dlsym`, `dlclose`, `dlerror` | Functions only; one copy per process. [loader](loader.md) |
| Monitor | `<ace.h>` | `ace_kshell` | Hands the terminal to kshell. |
| SD card | `<ace/fs.h>`, `<ace/sd.h>` | `ace_fs_mounts`, `_mount`, `_eject`, `_format`, `_partitions`, `_open_files`; `ace_sd_present`, `_info`, `_read`, `_write` | Machine-wide; raw writes refused (EBUSY) while mounted. [filesystem](filesystem.md), [drivers](drivers.md) |
| Settings | `<ace/config.h>` | `ace_config_has`, `_get`, `_set`, `_unset`, `_entry` | `/sys/etc` under `/sd/etc`; writes go to `/sd/etc/system.conf`. [config](config.md) |
| I2C bus | `<ace/i2c.h>` | `ace_i2c_transfer`, `ace_i2c_scan` | Machine-wide; the kernel's devices (0x68, the clock) EACCES. [drivers](drivers.md) |
| Wi-Fi | `<ace/wifi.h>` | `ace_wifi_connect`, `_on`, `_off`, `_forget`, `_scan`, `_status` | Machine-wide; connect returns at once (poll status); on/off save `wifi.enabled`. [networking](networking.md) |
| NTP | `<ace/ntp.h>` | `ace_ntp_sync` (returns at once), `ace_ntp_status` | Machine-wide; settings `clock.utc_offset`, `ntp.*`. [clock](clock.md) |
| TLS | `<ace/tls.h>` | `ace_tls_start(fd, opts, err, errlen)` upgrades a connected TCP socket in place, `ace_tls_info` | Client only; the session belongs to the socket fd. 8 in the system (ENFILE); EALREADY for an fd already TLS (seen only while a slot is free). `FIONREAD` on a TLS fd still counts raw bytes. A non-blocking write that gets EAGAIN must be retried with the same bytes. [networking](networking.md) |
| Graphics card | `<ace/gpu.h>` | `ace_gpu_terminal_mode` | Drawing waits for 9.0.1 (planned). |
| Helpers | `<ace/utf8.h>`, `<ace/path.h>` | `ace_utf8_reset`, `_feed`, `_last_start`; `ace_path_resolve` | The kernel's own copies, mapped straight in. |

### Calls that do less than the standard allows

Each fails or does nothing in a way the standard permits; the `symbols.txt` line or the header says which.

- `signal`: ENOSYS (no handlers). `kill(pid, sig)` ends its target with exit code 128 + sig; its limits are in OPEN_QUESTIONS ("`kill()` limits").
- A process the kernel ends gets 128 + the matching signal as its exit code, reported by `waitpid` as a normal exit (`WIFSIGNALED` is never true): 130 Ctrl-C, 132 illegal instruction, 134 `abort` or a bad `free`, 135 bus error (a load the memory can't serve, e.g. a byte from ROM code), 136 integer divide by zero, 137 `kill`, 139 bad address, 141 broken pipe. The CPU faults (132, 135, 136, 139) are task 6.1; see [processes](processes.md).
- `setlocale`: only `"C"`. `tmpnam`: NULL. `tmpfile`: a memory file of up to 1 MB.
- `umask` always 022; `chmod`, `chown`, `lchown` succeed and do nothing; `symlink`, `mknod` fail with EPERM; `utimensat` sets only the modification time.
- `getpwuid`, `getgrgid`, `getpwnam`, `getgrnam`: NULL (one user, no names; `ls` prints numbers).
- `sysconf`: `_SC_ARG_MAX`, `_SC_OPEN_MAX`; others EINVAL. `fmemopen`: `"r"`/`"rb"` only.
- `posix_spawn`: file actions dup2 and close only; the only attribute flag is `POSIX_SPAWN_SETPGROUP`.
- `fcntl`: `FD_CLOEXEC` is accepted and not kept (`F_GETFD` gives 0: no exec); `O_NONBLOCK` is kept only by queues and sockets; other kinds' `F_GETFL` says `O_RDWR`. `dup2` onto an fd under a stdio stream moves the stream with it (`dup2(s, 1)` sends `printf` to `s`); `dup` and `F_DUPFD` don't.
- Sockets: a send to a closed connection fails (EPIPE, ECONNRESET or ENOTCONN) and never ends the process; `getaddrinfo` takes port numbers only and gives one family per name; `IP_PKTINFO` is off in lwIP.
- Threads: `pthread_attr_getstacksize` gives 0 until set (meaning main's size); condition variables use only `CLOCK_REALTIME`; `thrd_sleep` never reports an interruption (a kill ends the process).

## Not in v1

Waiting for a task or a program that needs it: graphics drawing and key events (9.0.1, which covers 9.0.2), heap and task information (DECISIONS 2026-12-06), audio (11), shared libraries (14.9).

## Adding a symbol

1. Add the line to `sdk/symbols.txt` in its area, with a comment if it does less than the standard allows.
2. A standard call: the kernel's version if it touches files, paths, memory or the process; newlib's if it is pure. A system call: an `ace_` wrapper in `proc_ace.c` with an ABI type if it returns a struct, declared in its `<ace/AREA.h>` with its errors.
3. Once v1 is frozen: raise `ACE_API_VERSION`.
4. Update this page's table if a new area or header appears.

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-04, Exported symbols (ABI).** Programs link against one table owned by us, generated at build time from a plain list file: each line names a symbol, either passed through to newlib (`sin`) or mapped to a kernel function (`printf os_printf`). `elf_loader`'s own libc and ESP-IDF tables are off. Why: the ABI is explicit and only grows; overriding a C function is one line.
- **2026-12-05, fd calls exported.** `open`, `close`, `read`, `write`, `lseek`, `isatty`, `fileno`, `fdopen`, `chdir`, `getcwd`; `remove`/`rename` become the kernel's to resolve relative paths. `dup`/`dup2` wait until the shell shows how spawn passes fds. Why: each export is permanent ABI.
- **2026-12-05, Exports come with the tool that needs them.** Task 2.6's batch of exports is dropped: each coreutils task (3.3.x) exports the calls it needs, listed in its task from the 2.5 audit (`.claude/modules/apps/coreutils.md`). Why: every export is permanent ABI, so add only what a real program uses, when it is ported and tested.
- **2026-12-05, `sleep`/`usleep` are the kernel's.** They wait in 100 ms steps and check for a kill between them, so Ctrl-C stops `sleep 30` or `tail -f` at once instead of the 2 s force-stop. Same meaning as newlib's (symbols.txt line changed, like `remove`).
- **2026-12-05, `ftruncate` exported.** neatvi saves in place and then truncates; `file_truncate` (VFS files only, `EINVAL` otherwise).
- **2026-12-05, ABI review (4.1), first part.** The exported symbol list stays as it is (nothing removed), and all of the OS's public functions will be added (which ones touch the whole machine: still in review). Program build flags (`-std=gnu23 -Os -Wall -Wextra -Werror`, libgcc in each program) are final. `<ace.h>`'s name and place are still open.
- **2026-12-05, C library calls with nothing behind them stay exported.** A call that fails the way the standard allows (`signal` ENOSYS, `tmpnam` NULL, `setlocale` only `"C"`) can be implemented later without breaking a program. Two got real versions at once: `tmpfile()` and `system()` (below).
- **2026-12-05, `system()` runs `/sys/sh -c`.** In the caller's process group, so Ctrl-C stops both (no signals to ignore it with; Andre's choice); returns the wait status (`WEXITSTATUS`), -1 if the shell can't start; `system(NULL)` is 1 when `/sys/sh` exists. Lua's `os.execute` decodes the status through `rom/lua/lua_ace.h` (forced include; upstream files unchanged).
- **2026-12-05, `clock()` is the process's CPU time.** `clock` → `proc_clock`: the task's FreeRTOS run-time counter (esp_timer, µs) / 1000 (`CLOCKS_PER_SEC` 1000), after a yield that brings the counter up to now. Why: what the C standard says (newlib's counted from boot for every process); changed before the ABI is frozen, so no program depends on the old meaning.
- **2026-12-05, `<ace.h>`.** Every Ace of Clubs call for programs starts with `ace_` (`malloc_fast` renamed `ace_malloc_fast`; ABI v1 not frozen yet), so none clashes with a program's names. `<ace.h>` holds the core; each other area gets its own `<ace/AREA.h>`, included only by programs that use it (no umbrella). `ACE_API_VERSION` (1) for build-time checks; no runtime version call, the loader's "symbol not found" stays the runtime check. The headers stay in `src/programs/include/` until the SDK (4.2) picks its folder. Andre's choices.
- **2026-12-06, Kernel functions for programs (ABI review 4.1).** Machine-wide and other kernel functions reach programs as thin `ace_` wrappers in `<ace/AREA.h>` (any program may call them; no ownership), with ABI types of their own (`ace_proc_info_t`, `ace_mount_t`, `ace_partition_t`, `ace_sd_info_t`), so the kernel's structs can change after v1 is frozen; a new field means a new call. Errors are -1 and errno. Exported: `ace_proc_list`; `ace_tty_is_shown` (switching stays with `ace_kshell`); the card's mount/eject/format/mounts/partitions/open-files; raw SD sectors, writes refused (EBUSY) while the card is mounted; of the gpu only `ace_gpu_terminal_mode` (the raw link stays private until the protocol module, 9.0.1); `ace_utf8_*` and `ace_path_resolve` (the kernel's own copies, mapped straight in). Stopping a process is POSIX `kill(pid, sig)`: no handlers, a signal ends its target with 128 + sig. Heap and task information wait for a program that needs them. Andre's choices.
- **2026-12-06, ABI v1 documented, not frozen (task 4.1 done).** `.claude/modules/kernel/syscalls.md` documents v1 (`sdk/symbols.txt` stays the list); v1 stays a draft, so symbols may still be removed or change meaning, until a freeze point is named (OPEN_QUESTIONS "ABI v1 freeze"). Andre's choice.
