#include "tty_escape.h"

#include <stdio.h>
#include <string.h>

// Writes the escape of c into buf (room for TTY_ESCAPE_MAX + 1) and
// returns its length.
static size_t escape_byte(char *buf, unsigned char c)
{
    switch (c) {
    case '\r': return (size_t)sprintf(buf, "\\r");
    case '\n': return (size_t)sprintf(buf, "\\n");
    case '\t': return (size_t)sprintf(buf, "\\t");
    case '\a': return (size_t)sprintf(buf, "\\a");
    case '\b': return (size_t)sprintf(buf, "\\b");
    case '"':  return (size_t)sprintf(buf, "\\\"");
    case '\\': return (size_t)sprintf(buf, "\\\\");
    }
    if (c >= 0x20 && c <= 0x7e)
        return (size_t)sprintf(buf, "%c", c);
    return (size_t)sprintf(buf, "\\x%02x", c);
}

size_t tty_escape(char *out, size_t out_size, const char *in, size_t len)
{
    size_t used = 0;
    size_t i;
    for (i = 0; i < len; i++) {
        char piece[TTY_ESCAPE_MAX + 1];
        size_t n = escape_byte(piece, (unsigned char)in[i]);
        if (used + n + 1 > out_size)
            break;
        memcpy(out + used, piece, n);
        used += n;
    }
    if (out_size > 0)
        out[used] = '\0';
    return i;
}
