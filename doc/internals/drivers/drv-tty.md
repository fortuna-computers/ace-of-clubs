# tty.h (driver)

TTY: the kernel's abstract terminal, like a Unix TTY.

A TTY sits between programs (kshell, the shell, later file descriptors)
and a backend that moves bytes (UART0 now; later the graphics card's
virtual consoles or a GUI window). In canonical mode it edits the input
line itself and read() returns whole lines; in raw mode bytes pass through.

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error) or `-errno`, as each description says.

## Functions

- [`tty_init`](#tty_init)
- [`tty_get`](#tty_get)
- [`tty_read`](#tty_read)
- [`tty_readable`](#tty_readable)
- [`tty_write`](#tty_write)
- [`tty_write_wait`](#tty_write_wait)
- [`tty_writable`](#tty_writable)
- [`tty_hung_up`](#tty_hung_up)
- [`tty_set_mode`](#tty_set_mode)
- [`tty_set_timing`](#tty_set_timing)
- [`tty_get_size`](#tty_get_size)
- [`tty_set_size`](#tty_set_size)
- [`tty_set_interrupt_handler`](#tty_set_interrupt_handler)
- [`tty_set_change_hook`](#tty_set_change_hook)
- [`tty_set_foreground`](#tty_set_foreground)
- [`tty_get_foreground`](#tty_get_foreground)
- [`tty_file_opened`](#tty_file_opened)

## Types and constants

TTY numbers. One static TTY: the serial terminal on UART0 (the DevKit's
"UART" port). kshell doesn't use it: it talks to UART0 itself while the
computer is frozen (kshell.h). Pseudo-terminals (drivers/pty.h) make
more TTYs at run time; they have no number.

```c fragment
#define TTY_UART   0   // the everyday terminal (init, sh)
#define TTY_COUNT  1
```

Mode flags for tty_set_mode().

```c fragment
#define TTY_CANONICAL (1u << 0)   // line editing; read() returns whole lines
#define TTY_ECHO      (1u << 1)   // echo typed input back to the terminal
#define TTY_SIGNALS   (1u << 2)   // Ctrl-C stops the foreground group (termios ISIG)
#define TTY_CRNL      (1u << 3)   // raw mode: Enter (\r) reaches readers as \n (ICRNL)
#define TTY_DEFAULT_MODE (TTY_CANONICAL | TTY_ECHO | TTY_SIGNALS | TTY_CRNL)
```

```c fragment
typedef struct tty tty_t;
```

What tty_read and tty_write_wait return when their timeout runs out.

```c fragment
#define TTY_TIMEOUT (-1)
// What tty_write_wait returns on a hung-up TTY (tty_hung_up).
#define TTY_HUNG_UP (-2)
```

The largest size tty_set_size takes, either way.

```c fragment
#define TTY_SIZE_MAX 999
```

Ctrl-C and hang-up. The TTY knows which processes are in the foreground
(the ones the user is typing to) only as a process group number; what
stopping them means is up to the interrupt handler, which the process
module installs at boot.

While a foreground group is set and the mode has TTY_SIGNALS, Ctrl-C
(canonical or raw) echoes "^C", drops the half-typed line and any unread
input, and calls the handler with that group and SIGINT from the task
that fed the input. When the TTY hangs up (a pty's master side closed),
the handler gets the foreground group, if any, and SIGHUP, whatever the
mode. The handler runs outside the TTY's lock; it may block (that input
or close waits meanwhile) but must not call back into this TTY. With no
foreground group (0, the start) or TTY_SIGNALS off, Ctrl-C is an ordinary
byte: passed on in raw mode, ignored in canonical mode.

```c fragment
typedef void (*tty_interrupt_handler_t)(int pgid, int sig);
```

## tty_init

### Synopsis

```c fragment
esp_err_t tty_init(void);
```

### Description

Set up every TTY and start its backend. Call once at boot.

## tty_get

### Synopsis

```c fragment
tty_t *tty_get(int number);
```

### Description

The TTY with the given number, or NULL (logged) if there is none.

## tty_read

### Synopsis

```c fragment
ssize_t tty_read(tty_t *tty, char *buf, size_t len, TickType_t timeout);
```

### Description

Read up to len bytes into buf. Blocks until input is available or the
timeout (in ticks; portMAX_DELAY waits forever) runs out. In canonical
mode it returns at most one line, '\n' included; a line longer than len
is returned over several reads, and Ctrl-D ends a line without '\n'.
Returns the number of bytes read; 0 for end of file (Ctrl-D on an empty
line in canonical mode, once per Ctrl-D: the next read waits again);
TTY_TIMEOUT when the timeout ran out. On a hung-up TTY, once the queued
input is read, it returns 0 at once.

## tty_readable

### Synopsis

```c fragment
bool tty_readable(tty_t *tty);
```

### Description

Whether a read would return without waiting: input is queued (in
canonical mode only whole lines and Ctrl-D are), end of file, or the TTY
is hung up. Like a waiting read, it shows what is pending on the mirror
(a prompt).

## tty_write

### Synopsis

```c fragment
size_t tty_write(tty_t *tty, const char *buf, size_t len);
```

### Description

Write len bytes. '\n' is sent as "\r\n". Returns len. Never waits: on a
TTY whose backend has limited room (a pty), what does not fit is dropped
(logged). For the kernel's own messages; programs write with
tty_write_wait.

## tty_write_wait

### Synopsis

```c fragment
ssize_t tty_write_wait(tty_t *tty, const char *buf, size_t len, TickType_t timeout);
```

### Description

Write up to len bytes ('\n' as "\r\n"), waiting up to timeout (ticks) for
the backend to have room. Writers take turns: one writes while the others
wait. Returns how many bytes of buf went (at least 1; fewer than len when
the timeout ran out after some went), TTY_TIMEOUT when none could, or
TTY_HUNG_UP. The caller loops in short steps, so a stopped process is
noticed (file_tty.c).

## tty_writable

### Synopsis

```c fragment
bool tty_writable(tty_t *tty);
```

### Description

Whether a write would take some bytes without waiting (false when hung up).

## tty_hung_up

### Synopsis

```c fragment
bool tty_hung_up(tty_t *tty);
```

### Description

Whether the TTY is hung up: its terminal went away (a pty's master side
closed). Reads then give end of file, writes TTY_HUNG_UP.

## tty_set_mode

### Synopsis

```c fragment
esp_err_t tty_set_mode(tty_t *tty, unsigned mode);
unsigned tty_get_mode(const tty_t *tty);
```

### Description

Change the mode (TTY_* flags). Switching canonical mode off hands any
half-typed line to readers as it is. ESP_ERR_INVALID_ARG on unknown flags.

## tty_set_timing

### Synopsis

```c fragment
void tty_set_timing(tty_t *tty, unsigned vmin, unsigned vtime);
void tty_get_timing(const tty_t *tty, unsigned *vmin, unsigned *vtime);
```

### Description

How a read behaves outside canonical mode (termios VMIN/VTIME, in tenths
of a second): vmin 0 with vtime 0 returns what is queued, even nothing;
vmin 0 with a vtime waits that long for the first byte (0 bytes: timeout);
otherwise (vmin 1 or more) it waits for at least one byte. The TTY only
stores the numbers; file_tty.c does the waiting. Default 1, 0.

## tty_get_size

### Synopsis

```c fragment
void tty_get_size(const tty_t *tty, unsigned *rows, unsigned *cols);
```

### Description

The terminal's size in character cells. The UART TTY takes it from the
size reports the terminal sends (ESC [ 8 ; rows ; cols t), which never
reach readers; it asks for one at boot (ESC [ 18 t). 24 x 80 until a
report arrives. Other TTYs (ptys) are told with tty_set_size.

## tty_set_size

### Synopsis

```c fragment
esp_err_t tty_set_size(tty_t *tty, unsigned rows, unsigned cols);
```

### Description

Set the size (ioctl TIOCSWINSZ). ESP_ERR_INVALID_ARG when rows or cols is
outside 1..TTY_SIZE_MAX; ESP_ERR_NOT_SUPPORTED on a TTY that takes its
size from the terminal's reports (the UART's).

## tty_set_interrupt_handler

### Synopsis

```c fragment
void tty_set_interrupt_handler(tty_interrupt_handler_t handler);
```

### Description

Set the handler for every TTY; NULL: Ctrl-C only echoes and drops input.

## tty_set_change_hook

### Synopsis

```c fragment
void tty_set_change_hook(void (*hook)(void));
```

### Description

Called, for every TTY, after input is queued for readers, input is read,
output room frees up or the TTY hangs up: whatever waits for a TTY (or a
pty's master side) to become readable or writable (poll()) looks again. It must not block or call
back into the TTY. The process module sets it once at boot; NULL (the
start): nothing is called.

## tty_set_foreground

### Synopsis

```c fragment
void tty_set_foreground(tty_t *tty, int pgid);
```

### Description

Set the foreground process group, or 0 for none.

## tty_get_foreground

### Synopsis

```c fragment
int tty_get_foreground(tty_t *tty);
```

### Description

The foreground process group, or 0 for none.

## tty_file_opened

### Synopsis

```c fragment
void tty_file_opened(tty_t *tty);
void tty_file_closed(tty_t *tty);
```

### Description

Files open on the TTY (file_tty.c tells it of each open and close). When
the last one closes, the backend hears of it (a pty: its slave side is
gone).
