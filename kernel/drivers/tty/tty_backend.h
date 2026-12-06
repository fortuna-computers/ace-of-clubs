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

// Connect a backend to every TTY (they all share the one terminal).
// Output written before this is dropped.
void tty_attach(const tty_backend_t *backend, void *dev);

// Called by the backend, from a task, with bytes typed on the terminal:
// they go to the TTY shown (tty_show).
void tty_input(const char *bytes, size_t len);

// Backends.
esp_err_t tty_uart_start(void);

// Debug input (CONFIG_TTY_USB_INPUT): feed bytes from the debug USB port
// to the shown TTY, as if typed on the terminal.
esp_err_t tty_usb_input_start(void);
