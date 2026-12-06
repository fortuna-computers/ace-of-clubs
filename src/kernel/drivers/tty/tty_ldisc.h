// Line discipline: turns typed bytes into input for readers, plus echo.
// Pure logic (no ESP-IDF, no locking), so it can be tested on the host;
// the caller serializes access.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "utf8.h"

#define TTY_LINE_MAX 255   // bytes in an edited line, '\n' not counted

typedef struct {
    // Send text back to the terminal (echo, erase, bell).
    void (*echo)(void *ctx, const char *text, size_t len);
    // Hand finished input to readers, followed by an end-of-file mark if
    // end_of_file (Ctrl-D). All or nothing: returns false if there is no room.
    bool (*deliver)(void *ctx, const char *bytes, size_t len, bool end_of_file);
    // Ctrl-C was typed while interrupts are on (tty_ldisc_set_interrupt).
    void (*interrupt)(void *ctx);
    void *ctx;
} tty_ldisc_ops_t;

typedef enum {
    ESCAPE_NONE,   // ordinary input
    ESCAPE_START,  // got ESC
    ESCAPE_CSI,    // got ESC [ or ESC O: skipping up to the final byte
} tty_escape_t;

typedef struct {
    tty_ldisc_ops_t ops;
    bool canonical;
    bool echo;
    bool interrupt;                // Ctrl-C calls ops.interrupt, in any mode
    bool crnl;                     // raw mode: '\r' is delivered as '\n'
    char line[TTY_LINE_MAX + 1];   // room for the final '\n'
    size_t line_len;
    tty_escape_t escape;
    utf8_decoder_t utf8;           // a character being typed
} tty_ldisc_t;

// Starts in canonical mode with echo on.
void tty_ldisc_init(tty_ldisc_t *ld, const tty_ldisc_ops_t *ops);

// Leaving canonical mode delivers the half-typed line as it is.
void tty_ldisc_set_mode(tty_ldisc_t *ld, bool canonical, bool echo);

// With interrupts on, Ctrl-C echoes "^C", drops the half-typed line and
// calls ops.interrupt, in canonical and raw mode alike. Off (the start),
// it is an ordinary byte: passed on in raw mode, ignored in canonical mode.
void tty_ldisc_set_interrupt(tty_ldisc_t *ld, bool on);

// With crnl on, raw mode delivers a typed '\r' (Enter) as '\n' and echoes
// it as "\r\n", like termios ICRNL. Off (the start), '\r' passes as it is.
// Canonical mode ends lines on either, whatever the setting.
void tty_ldisc_set_crnl(tty_ldisc_t *ld, bool on);

// Process one byte typed on the terminal. In canonical mode Ctrl-D hands
// the half-typed line to readers without a '\n' (nothing is echoed); on an
// empty line it is end of file. In raw mode it is an ordinary byte.
void tty_ldisc_input(tty_ldisc_t *ld, char c);
