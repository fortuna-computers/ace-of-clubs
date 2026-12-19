// The graphics card's protocol, kernel side: moves programs' command bytes
// to the card and the card's events back, whole. What the bytes mean is the
// card's client library (sdk/fortuna_client/, vendored): programs build
// commands with it and parse events with it; the kernel uses it only for
// its own few commands (mode switch, info query) and to frame events.
// Below it, drivers/gpu.h is the byte pipe. See
// .claude/modules/kernel/gfx.md.
//
// One lock keeps each write whole (never interleaved with another's), and
// a reader task takes the card's events (on IRQ) into a ring that the one
// events fd reads. When the ring is full it drops other events before Exposes
// (a lost Expose leaves part of the screen unpainted). While no events fd is
// open, events are dropped.
//
// Errors are returned as negative errno values.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

// At boot, after gpu_init(): starts the event reader, puts the card in
// terminal mode and asks for its info (protocol version, memory, maximum
// SPI clock, which it then sets). With no card it logs so and goes on.
void gfx_init(void);

// After the SD card is mounted: gpu.clock_khz, if set, overrides the card's advertised clock.
void gfx_apply_clock_setting(void);

// Put the card in terminal mode, where it shows the UART terminal: resync
// (dropping any half command), send the mode switch, then give the card
// 100 ms to start its terminal. Waits for a write in progress to end.
// kshell uses it as it takes the screen. 0, or -EIO (no card, or it doesn't
// take bytes).
int gfx_terminal_mode(void);

// The same for programs (ace_gpu_terminal_mode): -EBUSY while a gpu fd is
// open, whoever holds it.
int gfx_terminal_mode_if_free(void);

// A new gpu open. events: it reads the card's events (one at a time).
// If the card never answered an info query, asks again first (200 ms).
// 0, -EBUSY (events, and another open has them), -ENODEV (no card).
int gfx_open(bool events);

// An open goes away (events as given to gfx_open). The last one puts the
// card back in terminal mode, whatever mode it was left in.
void gfx_close(bool events);

// Send n command bytes to the card, whole: no other write and no mode
// switch comes between them. Waits while the card is busy. Returns n, or
// -EIO when the card stopped taking bytes (they are lost, and the card is
// resynced so the next write starts clean). n == 0: 0.
ssize_t gfx_write(const void *buf, size_t n);

// Take as many whole events as fit in len bytes, raw (for fc_parser_feed),
// waiting up to ticks for one (0: no wait). Returns the bytes taken; 0 for
// len 0; -EAGAIN when none came in time; -EINVAL when the next event alone
// is larger than len.
ssize_t gfx_read(void *buf, size_t len, unsigned ticks);

// Whether an event is waiting (poll's POLLIN on the events fd).
bool gfx_readable(void);

// Called after each event stored for the events fd (the file module's poll
// nudge). Set once at boot; NULL: none.
void gfx_set_change_hook(void (*hook)(void));

// kshell calls it after resuming the computer: if a gpu fd is open, asks
// the card for its info, so the events reader learns the card is back in
// terminal mode (kshell switched it) and can redraw.
void gfx_kshell_left(void);
