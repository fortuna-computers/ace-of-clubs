# unistd.h

File descriptors, the current directory, processes and the terminal. `fcntl.h` has the calls that open files: see [fcntl.h](fcntl.md).

## Functions

**Files and directories:** `read`, `write`, `close`, `lseek`, `isatty`, `chdir`, `getcwd`, `pipe`, `dup`, `dup2`, `access`, `ftruncate`, `fsync`, `faccessat`, `unlinkat`

**Processes and the terminal:** `getpid`, `tcgetpgrp`, `tcsetpgrp`, `tcgetattr`, `tcsetattr`, `ioctl`, `sysconf`, `gethostname`

**Time:** `sleep`, `usleep`

**Random bytes:** `getentropy`

**Not supported:** `fork`, `exec*`, `getppid`, `getuid`, `geteuid`, `getgid`, `fdatasync`, `sync`, `truncate`, `pread`, `pwrite`, `readv`, `writev`, `dup3`, `pipe2`, `alarm`, `pause`, `ttyname`, `setsid`, `setpgid`, `getopt`

## Different from POSIX

- There is no `fork` and no `exec`: start programs with `posix_spawn` ([spawn.h](spawn.md)).
- `close` on a descriptor another thread is blocked on (a `read`, an `accept`) is safe and does not wake that thread: the blocked call keeps the file open until it returns.
- At most 16 file descriptors per process (`sysconf(_SC_OPEN_MAX)`). Descriptors 0, 1 and 2 are the process's terminal, or what the parent gave it.
- `getcwd(NULL, size)` fails with `EINVAL` (it does not allocate).
- `access` and `faccessat`: `R_OK` passes for whatever exists. `W_OK` fails with `EROFS` on `/` and `/sys` and with `EACCES` on a read-only file. `X_OK` fails with `EACCES` on a file without the execute bit ([sys/stat.h](sys-stat.md)); folders pass. There is one user, so `AT_EACCESS` changes nothing.
- `ftruncate` works on files on `/sd`.
- `fsync` flushes a file on `/sd` to the card. On a temporary file (`tmpfile`) or a directory it does nothing and returns 0; on a terminal, pipe or socket it fails with `EINVAL`.
- `sleep`, `usleep` and `nanosleep` return early when Ctrl-C or `kill` stops the process; the remaining time reported is always 0. A sleep lasts at least 10 ms, one tick of the system clock ([time.h](time.md)).
- `sysconf` knows `_SC_ARG_MAX` (16384) and `_SC_OPEN_MAX` (16); anything else fails with `EINVAL`.
- `getentropy(buf, len)` fills `buf` from the hardware random number generator; `len` is at most 256 (more fails with `EINVAL`), and a null `buf` fails with `EFAULT`. The bytes are truly random while Wi-Fi is on (the radio feeds the generator); with Wi-Fi off it was seeded only once, at boot. There is no `/dev/random`.
- `gethostname` gives the setting `wifi.hostname` (or its default).
- `tcgetattr` and `tcsetattr`: see [termios.h](termios.md). `ioctl`: `TIOCGWINSZ` on terminals, and a few socket requests (`FIONBIO`); any other request fails with `ENOTTY`.
- `tcsetpgrp(fd, 0)` means "no foreground group" (not POSIX); there are no sessions or controlling terminals.
- A write to a pipe no one reads ends the process with 141 (there is no `SIGPIPE`).
