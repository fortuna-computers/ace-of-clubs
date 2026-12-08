// Private interface between the TTY core and its backends (the UART, the
// debug USB input, pseudo-terminals).
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

#include "esp_err.h"
#include "drivers/tty.h"

typedef struct {
    const char *name;   // for logs, e.g. "UART0"
    // Send bytes to the terminal. With room set, it must never block: it
    // takes what fits and drops the rest (logged). Without, it may block
    // until the bytes are queued.
    void (*write)(void *dev, const char *bytes, size_t len);
    // Optional: bytes write takes now without dropping any. NULL: always
    // enough (the UART). Called with the TTY's lock held.
    size_t (*room)(void *dev);
    // Optional: the last file open on the TTY closed (tty_file_closed).
    // Called outside the TTY's lock; it may destroy the TTY.
    void (*closed)(void *dev);
} tty_backend_t;

// Connect a backend to the static TTYs (they all share the one terminal).
// Output written before this is dropped.
void tty_attach(const tty_backend_t *backend, void *dev);

// A new TTY made at run time (a pty's slave side), on backend and dev,
// named name in logs and the mirror (copied; up to 7 characters). It takes
// no size reports out of its input; its size starts at 24 x 80. Returns
// ESP_OK and the TTY in *out, or ESP_ERR_NO_MEM.
esp_err_t tty_create(const char *name, const tty_backend_t *backend, void *dev,
                     tty_t **out);

// Free a TTY from tty_create. No one may use it any more: no file open on
// it, no reader, writer or input feeder.
void tty_destroy(tty_t *tty);

// Called by the backend, from a task, with bytes typed on the terminal.
// tty_input feeds the UART TTY (the UART and debug USB backends).
void tty_input_to(tty_t *tty, const char *bytes, size_t len);
void tty_input(const char *bytes, size_t len);

// Like tty_input_to, for a writer that can wait (a pty's master side): it
// feeds only what the input queue surely has room for, waiting up to
// timeout (ticks) while the queue is too full and a reader can make
// progress (raw mode, or canonical with input queued). In canonical mode
// with an empty queue nothing waits: an overlong line goes to the line
// discipline, which drops it with a bell, as typing does. Ctrl-C (with a
// foreground group and TTY_SIGNALS) never waits. Returns the bytes fed (at
// least 1) or TTY_TIMEOUT.
ssize_t tty_input_wait(tty_t *tty, const char *bytes, size_t len, TickType_t timeout);

// Whether tty_input_wait would feed a byte now without waiting.
bool tty_input_ready(tty_t *tty);

// The terminal went away: reads give end of file once the queue is empty,
// writes TTY_HUNG_UP, and the foreground group, if any, gets the interrupt
// handler with SIGHUP (called from this task).
void tty_hang_up(tty_t *tty);

// The backend has more room (it took output away): waiting writers and
// pollers look again.
void tty_room_changed(tty_t *tty);

// Nudge pollers (the change hook): a backend's own readiness changed.
void tty_changed(void);

// Backends.
esp_err_t tty_uart_start(void);

// Debug input (CONFIG_TTY_USB_INPUT): feed bytes from the debug USB port
// to the TTY, as if typed on the terminal.
esp_err_t tty_usb_input_start(void);
