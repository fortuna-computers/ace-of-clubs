// TTY: the kernel's abstract terminal, like a Unix TTY.
//
// A TTY sits between programs (kshell, the shell, later file descriptors)
// and a backend that moves bytes (UART0 now; later the graphics card's
// virtual consoles or a GUI window). In canonical mode it edits the input
// line itself and read() returns whole lines; in raw mode bytes pass through.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

#include "esp_err.h"
#include "freertos/FreeRTOS.h"

// TTY numbers. Both are virtual terminals on the one serial terminal, UART0
// (the DevKit's "UART" port), like Linux's Alt-F1/F2 consoles: the UART shows
// one at a time (tty_show). Keys go to the shown TTY; the hidden one's
// writes wait until it is shown again.
#define TTY_UART   0   // the everyday terminal (init, sh); shown at boot
#define TTY_KSHELL 1   // kshell's own, shown while kshell runs
#define TTY_COUNT  2

// Mode flags for tty_set_mode().
#define TTY_CANONICAL (1u << 0)   // line editing; read() returns whole lines
#define TTY_ECHO      (1u << 1)   // echo typed input back to the terminal
#define TTY_SIGNALS   (1u << 2)   // Ctrl-C stops the foreground group (termios ISIG)
#define TTY_CRNL      (1u << 3)   // raw mode: Enter (\r) reaches readers as \n (ICRNL)
#define TTY_DEFAULT_MODE (TTY_CANONICAL | TTY_ECHO | TTY_SIGNALS | TTY_CRNL)

typedef struct tty tty_t;

// Set up every TTY and start its backend. Call once at boot.
esp_err_t tty_init(void);

// The TTY with the given number, or NULL (logged) if there is none.
tty_t *tty_get(int number);

// What tty_read returns when its timeout runs out.
#define TTY_TIMEOUT (-1)

// Read up to len bytes into buf. Blocks until input is available or the
// timeout (in ticks; portMAX_DELAY waits forever) runs out. In canonical
// mode it returns at most one line, '\n' included; a line longer than len
// is returned over several reads, and Ctrl-D ends a line without '\n'.
// Returns the number of bytes read; 0 for end of file (Ctrl-D on an empty
// line in canonical mode, once per Ctrl-D: the next read waits again);
// TTY_TIMEOUT when the timeout ran out.
ssize_t tty_read(tty_t *tty, char *buf, size_t len, TickType_t timeout);

// Whether a read would return without waiting: input is queued (in
// canonical mode only whole lines and Ctrl-D are) or end of file. Like a
// waiting read, it shows what is pending on the mirror (a prompt).
bool tty_readable(tty_t *tty);

// Write len bytes. '\n' is sent as "\r\n". Returns len. While tty is
// hidden (tty_show) it waits until it is shown again.
size_t tty_write(tty_t *tty, const char *buf, size_t len);

// Show tty on the serial terminal: typed keys go to it from now on, and its
// writes go out. The TTY shown before keeps its input and its state (mode,
// foreground group); its writes wait. Nothing is redrawn: what the screen
// shows is up to the TTYs' users.
void tty_show(tty_t *tty);

// Whether tty is the one shown.
bool tty_is_shown(tty_t *tty);

// Wait until tty is shown, at most timeout ticks. Returns whether it is.
bool tty_wait_shown(tty_t *tty, TickType_t timeout);

// Change the mode (TTY_* flags). Switching canonical mode off hands any
// half-typed line to readers as it is. ESP_ERR_INVALID_ARG on unknown flags.
esp_err_t tty_set_mode(tty_t *tty, unsigned mode);
unsigned tty_get_mode(const tty_t *tty);

// How a read behaves outside canonical mode (termios VMIN/VTIME, in tenths
// of a second): vmin 0 with vtime 0 returns what is queued, even nothing;
// vmin 0 with a vtime waits that long for the first byte (0 bytes: timeout);
// otherwise (vmin 1 or more) it waits for at least one byte. The TTY only
// stores the numbers; file_tty.c does the waiting. Default 1, 0.
void tty_set_timing(tty_t *tty, unsigned vmin, unsigned vtime);
void tty_get_timing(const tty_t *tty, unsigned *vmin, unsigned *vtime);

// The terminal's size in character cells. Taken from the size reports the
// terminal sends (ESC [ 8 ; rows ; cols t), which never reach readers; the
// TTY asks for one at boot (ESC [ 18 t). 24 x 80 until a report arrives.
void tty_get_size(const tty_t *tty, unsigned *rows, unsigned *cols);

// Ctrl-C. The TTY knows which processes are in the foreground (the ones
// the user is typing to) only as a process group number; what stopping
// them means is up to the interrupt handler, which the process module
// installs at boot.
//
// While a foreground group is set and the mode has TTY_SIGNALS, Ctrl-C
// (canonical or raw) echoes "^C", drops the half-typed line and any unread
// input, and calls the handler with that group from the TTY's input task.
// The handler may block (that input waits meanwhile) but must not call back
// into this TTY. With no foreground group (0, the start) or TTY_SIGNALS off,
// Ctrl-C is an ordinary byte: passed on in raw mode, ignored in canonical
// mode.
typedef void (*tty_interrupt_handler_t)(int pgid);

// Set the handler for every TTY; NULL: Ctrl-C only echoes and drops input.
void tty_set_interrupt_handler(tty_interrupt_handler_t handler);

// Called, for every TTY, after input is queued for readers and after
// tty_show changes the TTY shown: whatever waits for a TTY to become
// readable or writable (poll()) looks again. It must not block or call
// back into the TTY. The process module sets it once at boot; NULL (the
// start): nothing is called.
void tty_set_change_hook(void (*hook)(void));

// Set the foreground process group, or 0 for none.
void tty_set_foreground(tty_t *tty, int pgid);

// The foreground process group, or 0 for none.
int tty_get_foreground(tty_t *tty);
