// gopher: display helpers for the terminal, pure.
#pragma once
#include <stddef.h>

// Display helpers; a character is one UTF-8 sequence, one column.
size_t gopher_chars(const char *s);                          // characters in s
size_t gopher_clip(const char *s, int cols);                 // bytes of the longest prefix of at most cols characters
const char *gopher_tail(const char *s, int cols);            // start of the longest suffix of at most cols characters
// The row of a wrapped line that starts at byte off ends before the returned
// offset; it is the last row when the result reaches strlen(line).
size_t gopher_wrap_next(const char *line, size_t off, int cols);
// Case-insensitive (ASCII) substring test.
int gopher_find(const char *text, const char *needle);
