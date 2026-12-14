// gopher: the terminal: raw mode, alternate screen, keys, the status line.
#pragma once
#include <stddef.h>

enum {
    KEY_TIMEOUT = -1,
    KEY_EOF = -2,
    KEY_ENTER = '\r',
    KEY_BACKSPACE = 0x7f,
    KEY_CTRL_C = 3,
    KEY_CTRL_D = 4,
    KEY_UP = 0x100, KEY_DOWN, KEY_LEFT, KEY_RIGHT, KEY_PGUP, KEY_PGDN, KEY_HOME, KEY_END,
    KEY_ESC,
};

// Raw mode, alternate screen, cursor hidden. -1 (errno set) when stdin is not
// a terminal. The caller puts it back with term_close() on every way out.
int term_open(void);
void term_close(void);
void term_size(int *rows, int *cols);
// The next key (a byte, or one of the codes above), or KEY_TIMEOUT after
// timeout_ms (-1: wait for ever). Non-ASCII text comes byte by byte.
int term_key(int timeout_ms);

// Row 1 is the title, the last row the status line; rows are 1-based.
// Write text clipped to the width, padded with spaces; inverse for the title.
void term_title(const char *text);
void term_status(const char *text);
// A one-line editor on the status line, over what buf holds. 1 on Enter, 0 on
// Esc (buf is left as it was).
int term_prompt(const char *label, char *buf, size_t size);
// label then y/n on the status line: 1 for y.
int term_confirm(const char *label);
