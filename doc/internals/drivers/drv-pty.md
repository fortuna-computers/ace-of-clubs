# pty.h (driver)

Pseudo-terminals: a TTY whose terminal is a program (a terminal emulator,
later an SSH server) instead of the UART.

A pty has two sides. The slave side is an ordinary TTY (pty_tty): line
discipline, echo, modes, Ctrl-C, window size; programs get it as files
(file_open_tty). The master side is the emulator's: reading it gives
what the slave side wrote (with '\n' as "\r\n"), writing it is typing.
The slave's output waits in a 4 KB buffer; typed bytes go to the TTY's
own input queue.

When the master side closes, the TTY hangs up (tty_hang_up): its readers
get end of file, its writers EIO, its foreground group ends with SIGHUP.
When every file on the slave side has closed, the master's reads give
what is buffered and then -EIO, its writes -EIO. The pty is freed when
both sides are gone. Each pty shows in the mirror as pty<slot>.

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error) or `-errno`, as each description says.

## Functions

- [`pty_open`](#pty_open)
- [`pty_tty`](#pty_tty)
- [`pty_read`](#pty_read)
- [`pty_write`](#pty_write)
- [`pty_poll`](#pty_poll)
- [`pty_close_master`](#pty_close_master)

## Types and constants

```c fragment
#define PTY_MAX          8      // ptys at once
#define PTY_OUTPUT_SIZE  4096   // bytes of slave output the master has not read
```

```c fragment
typedef struct pty pty_t;
```

## pty_open

### Synopsis

```c fragment
int pty_open(unsigned rows, unsigned cols, pty_t **out);
```

### Description

A new pty of rows x cols (1..TTY_SIZE_MAX). The slave side counts as
open until the last file on its TTY closes, so open at least one
(file_open_tty counts a failed open as a close). Returns 0 and the pty in
*out, -EINVAL (size), -ENOSPC (PTY_MAX in use) or -ENOMEM.

## pty_tty

### Synopsis

```c fragment
tty_t *pty_tty(pty_t *pty);
```

### Description

The slave side's TTY.

## pty_read

### Synopsis

```c fragment
ssize_t pty_read(pty_t *pty, void *buf, size_t len, TickType_t timeout);
```

### Description

Master side. Read up to len bytes of the slave's output, waiting up to
timeout (ticks) for some. Returns the bytes read, -EAGAIN when the
timeout ran out, or -EIO when the slave side is gone and nothing is left.

## pty_write

### Synopsis

```c fragment
ssize_t pty_write(pty_t *pty, const void *buf, size_t len, TickType_t timeout);
```

### Description

Master side. Type up to len bytes (tty_input_wait), waiting up to
timeout for the input queue to have room. Returns the bytes taken (at
least 1), -EAGAIN when the timeout ran out, or -EIO when the slave side
is gone.

## pty_poll

### Synopsis

```c fragment
short pty_poll(pty_t *pty);
```

### Description

What the master side is ready for (poll bits): POLLIN while output is
buffered; POLLOUT while a write would take a byte; POLLHUP once the slave
side is gone (then no POLLOUT).

## pty_close_master

### Synopsis

```c fragment
void pty_close_master(pty_t *pty);
```

### Description

The master side closes: the TTY hangs up (this may wait while the
foreground group is ended), and the pty is freed if the slave side is
gone too. pty is not to be used after.
