# Open files and file descriptors

Part of the kernel. See [design.md](../../design.md) for the overview.

The Unix model: each process has its own table of **file descriptors** (fds), small numbers that point to kernel **open files**. `read(fd)` and `write(fd)` do whatever the open file's kind does, so a program never knows whether fd 1 is the terminal, a file or (later) a pipe. That is what the shell's `>` and `|` will rely on (tasks 2.4, 3.2).

## Open files: the `file` module

Interface: `src/kernel/file.h`. Code: `src/kernel/file/`.

- A `file_t` is one open thing, like Linux's `struct file`: a table of operations per kind (`file_own.h`: read, write, lseek, close) plus the kind's data. Kinds now: **VFS file** (`file_vfs.c`: holds one fd of ESP-IDF's global VFS table; plain POSIX calls, so the host tests run it on the host's files) and **terminal** (`file_tty.c`: a `tty_t`). Pipes will be a third kind.
- **Reference-counted.** Several holders share one file: fds 0, 1 and 2 of a process are one terminal file, and each stdio stream holds its own reference. `file_ref` adds a holder; `file_close` lets go and the last one really closes it. The count is atomic, since any task may let go (ESP-IDF closes a force-stopped process's streams from another task).
- **Terminal reads and kills.** A terminal read waits in 100 ms steps and asks a check before each step and before each write (`file_set_tty_check`). The proc module installs `proc_io_check`, which ends a process that `proc_kill` asked to stop; that's how Ctrl-C and `kill` reach a program blocked on input. Policy (what stopping means) stays in proc; the file module only asks.
- Errors are `-errno`, as elsewhere in the kernel.

## The fd table: proc

Code: `src/kernel/proc/proc_fd.c` (table bookkeeping and fopen modes, plain C, host-tested), `proc_files.c` (the calls), `proc_stream.c` (stdio).

- Each process record holds `fds[PROC_FILES_MAX]` (16, fds 0/1/2 included). `open` takes the lowest free fd (`EMFILE` when full). At spawn, fds 0, 1 and 2 are the process's TTY.
- In practice the VFS runs out first: each SD partition is mounted with 4 open files (`fs.c`, `MAX_OPEN_FILES`) and `/rom` allows 8, so `open` fails with `ENFILE` before a process reaches 16 (`/rom/fdtest` shows it).
- **stdio on fds.** `stdin`, `stdout`, `stderr` and every `fopen`/`fdopen` stream are `funopen` streams whose cookie (`proc_stream_t`) holds its fd number (for `fileno`) and its own reference to the fd's file. Streams on a terminal are line-buffered (stderr unbuffered). Reading a terminal stream flushes the process's stdout first, so prompts show. The process's streams are listed in its record, for `fileno` and for cleanup.
- `fclose` closes the stream and its fd (unless the fd was already closed and reused). `close(fd)` under a stream leaves the stream working on its own reference until `fclose`.
- `freopen(path, mode, f)` keeps the `FILE` (programs hold on to `stdout`): it flushes, lets go of the old file and fd first (FatFs refuses to open for writing a file that is open elsewhere; and the freed fd number is reused, so `freopen(..., stdout)` stays fd 1), opens the new one and starts at its top. `freopen(NULL, ...)` (change mode only) is refused with `EINVAL`: the stream does not know its path.
- Append mode (`"a"`) seeks to the end before each write from the stream, so appends stay appends even after reading.
- **Ending.** When a process ends, `proc_take_leftovers` takes its streams and fds out of the record under the lock; they are closed after it: streams first (writing their buffers), then the fds' files. After a force-stop, the standard streams are instead cut off their files (writes dropped, reads see end of file) *before* the task is deleted, because ESP-IDF closes them itself during or after the delete. The log names what was left: `3 fdtest left 0 blocks (0 bytes) and 1 open files; freed and closed` (fds beyond 0/1/2).

## Current directory

- Each process record holds `cwd` (`PATH_SIZE`, 256 bytes, `path.h`). A new process copies its parent's; the kernel's children start at `/` (`proc_table_add`, host-tested).
- Every exported call that takes a path resolves it first (`proc_resolve`, using `path_resolve` from `src/kernel/lib/path.c`): `open`, `fopen`, `freopen`, `remove`, `rename`, `chdir`. An empty path is `ENOENT`, a too-long one `ENAMETOOLONG`.
- `chdir` checks the target with `opendir` (mount points like `/rom` may not `stat`); a file gives `ENOTDIR`. `getcwd(buf, size)` gives `ERANGE` when it does not fit; `getcwd(NULL, ...)` is `EINVAL` (no allocating version).
- Kernel interface: `proc_chdir`, `proc_getcwd` in `proc.h`. kshell's `cd` calls `proc_chdir`, so the programs it starts begin in its directory.

## Exported calls

`open`, `close`, `read`, `write`, `lseek`, `isatty`, `fileno`, `fdopen`, `chdir`, `getcwd`, plus the kernel's `fopen`, `fclose`, `freopen`, `remove`, `rename` (`src/kernel/loader/symbols.txt`). A kernel task calling one of them gets `ESRCH` and an error log: kernel code uses newlib's own calls on absolute paths.

## Open questions

- [ ] fd inheritance and redirection at spawn (how the shell gives a child its fds 0/1/2), with pipes (2.4) and the shell (3.2). `dup`/`dup2` wait for that.
- [ ] More open files per SD partition (4 now) if programs need them; each costs a FatFs file buffer.
