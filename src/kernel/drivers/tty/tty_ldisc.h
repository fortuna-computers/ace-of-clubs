// Line discipline: turns typed bytes into input for readers, plus echo.
// Pure logic (no ESP-IDF, no locking), so it can be tested on the host;
// the caller serializes access.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define TTY_LINE_MAX 255   // characters in an edited line, '\n' not counted

typedef struct {
    // Send text back to the terminal (echo, erase, bell).
    void (*echo)(void *ctx, const char *text, size_t len);
    // Hand finished input to readers. Returns false if there is no room.
    bool (*deliver)(void *ctx, const char *bytes, size_t len);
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
    char line[TTY_LINE_MAX + 1];   // room for the final '\n'
    size_t line_len;
    tty_escape_t escape;
} tty_ldisc_t;

// Starts in canonical mode with echo on.
void tty_ldisc_init(tty_ldisc_t *ld, const tty_ldisc_ops_t *ops);

// Leaving canonical mode delivers the half-typed line as it is.
void tty_ldisc_set_mode(tty_ldisc_t *ld, bool canonical, bool echo);

// Process one byte typed on the terminal.
void tty_ldisc_input(tty_ldisc_t *ld, char c);
