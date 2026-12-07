# Plan: task 9.0.1, graphics card protocol module (`gfx`)

Planned 2026-12-06 with Andre. A fresh session develops it: read this file,
`.claude/modules/kernel/drivers.md` ("Graphics card link"), the card's
`~/prj/fortuna-graphics-card/doc/protocol.md` (the byte protocol: commands,
events, the event stream) and `client/fortuna_client.h` there (the library
this plan vendors); follow the steps; ask Andre before departing from them.
When done, delete this file in the same commit (decisions and open questions
go in the commit message, as usual) and mark 9.0.1 implemented in `TASKS.md`.

## Goal

Programs draw on the graphics card and receive its events (keyboard, mouse,
info, echo, and in GUI mode Expose/focus/...). The kernel only **moves
bytes**: a program builds command bytes with the card's own client library
(`fortuna_client`, `fc_line()` etc.), `write()`s them to a gpu fd, and
`read()`s/`poll()`s whole events from it, parsing them with
`fc_parser_feed()`. The mechanism is neutral about 9.0.3 (whether windows
draw directly or through the window manager): several processes may hold a
gpu fd, each `write()` reaches the card whole, one fd reads events.

## Decisions taken (Andre's choices, 2026-12-06)

1. **fd + `fortuna_client`.** No typed drawing calls in the kernel ABI. The
   protocol is defined once, by the card's library.
2. **Vendored copy** of `fortuna_client.{h,c}` in `sdk/fortuna_client/`,
   unchanged, with a `SOURCE` note (card repo commit) and a refresh script.
   The repo builds without the card's repo next to it.
3. **`ace_gpu_open(flags)`** in `<ace/gpu.h>` returns the fd (like
   `mq_open`/`socket`); no `/dev`.
4. **Neutral sharing.** Any number of gpu fds; each `write()` goes to the
   card whole, never interleaved with another's (a client's
   `fc_set_target` + draws stay together). Only one fd reads events: the one
   opened with `ACE_GPU_EVENTS`; a second such open is `EBUSY`. Who opens
   what (WM only, or every client too) is 9.0.3's decision.
5. **`fc_*` compiled into each program** (the SDK builds
   `fortuna_client.c` with the program, as it does `rodata_align.c`); the
   kernel compiles its own copy for itself. `fc_*` are not in the kernel ABI
   (`symbols.txt`).
6. **Module layout:** `kernel/gfx.h`, `kernel/gfx/`, fd kind
   `kernel/file/file_gfx.c`, program calls in `kernel/proc/proc_ace.c`.
   `drivers/gpu` stays the byte pipe.
7. **No VSync pin** (TASKS 9.0.1 listed one). Over SPI at 1.2 MHz the link,
   not the monitor, sets the pace; X-style command drawing doesn't need it
   (X11's core protocol has none), and double buffering + `0x2C` (swap at
   VSync) avoids tearing, with BUSY holding writes back. A program that must
   know when a frame flipped sends `fc_swap` then `fc_echo(n)`: the card runs
   nothing after `0x2C` until the VSync, so the echo event arrives just after
   the flip. The GPIO stays free for B1. Revisit with a faster link.
8. **Back to terminal mode when the last gpu fd closes** (any fd, events or
   not; exit, crash and kill close fds too): resync, then the mode switch, so
   sh's screen returns. While any gpu fd is open, `ace_gpu_terminal_mode()`
   is `EBUSY`.
9. **kshell exit sends an info query** when gpu fds are open: the events
   reader gets an `FC_EV_INFO` with mode = terminal (kshell switched the card
   and cleared the screen) and can switch back and redraw everything.
   Programs must handle an info event they didn't ask for.
10. **`/sys/tests/gfxdemo`**, a visual check program, besides the automated
    `gputest`.

## Behavior (Claude's choices)

### Kernel interface (`kernel/gfx.h`)

- `gfx_init()`: at boot, after `gpu_init()`, replacing `main.c`'s
  `card_to_terminal()`. Starts the event reader task, puts the card in
  terminal mode, sends the info query and waits up to 200 ms for the answer:
  logs the card's protocol version (warns if not `FC_PROTOCOL_VERSION`),
  memory and max SPI clock, and sets `gpu_set_clock(max_spi_clock_khz)`. No
  answer: logs "no graphics card" and goes on (the board boots without one).
- `gfx_terminal_mode()`: moved here from the driver (`gpu_terminal_mode()` is
  removed from `drivers/gpu.h`, as drivers.md already says). Takes the write
  lock, resyncs, sends `fc_mode_switch(FC_MODE_TERMINAL)`, waits 100 ms.
- `gfx_open(bool events, ...)` / `gfx_close(...)` / `gfx_write(buf, n)` /
  `gfx_read(buf, n)` / readiness for poll: what `file_gfx.c` calls. Exact
  shape is Claude's; keep it narrow.
- `gfx_kshell_left()`: kshell calls it after `resume()`; sends the info
  query if any gpu fd is open.

### The write lock

- One mutex (`gfx`'s, not the driver's) held for a whole `write()`, a
  terminal-mode switch, and every event read. `gpu_transfer` chunks at 1 KB
  under its own lock, so `gfx`'s lock is what keeps one `write()` whole.
- kshell calls `gfx_terminal_mode()` (not the driver) so it takes the same
  lock: a write frozen mid-way finishes first through priority inheritance
  (as other locks do, kshell.md), and the card never gets a half command
  followed by kshell's mode switch.
- `write()` sends everything or fails: BUSY timeout → `EIO`, and the kernel
  resyncs before releasing the lock (the next write starts on a clean
  opcode; the failed buffer is lost). No short writes. `n == 0` → 0.
- Bytes received during a write are the card's event stream: feed them to
  the event framer (below), never drop them.

### Events

- The reader task is the driver's single IRQ waiter
  (`gpu_wait_irq`, DECISIONS 2026-12-05): on IRQ it takes the lock and reads
  with no-ops (`gpu_transfer(NULL, rx, n)`) until IRQ goes high, in chunks
  of e.g. 64 bytes.
- Framing: every received byte goes through an `FcParser`; idle 0xFF bytes
  vanish, each completed event is stored as **its raw bytes** (from the
  parser's buffer, `p->buf`/length before reset, or by re-reading
  `event_size` logic: pick the simplest that uses the library unchanged) in
  a ring of whole events (`gfx/gfx_events.c`, plain C, host-tested; 4 KB).
  `FC_EV_ERROR` bytes (stream out of step) are dropped and counted, logged
  once per burst.
- Ring full: the oldest whole events are dropped (counted, logged once per
  burst). Open question below (GUI Exposes).
- No events reader: events are dropped (counted), except the kernel's own
  info answers at boot and in `gfx_open`.
- `read()` on the events fd returns as many **whole** events as fit; a
  buffer too small for the next event → `EINVAL`; nothing queued → blocks
  (Ctrl-C/kill still reach it, like pipes) or `EAGAIN` with `O_NONBLOCK`
  (`fcntl`). `read()` on a fd opened without `ACE_GPU_EVENTS` → `EBADF`.
- `poll`: `POLLIN` on the events fd while the ring holds an event (nudge on
  every stored event, as the other kinds do, `file_poll.c`); `POLLOUT`
  always (writes wait for BUSY themselves).

### Program interface (`sdk/include/ace/gpu.h`)

```c
#define ACE_GPU_EVENTS 1   // this fd reads the card's events (one at a time)

// Opens the graphics card: write() sends command bytes (built with
// <fortuna_client.h>), whole; read() on an ACE_GPU_EVENTS fd returns whole
// events (feed them to fc_parser_feed). The card goes back to terminal mode
// when the last gpu fd closes. -1 and errno: EBUSY (another fd reads
// events), ENODEV (no card answered), EINVAL (unknown flags), EMFILE.
int ace_gpu_open(int flags);
```

- `ENODEV`: if `gfx` has no info from the card yet, `gfx_open` asks again
  and waits 200 ms (the card may have started after the ESP).
- `sdk/symbols.txt`: `ace_gpu_open proc_ace_gpu_open`. Update
  `.claude/modules/kernel/syscalls.md`'s Graphics card row.
- `ace_gpu_terminal_mode()` stays; `EBUSY` while a gpu fd is open.
- Children inherit gpu fds through spawn's stdio/fd rules like any fd; a
  `dup` shares the same open (the events role goes with it).

### SDK

- `sdk/fortuna_client/fortuna_client.{h,c}`: unchanged copies;
  `sdk/fortuna_client/SOURCE`: card repo and commit (`49aef66` last touched
  `client/` when planned; use the current one); `sdk/fortuna_client/update.sh`:
  copies from `${FORTUNA_CARD:-$HOME/prj/fortuna-graphics-card}/client/`
  and rewrites `SOURCE`.
- `ace.mk`: `-I $(ACE_SDK)/fortuna_client` in `ACE_CFLAGS`, and a variable
  (e.g. `ACE_FORTUNA_CLIENT := $(ACE_SDK)/fortuna_client/fortuna_client.c`)
  a program adds to its sources; `--gc-sections` drops what it doesn't use.
  The same for `ace-program.cmake`. Check it compiles with the SDK's flags
  (`-std=gnu23 -Wall -Wextra`; it only uses `static_assert` from
  `<assert.h>`).
- `sdk/README.md`: a "Graphics" section: open, build a buffer, write, read
  events, the "terminal mode on last close" rule, the unsolicited info event
  after kshell, and the `fc_swap` + `fc_echo` frame sync.
- `kernel/main/CMakeLists.txt`: `gfx/` sources plus
  `../../sdk/fortuna_client/fortuna_client.c` and its include dir.

## Steps

1. Vendor `fortuna_client` (SOURCE, update.sh); kernel CMake and SDK flags
   pick it up; build.
2. `gfx/gfx_events.c` (ring of whole events) with host tests in
   `kernel/gfx/test/` (`make test`).
3. `gfx.h` + `gfx/gfx.c`: init, lock, reader task, write, terminal mode,
   info query. Move `gpu_terminal_mode()` out of `drivers/gpu/gpu.c`/`gpu.h`;
   `main.c` calls `gfx_init()`; kshell's freeze calls `gfx_terminal_mode()`
   and `gfx_kshell_left()` after `resume()`; `proc_ace_gpu_terminal_mode`
   goes through `gfx` (EBUSY rule).
4. `file/file_gfx.c` (`file_open_gfx` in `file.h`), `proc_ace_gpu_open`,
   `<ace/gpu.h>`, `symbols.txt`.
5. `programs/tests/gputest` (modes below) and `test/board/gfx.t`
   (`needs card`); `programs/tests/gfxdemo`; register both in `rom.cmake`.
6. Docs: drivers.md (link section: `gpu_terminal_mode` gone, VSync line in
   "open" removed), a new `.claude/modules/kernel/gfx.md`, `design.md`'s
   module index, syscalls.md, sdk/README.md. TASKS: 9.0.1 note "VSync pin
   dropped" (already written at planning time).

## Tests

Host (`make test`): the event ring: whole events in and out, a read buffer
smaller than the next event, wrap-around, full ring drops the oldest whole
events, counts.

Board, `gputest` (one check per line, like `mqtest`), card needed:
- echo round trip: write `fc_echo(0x5A)`, read an `FC_EV_ECHO` 0x5A within
  100 ms; 20 echoes in one write come back in order.
- info: `fc_info` → `FC_EV_INFO`, protocol version 2, mode terminal.
- a second `ace_gpu_open(ACE_GPU_EVENTS)` → `EBUSY`; `ace_gpu_open(0)` while
  it's held → works; read on that one → `EBADF`; unknown flags → `EINVAL`.
- `ace_gpu_terminal_mode()` while a gpu fd is open → `EBUSY`.
- poll: `POLLIN` only after an echo was sent; `O_NONBLOCK` read with nothing
  → `EAGAIN`; a too-small buffer → `EINVAL`.
- whole writes: mode `child` — two writer processes each write, 200 times,
  a buffer of [~500 bytes of drawing, `fc_echo(id)`]; the reader sees 400
  echoes, no `FC_EV_ERROR`, and a final `fc_echo` + info still answer (the
  stream stayed in step).
- frame sync: single-buffer graphics mode, 30 × [`fc_swap`, `fc_echo`]
  written one after another: average gap between echoes 15–18 ms.
- big write: an `fc_raw_pixels` of 320×240 (38 KB) in one `write()`,
  returns its full size; an echo after it answers.
- last close returns terminal mode: open, switch to graphics, close; the
  card sends its window-size report (`ESC[8;R;Ct`) on returning to terminal
  mode, so the battery's terminal sees the prompt again (`gfx.t`: commands
  after it work).
- crash/kill: a `gputest crash` child holding the fd in graphics mode
  faults; sh comes back on screen (the next command's output is seen).

kshell (by hand or `test_kshell.py` if cheap): with `gfxdemo` up, enter
kshell (screen shows kshell), `exit`; gfxdemo receives the info event and
redraws.

By eye (Andre): `gfxdemo` draws lines, rects, text and a moving shape with
`fc_swap` pacing; shows each keyboard/mouse event as text; Esc quits and the
shell is back.

## Left open

- **Full event ring vs GUI Expose:** the card never drops Expose events, but
  the kernel ring drops the oldest when full. Fine for 9.0.1 (one reader that
  keeps up); 9.0.3/9.1 may need Exposes kept. Record in OPEN_QUESTIONS.
- **9.0.2 is covered by this plan** (DECISIONS 2026-12-07 "Input events
  (9.0.2)"): give `.claude/modules/kernel/gfx.md` a short "Input" section
  (keys and mouse enter at the card's USB host; events through the
  `ACE_GPU_EVENTS` fd in graphics/GUI mode; characters and xterm mouse
  reports over the UART in terminal mode), and mark 9.0.2 implemented in
  `TASKS.md` together with 9.0.1.
- **Forced kill during a write** (busy process, `kill` from kshell/sh) may
  leave the `gfx` lock taken, like the known "a lock it held stays taken"
  case (STATUS "Seen, not fixed"). Check whether a write blocked in
  `gpu_transfer` can be killed cleanly; if not, record it.
- The kshell `gpu` command keeps using the raw driver (kshell is frozen).
