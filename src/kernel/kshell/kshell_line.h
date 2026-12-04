// kshell's line editor: UTF-8 text, Backspace, Ctrl-U, Ctrl-C, and Up/Down
// through the history of earlier lines. The TTY runs in raw mode and kshell feeds every typed
// byte here. Pure C (no ESP-IDF), so it is tested on the host.
//
// It lives in kshell for now; when the shell needs it too, it moves out
// into its own readline-style library (see DECISIONS.md, TTY structure).
#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "utf8.h"

#define KSHELL_LINE_MAX 255   // bytes in a line, '\0' not counted
#define KSHELL_HISTORY  16    // lines remembered; the oldest is dropped first

typedef enum {
    LINE_ESCAPE_NONE,    // ordinary input
    LINE_ESCAPE_START,   // got ESC
    LINE_ESCAPE_CSI,     // got ESC [ or ESC O: waiting for the final byte
} kshell_line_escape_t;

typedef struct {
    // Send text to the terminal: echo, erase, bell.
    void (*echo)(void *ctx, const char *text, size_t len);
    void *ctx;

    char line[KSHELL_LINE_MAX + 1];   // the line on screen, '\0'-terminated
    size_t len;
    kshell_line_escape_t escape;
    utf8_decoder_t utf8;              // a character being typed

    // History ring: history[(newest - k) mod KSHELL_HISTORY] is the k-th
    // most recent line, for k < history_count.
    char history[KSHELL_HISTORY][KSHELL_LINE_MAX + 1];
    size_t history_count;
    size_t newest;
    size_t browse;                     // 0: a new line; k: showing k-th most recent
    char draft[KSHELL_LINE_MAX + 1];   // the new line, kept while browsing
} kshell_line_t;

void kshell_line_init(kshell_line_t *ed, void (*echo)(void *ctx, const char *text, size_t len),
                      void *ctx);

// Process one typed byte. When it is Enter, copies the finished line
// (without '\n') into out, which has room for KSHELL_LINE_MAX + 1 bytes,
// and returns true. Ctrl-C shows "^C", drops the line and returns true
// with an empty out. Otherwise returns false and leaves out alone.
bool kshell_line_input(kshell_line_t *ed, char c, char *out);
