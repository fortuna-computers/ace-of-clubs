// Turn raw terminal bytes into readable text for logs: "\x1b[2J\r\n".
// Pure C, tested on the host.
#pragma once

#include <stddef.h>

// The longest escape of one byte ("\xHH"), for sizing the output buffer.
#define TTY_ESCAPE_MAX 4

// Escape len bytes into out (out_size includes the final '\0'). Stops
// before a byte whose escape wouldn't fit. Returns the number of input
// bytes consumed, so the caller can continue in another buffer.
size_t tty_escape(char *out, size_t out_size, const char *in, size_t len);
