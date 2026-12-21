# Open files and file descriptors

Part of the kernel. See [design.md](../../design.md) for the overview.

The Unix model: each process has its own table of **file descriptors** (fds), small numbers that point to kernel **open files**. `read(fd)` and `write(fd)` do whatever the open file's kind does, so a program never knows whether fd 1 is the terminal, a file or a pipe. That is what the shell's `>` and `|` will rely on (tasks 2.4, 3.2).

As programs and users see it: `doc/internals/filesystems.md`, `doc/internals/ipc.md` (pipes), `doc/developer/posix/unistd.md`, `fcntl.md`, `poll.md`; the header: `doc/internals/modules/kernel-file.md`.

## Open files: the `file` module

Interface: `kernel/file.h`. Code: `kernel/file/`.

- A `file_t` is one open thing, like Linux's `struct file`: a table of operations per kind (`file_own.h`: read, write, lseek, close, stat) plus the kind's data. Kinds now (each may answer `poll`, below): **VFS file** (`file_vfs.c`: plain POSIX calls, so the host tests run it on the host's files. Every open of the same path shares one fd of ESP-IDF's VFS table, an *open node*; each `file_t` keeps its own position, access mode and append flag, and seeks the shared fd under the node's lock before each read or write. FatFs refuses a second open of a file being written, so this is how `tail -f` follows a growing file and `cat` reads one being written: readers see the writer's bytes at once (same FatFs object). A second writer gets `EACCES`; a writer joining readers reopens the node read-write. Paths are compared exactly: another spelling of a FAT name falls through to FatFs's refusal. `file_vfs_fd` names the shared fd) **terminal** (`file_tty.c`: a `tty_t`), **pipe** (below), **directory** (`file_dir.c`, below), **memory** (`file_mem.c`, below) and **message queue** (`file_mq.c`: one fd on an `ipc` queue with its own access mode and `O_NONBLOCK`; read/write are one message, waits in 100 ms steps like a pipe's; [ipc](ipc.md)) and **PCM stream** (`file_pcm.c`: write-only fd on an audio stream, [audio](audio.md)).
- **Reference-counted.** Several holders share one file: fds 0, 1 and 2 of a process are one terminal file, and each stdio stream holds its own reference. `file_ref` adds a holder; `file_close` lets go and the last one really closes it. The count is atomic, since any task may let go (ESP-IDF closes a force-stopped process's streams from another task).
- **Waiting and kills.** A terminal or pipe read or write waits in 100 ms steps and asks a check before each step and before each attempt (`file_set_wait_check`). The proc module installs `proc_io_check`, which ends a process that `proc_kill` asked to stop; that's how Ctrl-C and `kill` reach a program blocked on input. Policy (what stopping means) stays in proc; the file module only asks.
- Errors are `-errno`, as elsewhere in the kernel.

## Pipes

`file_open_pipe(&read_end, &write_end)` (`file.h`) makes two files on one pipe; `pipe(fds)` (exported, `proc_pipe` in `proc_files.c`) puts them in the two lowest free fds.

- **Buffer**: 4 KB in PSRAM (`file_pipe.c`, `PIPE_SIZE`). The ring buffer and the end-of-file/broken-pipe rules are plain C in `pipe_buf.c` (host-tested); `file_pipe.c` adds a FreeRTOS mutex, held only to touch the buffer, never while waiting, and two binary semaphores (`readable`, `writable`) that wake a waiting reader or writer. Waits are 100 ms steps with the wait check, so Ctrl-C and `kill` reach a process blocked on a pipe.
- **Reads** return what is there (at least 1 byte), waiting while the pipe is empty (an end with `O_NONBLOCK` gets `-EAGAIN` instead, see Decisions); once it is empty and the write end closed, 0 (end of file).
- **Writes** wait until all is written. Writes up to 512 bytes (`PIPE_BUF_ATOMIC`, POSIX's `PIPE_BUF`) go in whole, so short lines from two writers never mix; longer ones may be split.
- **Broken pipe.** A write with the read end closed returns `-EPIPE`; proc then ends the writer with exit 141 (`PROC_EXIT_PIPE`, like SIGPIPE's default), from `write()` and from stdio streams alike (`proc_pipe_broken`). From a stream it ends inside `fflush`, holding the stream's lock: `proc_close_streams` gives back the locks the ending task holds before `fclose` (ESP-IDF asserts on deleting a held lock), and leaves unclosed a stream whose lock a force-stopped thread still holds. If it happens while a process exits normally (the flush of its stdout at exit), the process ends with 141 too, as on Unix. Programs that ignore write errors (most do) still stop: `yes | head`.
- Each end is one `file_t`; the pipe tracks only whether each end is open. Several fds or processes share an end through the file's reference count, so the pipe sees an end closed only when its last holder lets go. The second end to close frees the pipe.
- Wrong-way use (`read` on the write end, `write` on the read end) is `EBADF`; `lseek` is `ESPIPE`; `isatty` is false.

## Pty master (task 15.3)

`file_open_pty(&master, &slave)` (`file.h`, `file/file_pty.c`) makes a pty and both files, like `file_open_pipe`; `openpty` adds them with `proc_fd_add_two` (`proc_files.c`, which `pipe` uses too). The master reads the slave's output ring and writes into its input; details in [terminal](terminal.md). The slave is a TTY file (`file_tty.c`), which now waits for room on writes and gives EIO and `POLLHUP` after a hang-up.

## Waiting on several files: poll and select (task 6.4)

DECISIONS 2026-12-06 "poll and select". Code: `kernel/file/file_poll.c` (pollers), each kind's `poll` op, `kernel/proc/proc_poll.c` (the calls).

- **Readiness.** `file_poll(f, events)` asks the kind's `poll` op what a read or write would not wait for; a kind without one (VFS, memory, tmp, directory files) is always `POLLIN | POLLOUT`, as regular files are on Unix. `POLLERR`/`POLLHUP` come whether asked or not. Pipes (`pipe_buf_poll`, host-tested): read end `POLLIN` with bytes waiting, `POLLHUP` once the writer is gone; write end `POLLOUT` with 512 bytes of room (`PIPE_BUF`), `POLLOUT | POLLERR` once the reader is gone. Terminals: `POLLIN` when a read would return (`tty_readable`: a whole line or Ctrl-D in canonical mode, any byte in raw), `POLLOUT` while shown (a hidden TTY's writes wait). Queues: `POLLIN` with a message, `POLLOUT` with a free slot, each only on an fd opened that way.
- **Wake-ups.** A poller registers its task (`file_poll_begin`, up to 64), looks at every fd, and if none is ready sleeps on a task notification (index 1; `CONFIG_FREERTOS_TASK_NOTIFICATION_ARRAY_ENTRIES=2`, index 0 stays ESP-IDF's and kshell's). Any change nudges every poller (`file_poll_wake`): pipes after each read, write and close; queues after each send and receive; terminals through `tty_set_change_hook` (input queued, `tty_show`), set at boot by proc. Registering before looking means a change in between is not lost. Every nudge wakes every poller, which looks again: simple, fine at 64 at most.
- **Kills and timeouts.** The sleep is at most 100 ms; then the poller unregisters (before the check, which may end the thread, so no dead task stays listed) and calls `proc_io_check`, so Ctrl-C and `kill` reach a process in `poll` as in a read. Timeouts round up to ticks plus one (a wait that starts mid-tick ends up to a tick early). If all 64 slots are taken, a poller falls back to 10 ms steps (logged once).
- **select** is `poll` on the fds its sets name: a set fd that is not open is `EBADF` (fds past the 16-entry table never are, so its array on the caller's stack has 16 entries); a hung-up pipe counts as readable, an error as readable and writable; the sets are rewritten; `timeout` is left as it was.
- Sockets (8.8): their kind's `poll` op asks lwIP (a zero-timeout `lwip_poll` on the one socket). lwIP has no public hook to nudge pollers, so a poll whose set holds a socket looks again every 10 ms instead of 100 (`proc_poll.c`, `SOCKET_STEP`); other kinds in the set still wake it at once.
- A terminal is always `POLLOUT` (no hidden TTY since 13.1).

## Socket files (task 8.8)

Code: `kernel/file/file_sock.c`; the sockets are lwIP's, through `net.h` ([networking](networking.md) "Sockets").

- The file holds lwIP's socket number, the program's `O_NONBLOCK`, `SOCK_STREAM` or not, and the `SO_RCVTIMEO`/`SO_SNDTIMEO` timeouts (ms). lwIP's socket itself is always non-blocking.
- A call that may wait (`read`, `write`, `send*`, `recv*`, `accept`, `connect`) tries; on "not now" it sleeps 10 ms and tries again, asking the wait check (`proc_io_check`) before each try, so Ctrl-C and kill end it within ~10 ms. Non-blocking or `MSG_DONTWAIT`: `EAGAIN` at once; a timeout run out: `EAGAIN`. A blocking stream send takes everything; `MSG_WAITALL` gathers a stream receive.
- `fstat`: `S_IFSOCK`; `lseek`: `ESPIPE`. The last close closes lwIP's socket (a process's end too).
- `file_flags`/`file_set_nonblock` (new ops `flags`, `set_nonblock`, also on queues and pipe ends): what `fcntl`'s `F_GETFL`/`F_SETFL` and `FIONBIO` use; kinds without them say `O_RDWR` and ignore `O_NONBLOCK`.
- A socket file may hold a TLS session (8.11, `ace_tls_start`): `read`/`write`/`send`/`recv`/`poll`/`close` then carry the decrypted stream; `shutdown(SHUT_WR)` sends close_notify first; the handshake blocks even with `O_NONBLOCK`; the session is freed with the last close or the process's end. `FIONREAD` still counts the socket's raw bytes ([networking](networking.md) "TLS").
- A write's `EPIPE` on a socket doesn't end the process (`proc_write`, `stream_write` check `file_sock`), unlike a pipe's.

## Directory fds

- `file_open_dir(path)`: a directory file holds only its absolute path (no FatFs directory stays open, so it costs no file-system handle). Reads give `EISDIR`, writes `EBADF`, lseek `ESPIPE`. `file_dir_path(f)` gives the path, NULL for other kinds. Host-tested (`test_file.c`).
- `open()`/`openat()` give one for a directory opened read-only (with or without `O_DIRECTORY`; `O_DIRECTORY` with write access is `EISDIR`). `O_CLOEXEC` is dropped: no `exec`, and spawn passes only three fds.
- The `*at` calls (`proc_paths.c`) join the name to the fd's path (`AT_FDCWD`: the current directory; absolute names ignore the fd) and do what the path call does. `fdopendir(fd)` lists that path; the `DIR` takes the fd over and `closedir` closes it.
- Why (DECISIONS 2026-12-05): sbase's tree walk (`libutil/recurse.c`, `rm.c`) uses them, and so will `du`, `find`, `which`, `test`, unchanged.
- Limit: a walk holds one fd per level, so about 29 levels with 32 fds (processes.md "fds per process: 32 (17.15e)"). Hits `rm -r`, `du`, `mv` across volumes; `find` walks with `opendir` snapshots and keeps no fds.

## Memory files and fstat (tasks 3.3.16, 3.3.14)

- `file_open_mem(buf, size)`: a read-only file on a copy of the buffer (DECISIONS 2026-12-05). Programs' `fmemopen` (`"r"`/`"rb"` only; other modes `EINVAL`) puts one in an fd and makes a tracked stream on it, like `fopen`, so the process's end closes it. A copy, not the caller's buffer: the kernel never reads program memory after the program could have freed it. Used by `grep -e` and `sed` (their patterns and scripts). Host-tested.
- `file_open_tmp()`: the same kind in read/write mode, for `tmpfile()` (DECISIONS 2026-12-05): starts empty, grows in PSRAM up to `FILE_TMP_MAX` (1 MB; then `-EFBIG`), lseek may pass the end (a write there zero-fills the gap), `file_truncate` works; freed on its last close. Host-tested.
- `file_stat(f)`: every kind answers `fstat`: VFS files their own `fstat`, directories their path's `stat`, terminals `S_IFCHR`, pipes `S_IFIFO` (size 0), memory files `S_IFREG` with their size. `tail` uses it. `st_dev`/`st_ino` are 0 here (only path `stat` makes them up). The proc layer fills `st_blocks` from the size (`stat` too), as FAT's stat leaves it 0 and `du` sums it.

## The fd table: proc

Code: `kernel/proc/proc_fd.c` (table bookkeeping and fopen modes, plain C, host-tested), `proc_files.c` (the calls), `proc_stream.c` (stdio).

- Each process record holds `fds[PROC_FILES_MAX]` (16, fds 0/1/2 included). `open` takes the lowest free fd (`EMFILE` when full).
- **At spawn** (`proc_spawn`, `proc_spawn_file`), the parent chooses the child's fds 0, 1 and 2: `stdio = {in, out, err}`, three of the parent's own fds, shared with the child (as after `dup2` on Unix); with `stdio` NULL all three are on the given TTY. The child gets no other fds, so no pipe end leaks into a process that doesn't use it (on Unix, a leaked write end keeps the reader from ever seeing end of file). A shell runs `a | b` as `pipe(p)`, spawn a with `{0, p[1], 2}`, spawn b with `{p[0], 1, 2}`, then closes both ends itself. A bad fd is `-EBADF`.
- Each SD partition is mounted with 16 open files (`fs.c`, `MAX_OPEN_FILES`) and `/sys` allows 8 distinct files (opens of one path share one), so `ENFILE` comes only with many different files open by several processes.
- **stdio on fds.** `stdin`, `stdout`, `stderr` and every `fopen`/`fdopen` stream are `funopen` streams whose cookie (`proc_stream_t`) holds its fd number (for `fileno`) and its own reference to the fd's file. Streams on a terminal are line-buffered, others (files, pipes) fully buffered; stderr is unbuffered. Reading a terminal stream flushes the process's stdout first, so prompts show. The process's streams are listed in its record, for `fileno` and for cleanup.
- `fclose` closes the stream and its fd (unless the fd was already closed and reused). `close(fd)` under a stream leaves the stream working on its own reference until `fclose`.
- `freopen(path, mode, f)` keeps the `FILE` (programs hold on to `stdout`): it flushes, lets go of the old file and fd first (the freed fd number is reused, so `freopen(..., stdout)` stays fd 1), opens the new one and starts at its top. `freopen(NULL, ...)` (change mode only) is refused with `EINVAL`: the stream does not know its path.
- Append mode (`"a"`) seeks to the end before each write from the stream, so appends stay appends even after reading.
- **Ending.** When a process ends, `proc_take_leftovers` takes its streams and fds out of the record under the lock; they are closed after it: streams first (writing their buffers), then the fds' files. After a force-stop, the standard streams are instead cut off their files (writes dropped, reads see end of file) *before* the task is deleted, because ESP-IDF closes them itself during or after the delete. The log names what was left: `3 fdtest left 0 blocks (0 bytes) and 1 open files; freed and closed` (fds beyond 0/1/2).

## Current directory

- Each process record holds `cwd` (`PATH_SIZE`, 256 bytes, `path.h`). A new process copies its parent's; the kernel's children start at `/` (`proc_table_add`, host-tested).
- Every exported call that takes a path resolves it first (`proc_resolve`, using `path_resolve` from `kernel/lib/path.c`): `open`, `fopen`, `freopen`, `remove`, `rename`, `chdir`. An empty path is `ENOENT`, a too-long one `ENAMETOOLONG`.
- `chdir` checks the target with `opendir` (mount points like `/sys` may not `stat`); a file gives `ENOTDIR`. `getcwd(buf, size)` gives `ERANGE` when it does not fit; `getcwd(NULL, ...)` is `EINVAL` (no allocating version).
- Kernel interface: `proc_chdir`, `proc_getcwd` in `proc.h`. kshell's `cd` calls `proc_chdir`, so the programs it starts begin in its directory.

## Exported calls

`open`, `close`, `read`, `write`, `lseek`, `isatty`, `fstat`, `ftruncate` (VFS files only, `file_truncate`), `fileno`, `fdopen`, `fmemopen`, `chdir`, `getcwd`, `pipe`, `openat`, `fstatat`, `poll`, `select`, `faccessat`, `unlinkat`, `fdopendir`, `fcntl`, `dup`, `dup2`, plus the kernel's `fopen`, `fclose`, `freopen`, `remove`, `rename` (`sdk/symbols.txt`). A kernel task calling one of them gets `ESRCH` and an error log: kernel code uses newlib's own calls on absolute paths.

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-20, Pipe ends keep `O_NONBLOCK` (18.14.1).** Each end of a pipe has its own flag (`u.pipe` is `{ p, flags }`; dup'd fds share it, as on Unix), set through `set_nonblock`; an empty read end or a full write end answers `-EAGAIN` without waiting, and a write of more than 512 bytes returns the part that fitted (Linux's rule). `F_GETFL` gives `O_RDONLY`/`O_WRONLY` plus the flag. Why: `http_fetch_next` (`sdk/http/http_fetch.c`) drains its doorbell pipe until a read fails; with pipes ignoring the flag the last read blocked the UI thread forever, which hung Weather (18.14.1) and Wikipedia (18.11.1) after every answer and got the WM to drop them as hung. Andre chose the kernel fix over a workaround in `sdk/http`. Behavior: `doc/developer/posix/fcntl.md`.

- **2026-12-04, Per-process files, first step.** Only `FILE*` streams are tracked (`fopen`/`fclose` wrappers, closed at exit). The per-process fd table comes with exporting `open`/`read`/`write`. Why: programs can't call `open` yet, so streams are the only files they can hold.
- **2026-12-05, File descriptors: the Unix model.** Each process has its own fd table (16, fds 0/1/2 included) on reference-counted open files of several kinds (terminal, VFS file, later pipe); fds 0/1/2 are its TTY, and stdin/stdout/stderr and `fopen` streams sit on fds. Why: pipes (2.4) and the shell's `>`/`|` (3.2) then only change what an fd points to.
- **2026-12-05, `file` module.** Open files (`file_t`, a kind's operations, reference count) are their own module (`kernel/file.h`); proc keeps each process's fd table and the exported calls. Why: a new kind (pipes) is added in one place.
- **2026-12-05, Pipes: only `pipe()` exported for now.** The program-facing spawn/wait is designed with the shell (3.2), when its needs are known. Why: each export is permanent ABI.
- **2026-12-05, Broken pipe ends the writer with 141.** A write to a pipe with no reader ends the process with `PROC_EXIT_PIPE` (141), like SIGPIPE's default, also when it happens in the flush at exit. Why: programs that ignore write errors would otherwise spin forever (`yes | head`).
- **2026-12-05, `file_set_wait_check`.** The stop check (was `file_set_tty_check`) guards every kind that waits: terminal and pipe. Why: one hook, named for what it does.
- **2026-12-05, Directory fds for the `*at` calls.** A fourth file kind, the directory (`file_open_dir`), holds only its absolute path; `openat`, `fstatat`, `faccessat`, `unlinkat`, `fdopendir`, `utimensat` join names to it. Why: sbase's `recurse.c`/`rm.c` (rm -r, mv across volumes, later du, find, which, test) stay unchanged; the alternative, a path-based rewrite in the port, would be a patch per tool.
- **2026-12-05, `fmemopen` is a kernel memory file.** A fifth file kind, `file_open_mem` (read-only copy of the buffer); exported `fmemopen` supports `"r"`/`"rb"` and makes a tracked stream on an fd, like `fopen`. Why: standard name, closed with the process, no sbase patch; `grep -e` and `sed` only read. Alternative was patching both tools.
- **2026-12-05, `tmpfile()` is a memory file.** A new file kind mode, `file_open_tmp`: empty, read/write, grows in PSRAM up to 1 MB (`FILE_TMP_MAX`, then `EFBIG`), lseek past the end and `ftruncate` work, freed on its last close. Why: no `/tmp`, the SD card may be missing, and a nameless scratch file is all tmpfile promises. The 1 MB cap is Andre's choice.
- **2026-12-06, poll and select (task 6.4).** Programs get `poll()` (`<poll.h>`, `<sys/poll.h>`, ours; ESP-IDF's bit values) and `select()` (newlib's `<sys/select.h>`, done as `poll` on the sets' fds). Waiting is by wake-ups, not stepping: each file kind answers a `poll` op, and pipes, queues and terminals nudge every waiting poller on change (task notifications; the TTY driver through a change hook proc sets at boot), with 100 ms steps kept for Ctrl-C and kill. Userland: Lua `posix.poll`, neatvi's `poll` restored, `mq recv` on several queues. Sockets join with 8.8's socket kind. Andre's choices; `files.md` "Waiting on several files".

## Open questions

- [x] fd inheritance at spawn: the parent passes three fds (DECISIONS 2026-12-05). `dup`, `dup2` and `fcntl` came with 8.8 (`proc_files.c`): `dup2` onto an fd moves the process's stdio streams on it along (`proc_streams_follow`); `dup` and `F_DUPFD` don't.
- [ ] The program-facing spawn/wait (for the shell, 3.2): name, header, and whether it takes `stdio[3]` as the kernel's does.
- [x] Ctrl-C reaches every process of a pipeline: process groups (3.2; [processes](processes.md)).
- [ ] More open files per SD partition (4 now) if programs need them; each costs a FatFs file buffer.
