# Plan: 15.3 Pseudo-terminals (`openpty`)

## Goal
Let a program be a terminal: `openpty()` gives a **master** fd (the emulator's end:
reading it gives what the child printed, writing it is typing) and a **slave** fd,
an ordinary terminal fd (line discipline, echo, canonical/raw, termios, Ctrl-C to
the foreground group, window size, poll) that becomes a child's 0/1/2 through
`posix_spawn` file actions. The GUI terminal (9.3) runs `sh` on one; later an SSH
client or server may too. Built by extending the existing TTY driver, not as a
parallel terminal: most of the slave's behavior is already there.

Order (DECISIONS "libvterm (15.1) and the 9.3 order"): 15.1/15.2, this, then 9.3.
This task does not need libvterm.

## Decisions (Andre, 2026-12-08)
1. **Interface: BSD `openpty()` only**, in our `<pty.h>` (`sdk/include/pty.h`):
   `int openpty(int *master, int *slave, char *name, const struct termios *t,
   const struct winsize *ws);` `name` must be NULL (no `/dev`, no names:
   non-NULL is `EINVAL`); `t` and `ws` optional starting settings. One new ABI
   call. No `posix_openpt`/`grantpt`/`ptsname`.
2. **Window size: `ioctl(fd, TIOCSWINSZ, &ws)`** on the master or the slave (a
   second ioctl request; `TIOCGWINSZ` works on both too). A pty never takes
   `ESC [ 8 ; r ; c t` reports out of its input (only the UART does), so typed
   bytes are never eaten. Rows and columns 1..999, else `EINVAL`. No SIGWINCH:
   children poll `TIOCGWINSZ` as today.
3. **Master closed (hang-up)**: slave reads return 0 (end of file) once queued
   input is read, slave writes fail with `EIO`, slave poll reports
   `POLLIN | POLLHUP`; the kernel ends the slave's foreground group, if any,
   with SIGHUP (exit 129, as `kill`). Setting termios/foreground on a hung-up
   slave still works (no error), it just has no effect anyone sees.
4. **Every slave fd closed**: master reads return what is queued, then fail
   with `EIO` (Linux's behavior); master poll reports `POLLHUP` (with `POLLIN`
   while output is queued); master writes fail with `EIO`.
5. **Limits**: at most 8 ptys at once (`PTY_MAX`; the 9th `openpty` is
   `ENOSPC`). Output buffer (slave -> master) 4 KB. The input queue is the
   TTY's own (1 KB, `TTY_QUEUE_SIZE`).
6. **Blocking**: slave writes wait while the 4 KB buffer is full (as a pipe,
   with the kill check). Master writes wait while the input queue is full and
   a reader can make progress (raw mode, or canonical with a whole line or
   Ctrl-D queued); in canonical mode with a full queue and no whole line, the
   bytes go to the line discipline, which drops them with a bell, as typing
   on the UART does (otherwise the writer and the reader would wait for each
   other).
7. **Mirror**: ptys appear in the debug-console mirror like the UART, named
   `pty0`..`pty7` (by slot), under the same `CONFIG_TTY_MIRROR`.
8. Not now: a Lua `posix.openpty` (no Lua user planned; OPEN_QUESTIONS).

## Design (where things go)
- **TTY core (`kernel/drivers/tty/tty.c`, `tty.h`, `tty_backend.h`)**: TTYs become
  creatable at run time; the UART TTY stays the static one.
  - Per-TTY window size (today a global `terminal_size`): a field in `struct
    tty`. The UART TTY keeps taking size reports from its input; add a
    per-TTY flag `takes_reports` (on for the UART only).
  - `tty_input(bytes, len)` becomes per-TTY: `tty_input_to(tty_t *, ...)`; the
    UART backend and `tty_usb_input.c` call it with the UART TTY (or keep
    `tty_input` as a thin wrapper for them).
  - Backend ops get optional `room(dev)` (bytes the backend takes now without
    waiting; NULL means "always", the UART). A backend's `write` must never
    block when `room` is set: it takes what fits and drops the rest, logged
    (only echo can hit that, see below).
  - `tty_write` on a TTY with `room`: a `write_lock` mutex (not the TTY lock)
    serializes writers; each chunk waits for room *outside* the TTY lock, then
    is written under it. Waiting must stay killable: the TTY returns a
    "would wait" result and `file_tty.c` does the waiting in 100 ms steps with
    `file_wait_go_on()`, like reads (pick the cleanest split; keep `\n` ->
    `\r\n` in the core: a chunk of N input bytes needs up to 2N of room).
    Echo and `^C` go straight to `write` under the TTY lock and may be cut
    when the buffer is full (the emulator reads continuously; rare).
  - Hang-up state: `tty_hang_up(tty)` (set by the pty when the master closes):
    reads return 0 once the queue is empty, `tty_readable` true; writes report
    `EIO` to `file_tty.c`.
  - Interrupt handler gets a signal: `typedef void (*tty_interrupt_handler_t)(int
    pgid, int sig)`; Ctrl-C passes `SIGINT`, hang-up `SIGHUP`. `proc.c`'s
    `interrupt_foreground` ends the group with `128 + sig` (`SIGINT` keeps
    today's `PROC_EXIT_INTERRUPTED`, 130). The handler runs outside the TTY
    lock; for a pty it runs in the master writer's or closer's task.
  - Open count: `file_open_tty` / its close tell the TTY (`tty_file_opened` /
    `tty_file_closed`, or names of your choice) so the pty learns when the
    last slave file closes. The UART ignores it.
- **Pty (`kernel/drivers/tty/tty_pty.c`, public `kernel/drivers/pty.h`)**: a
  table of `PTY_MAX` slots; each slot owns a `tty_t` created with the pty
  backend and a 4 KB output ring (a small pure ring, host-tested; reuse
  `tty_queue`'s style, not the file module's `pipe_buf`, which is private).
  Calls: `pty_open(rows, cols, &pty)` (0, `-ENOSPC`, `-ENOMEM`), `pty_tty`,
  `pty_read(pty, buf, len, timeout)` (bytes, timeout, `-EIO` when the slave
  side is gone and the ring empty), `pty_write(pty, buf, len, timeout)` (decision
  6; `-EIO` when the slave side is gone), `pty_poll(pty)`, `pty_close_master`.
  The slot is freed when both sides are closed. Readiness changes call the
  TTY change hook (poll wake-ups), as TTY input does.
- **Files (`kernel/file/`)**: `file_pty.c`, the master fd kind over `pty.h`
  (read/write wait in 100 ms steps with the kill check; `O_NONBLOCK` honored
  if pipes honor it; `stat` `S_IFCHR`; `isatty` false: the master is not a
  terminal). `file_tty.c`: write waits for room and returns `-EIO` on hang-up;
  poll: `POLLOUT` only with room (always on the UART), `POLLHUP` on hang-up;
  close reports to the TTY.
- **Program side (`kernel/proc/`)**: `proc_openpty` (new file or in
  `proc_termios.c`): creates the pty, opens both files, applies `t` (as
  `tcsetattr`) and `ws`, puts them on the two lowest free fds (`EMFILE`, all
  undone, if fewer than two). `proc_ioctl`: `TIOCSWINSZ` on a master or slave,
  `TIOCGWINSZ` on a master too (today slave only). `tcsetpgrp`/`tcgetpgrp`
  on the slave already work through `proc_tty_at`.
- **SDK**: `sdk/include/pty.h` (`openpty`, includes `<termios.h>` and
  `<sys/ioctl.h>`); `TIOCSWINSZ 0x5414` (Linux's number) in
  `sdk/include/sys/ioctl.h` with its comment; `openpty proc_openpty` in
  `sdk/symbols.txt` (ABI v1 draft: add it to `modules/kernel/syscalls.md`'s list).

## Steps
1. TTY core changes above (per-TTY size and input, `room`, write lock,
   hang-up, signal in the handler, open count), UART behavior unchanged.
   Run `make test` and the `sh vi` battery files before going on.
2. `tty_pty.c` + `pty.h` + the pure output ring with host tests.
3. `file_pty.c`, `file_tty.c` changes.
4. `proc_openpty`, ioctl, SDK header and symbols.
5. Test program and battery file (below).
6. Docs: `.claude/modules/kernel/terminal.md` (pty section: two sides, hang-up,
   limits, the no-blocking rule for backends), `files.md` (the master kind),
   `syscalls.md` (the call), `sdk/README.md` if it lists headers.
   Annotate 15.3 in `.claude/TASKS.md`; delete this plan in the same commit.

## Tests
- **Host (`make test`)**: the output ring (put/get, wrap, full, partial put);
  any pure helper split out of the hang-up/room logic.
- **Board program `programs/tests/ptytest/ptytest.c`** (in `/sys/tests`,
  `N passed, M failed` like `pipetest`). Children: `/sys/tests/hello`,
  `/sys/tests/winsize`, `/sys/tests/count`, `/sys/sh`. Checks:
  - `openpty` returns two fds; `isatty(slave)` true, `isatty(master)` false;
    `name` non-NULL -> `EINVAL`; `ws` given -> `TIOCGWINSZ` on the slave reads it.
  - spawn `hello` with the slave as 0/1/2, close the slave in the parent: the
    master reads `hello...\r\n` (`\n` became `\r\n`), then `EIO` after the child
    ends; poll on the master showed `POLLIN`, then `POLLHUP`.
  - echo: in canonical mode, writing `abc\r` to the master reads back
    `abc\r\n` from it; a child doing `fgets` gets `abc\n`. Raw mode with echo
    off (child sets it): no echo, bytes arrive one by one.
  - Ctrl-D: `\x04` on an empty line gives the child end of file.
  - Ctrl-C: spawn `count` in a new group, `tcsetpgrp(slave, pgid)`, write
    `\x03` to the master: the child ends with 130, `^C\r\n` is read back.
  - window size: `TIOCSWINSZ` 30x100 on the master; `winsize` run on the slave
    prints 30 100; also through `openpty`'s `ws`. Bad sizes -> `EINVAL`.
  - hang-up: spawn `count` (long run) as the foreground group, close the
    master: it ends with 129. A child blocked in `read` gets 0.
  - flow: a child writing 20 KB while the parent reads slowly gets it all, in
    order (slave writes waited); the parent writing 3 KB to a raw-mode child
    that reads it all gets everything through (master writes waited);
    canonical with no newline: a 2 KB master write does not hang (bell, drop).
  - limits: 8 ptys open, the 9th `ENOSPC`; closing one lets a new one open;
    fds run out -> `EMFILE` and nothing leaks (open 8 again afterwards).
  - interactive: `/sys/sh` on the slave: write `echo hi\r`, read until `hi`
    and the next prompt; `exit\r`: the master then reads `EIO`.
  - a busy child killed while blocked writing to a full slave ends cleanly.
- **Battery file `test/board/pty.t`** (no card needed): runs `ptytest` and
  matches `ptytest: \d+ passed, 0 failed`; then `sh` still works on the UART
  (an `echo` round trip) and `ps` shows no leftover children.
- Rerun the files the TTY change touches: `BOARD_TEST_ARGS="pty sh vi
  programs" make board-test`, plus `test_terminal.py` (`terminal`), and
  `make test`.

## Left open (to OPEN_QUESTIONS when built)
- Lua `posix.openpty` (decision 8).
- Echo cut when the output buffer is full (design: rare, logged).
- `TIOCSWINSZ` on the UART TTY: allowed? Provisional: `ENOTTY` (its size comes
  from the terminal's reports).
- No session/controlling terminal concept: a child can `tcsetpgrp` any terminal
  fd it holds (same as today on the UART).
