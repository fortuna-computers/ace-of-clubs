// Private interface between the TTY core and its backends.
#pragma once

#include <stddef.h>

#include "esp_err.h"
#include "drivers/tty.h"

typedef struct {
    const char *name;   // for logs, e.g. "UART0"
    // Send bytes to the terminal; blocks until they are queued.
    void (*write)(void *dev, const char *bytes, size_t len);
} tty_backend_t;

// Connect a backend to a TTY. Output written before this is dropped.
void tty_attach(tty_t *tty, const tty_backend_t *backend, void *dev);

// Called by the backend, from a task, with bytes typed on the terminal.
void tty_input(tty_t *tty, const char *bytes, size_t len);

// Backends.
esp_err_t tty_uart_start(tty_t *tty);

// Debug input (CONFIG_TTY_USB_INPUT): feed bytes from the debug USB port
// to tty, as if typed on its terminal.
esp_err_t tty_usb_input_start(tty_t *tty);
