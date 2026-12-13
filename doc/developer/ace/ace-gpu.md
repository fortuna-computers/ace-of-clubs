# ace/gpu.h

The graphics card. Programs draw by writing command bytes, built with the card's client library (`<fortuna_client.h>`: `fc_line()`, `fc_text()`...), to a gpu descriptor, and read the card's events (keyboard, mouse, echo, info; and, in GUI mode, Expose and the like) from one, parsing them with `fc_parser_feed()`.

Programs that open windows do not open the card themselves: they are clients of the window manager. See [GUI development](../gui/README.md). Every call returns -1 and sets `errno` on failure. In Lua, a failure gives `nil, message, errno`, as `io.open` does.

## Functions

- [`ace_gpu_open`](#ace_gpu_open)
- [`ace_gpu_terminal_mode`](#ace_gpu_terminal_mode)

## ace_gpu_open

### Synopsis

```c fragment
#define ACE_GPU_EVENTS 1

int ace_gpu_open(int flags);
```

### Description

Opens the graphics card. `write()` on the descriptor sends command bytes, whole; with `ACE_GPU_EVENTS`, `read()` returns whole events.

### Parameters

- `flags`: `0` to only write, or `ACE_GPU_EVENTS` to also read events

### Return value

A descriptor, or -1 with `EBUSY` (another descriptor already reads events), `ENODEV` (no card answered), `EINVAL` (unknown flags) or `EMFILE`.

### Notes

**Writing.** Fill a buffer with the builders (`fc_mode_switch`, `fc_clear`, `fc_line`, `fc_text`...; each returns the bytes it wrote, or -1 when the buffer is full) and `write()` it. Each `write()` reaches the card whole, never mixed with another process's, and returns the full size, or -1 with `EIO` if the card stopped taking bytes (the buffer is lost). Any number of descriptors may write.

**Events.** Only one descriptor at a time reads events. `read()` gives whole events, raw (as many as fit; `EINVAL` if the buffer cannot hold the next one, 22 bytes at most: `FC_EVENT_MAX_SIZE`); feed each byte to `fc_parser_feed()`. It waits for one unless `O_NONBLOCK` (then `EAGAIN`); `poll()` says `POLLIN` when one is waiting. Events that come while no events descriptor is open are dropped, and so are the oldest when 4 KB of them wait unread.

**Frames.** In double-buffer mode `fc_swap` shows the frame at the next VSync. To know when a frame flipped, send `fc_swap` then `fc_echo(n)`: the `FC_EV_ECHO` with `n` comes just after the flip. That paces a drawing loop at the monitor's rate.

**Leaving.** When the last gpu descriptor closes (also on exit, a crash or a kill), the card goes back to terminal mode and the shell's screen returns. While [kshell](../../user/kshell.md) runs it takes the screen in terminal mode; when it leaves, the events descriptor gets an `FC_EV_INFO` the program did not ask for, with the mode `terminal`: switch the mode back and redraw everything. Handle info events at any time.

**Building.** Add the client library to the program: `$(ACE_FORTUNA_CLIENT)` in the make rule's prerequisites, or `SOURCES hello.c ${ACE_FORTUNA_CLIENT}` with CMake. Unused functions are dropped at link time. Samples in the repository: `programs/tests/gfxdemo/` and `programs/tests/gputest/`.

## ace_gpu_terminal_mode

### Synopsis

```c fragment
int ace_gpu_terminal_mode(void);
```

Lua: `ace.gpu_terminal_mode()`

### Description

Puts the card back in terminal mode, whatever mode a program left it in (as boot and kshell do).

### Return value

0, or -1 with `EBUSY` (a gpu descriptor is open) or `EIO` (no card, or it does not answer).

### Notes

Text sent in the first 100 ms afterwards is lost.
