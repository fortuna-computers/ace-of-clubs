// ui_utf8.h: UTF-8 helpers for text that is not NUL-ended (the Markdown view's fragments).
// Header-only so that the pure layout code and its host test need no widget code. Private
// to the widget library (16.26e).
#pragma once

#include <stddef.h>

// The length of the sequence that starts at s[0] by its lead byte alone (no validation), at
// most left (0 when left is 0).
static inline size_t ui__utf8_step(const char *s, size_t left)
{
    unsigned char b = (unsigned char)s[0];
    size_t n = b < 0x80 ? 1 : (b & 0xE0) == 0xC0 ? 2 : (b & 0xF0) == 0xE0 ? 3 : (b & 0xF8) == 0xF0 ? 4 : 1;
    return n > left ? left : n;
}

// The code points in the first len bytes of s (a sequence cut by len counts as one).
static inline size_t ui__utf8_count_n(const char *s, size_t len)
{
    size_t n = 0;
    for (size_t i = 0; i < len; i += ui__utf8_step(s + i, len - i))
        n++;
    return n;
}
