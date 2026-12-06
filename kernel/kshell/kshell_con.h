// kshell's console: the serial terminal on UART0, polled.
//
// While kshell runs every other task is frozen, the UART driver's reader
// among them, so kshell can't go through the TTY or the UART driver. It reads
// and writes UART0's FIFO directly, with the driver's RX interrupt off (what
// sh had not read yet stays in the driver's buffer). Bytes from the debug USB
// port (CONFIG_TTY_USB_INPUT) count as typed too, and what kshell writes is
// mirrored to the debug console as "con >" lines, so kshell-drive.sh can
// drive kshell from the host.
//
// Waiting for a key spins: kshell never sleeps waiting for input.
#pragma once

#include <stdbool.h>
#include <stddef.h>

// Take the terminal (RX interrupt off) and ask it for its size. Call on
// entry, after the world is frozen.
void kshell_con_start(void);

// Give the terminal back (RX interrupt on). Call before the world resumes.
void kshell_con_stop(void);

// Write len bytes; '\n' is sent as "\r\n".
void kshell_write(const char *text, size_t len);

// printf to the terminal; lines longer than 159 characters are cut.
void kshell_print(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

// The next typed byte; waits for it. Escape sequences (keys) come whole,
// one byte per call; the terminal's size reports are taken out.
int kshell_getc(void);

// Like kshell_getc, but gives up after ms milliseconds and returns -1.
int kshell_getc_timeout(unsigned ms);

// Whether the user pressed Ctrl-C since the last call; then it prints "^C"
// and a newline. Commands with long output call it between lines (or
// blocks) and stop when it says so. Other keys typed meanwhile are dropped.
bool kshell_interrupted(void);

// The terminal's size in character cells: the TTY's last known size at
// entry, then whatever size report the terminal sends.
void kshell_con_size(unsigned *rows, unsigned *cols);
