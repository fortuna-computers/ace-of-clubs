// Reports the terminal sends among the typed bytes. Pure logic (no
// ESP-IDF), so it can be tested on the host.
//
// The graphics card's terminal (and xterm) tells its size as
// ESC [ 8 ; rows ; cols t: on its own at start, after a mode switch back to
// terminal mode or a font/resolution change, and as the answer to
// ESC [ 18 t. The TTY takes these out of the input and keeps the size.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#define TTY_SIZE_QUERY "\x1b[18t"   // asks the terminal for a size report

// If a size report starts at bytes[0], return its length and set *rows and
// *cols (both 1..9999); otherwise return 0. A report with a size of 0 or
// out of range still counts (its length is returned) but sets nothing.
size_t tty_report_size(const char *bytes, size_t len, unsigned *rows, unsigned *cols);

// Whether bytes end inside an escape sequence (ESC, or ESC [ / ESC O and
// parameters without the final byte yet): the rest is probably on its way.
bool tty_report_incomplete(const char *bytes, size_t len);
