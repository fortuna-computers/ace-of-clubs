# gfx.h

The graphics card's protocol, kernel side: moves programs' command bytes
to the card and the card's events back, whole. What the bytes mean is the
card's client library (sdk/fortuna_client/, vendored): programs build
commands with it and parse events with it; the kernel uses it only for
its own few commands (mode switch, info query) and to frame events.
Below it, drivers/gpu.h is the byte pipe. See
.claude/modules/kernel/gfx.md.

One lock keeps each write whole (never interleaved with another's), and
a reader task takes the card's events (on IRQ) into a ring that the one
events fd reads. When the ring is full it drops other events before Exposes
(a lost Expose leaves part of the screen unpainted). While no events fd is
open, events are dropped.

Errors are returned as negative errno values.

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error) or `-errno`, as each description says.

## Functions

- [`gfx_init`](#gfx_init)
- [`gfx_apply_clock_setting`](#gfx_apply_clock_setting)
- [`gfx_terminal_mode`](#gfx_terminal_mode)
- [`gfx_terminal_mode_if_free`](#gfx_terminal_mode_if_free)
- [`gfx_open`](#gfx_open)
- [`gfx_close`](#gfx_close)
- [`gfx_write`](#gfx_write)
- [`gfx_read`](#gfx_read)
- [`gfx_readable`](#gfx_readable)
- [`gfx_set_change_hook`](#gfx_set_change_hook)
- [`gfx_kshell_left`](#gfx_kshell_left)

## gfx_init

### Synopsis

```c fragment
void gfx_init(void);
```

### Description

At boot, after gpu_init(): starts the event reader, puts the card in
terminal mode and asks for its info (protocol version, memory, maximum
SPI clock, which it then sets). With no card it logs so and goes on.

## gfx_apply_clock_setting

### Synopsis

```c fragment
void gfx_apply_clock_setting(void);
```

### Description

After the SD card is mounted: `gpu.clock_khz`, if set, overrides the card's
advertised clock. A bad value is logged and ignored.

## gfx_terminal_mode

### Synopsis

```c fragment
int gfx_terminal_mode(void);
```

### Description

Put the card in terminal mode, where it shows the UART terminal: resync
(dropping any half command), send the mode switch, then give the card
100 ms to start its terminal. Waits for a write in progress to end.
kshell uses it as it takes the screen. 0, or -EIO (no card, or it doesn't
take bytes).

## gfx_terminal_mode_if_free

### Synopsis

```c fragment
int gfx_terminal_mode_if_free(void);
```

### Description

The same for programs (ace_gpu_terminal_mode): -EBUSY while a gpu fd is
open, whoever holds it.

## gfx_open

### Synopsis

```c fragment
int gfx_open(bool events);
```

### Description

A new gpu open. events: it reads the card's events (one at a time).
If the card never answered an info query, asks again first (200 ms).
0, -EBUSY (events, and another open has them), -ENODEV (no card).

## gfx_close

### Synopsis

```c fragment
void gfx_close(bool events);
```

### Description

An open goes away (events as given to gfx_open). The last one puts the
card back in terminal mode, whatever mode it was left in.

## gfx_write

### Synopsis

```c fragment
ssize_t gfx_write(const void *buf, size_t n);
```

### Description

Send n command bytes to the card, whole: no other write and no mode
switch comes between them. Waits while the card is busy. Returns n, or
-EIO when the card stopped taking bytes (they are lost, and the card is
resynced so the next write starts clean). n == 0: 0.

## gfx_read

### Synopsis

```c fragment
ssize_t gfx_read(void *buf, size_t len, unsigned ticks);
```

### Description

Take as many whole events as fit in len bytes, raw (for fc_parser_feed),
waiting up to ticks for one (0: no wait). Returns the bytes taken; 0 for
len 0; -EAGAIN when none came in time; -EINVAL when the next event alone
is larger than len.

## gfx_readable

### Synopsis

```c fragment
bool gfx_readable(void);
```

### Description

Whether an event is waiting (poll's POLLIN on the events fd).

## gfx_set_change_hook

### Synopsis

```c fragment
void gfx_set_change_hook(void (*hook)(void));
```

### Description

Called after each event stored for the events fd (the file module's poll
nudge). Set once at boot; NULL: none.

## gfx_kshell_left

### Synopsis

```c fragment
void gfx_kshell_left(void);
```

### Description

kshell calls it after resuming the computer: if a gpu fd is open, asks
the card for its info, so the events reader learns the card is back in
terminal mode (kshell switched it) and can redraw.
