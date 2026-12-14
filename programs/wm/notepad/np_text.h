// Notepad's text helpers: pure functions, host-tested (test/test_notepad.c).
#ifndef NP_TEXT_H
#define NP_TEXT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// The largest file Notepad opens, and the text area's length limit.
#define NP_MAX 65536

// 0 if buf[0..n) is UTF-8 text without NUL bytes; else -1 with *bad = the
// offset of the first NUL or invalid UTF-8 byte.
int np_check(const char *buf, size_t n, size_t *bad);

// The first '\n' is preceded by '\r' (no '\n': false).
bool np_is_crlf(const char *buf, size_t n);

// Drops each '\r' that comes right before a '\n' (a lone '\r' stays), in
// place. Returns the new length.
size_t np_strip_cr(char *buf, size_t n);

// A malloc'd, NUL-ended copy of text with each '\n' as "\r\n"; *n = its
// length (without the NUL). NULL when out of memory.
char *np_to_crlf(const char *text, size_t *n);

// Line and column of byte offset off in text, both from 1; the column counts
// code points.
void np_line_col(const char *text, size_t off, unsigned *ln, unsigned *col);

// The byte offset where line ln (from 1) starts; SIZE_MAX past the last line
// (a text ending in '\n' has an empty last line).
size_t np_line_start(const char *text, unsigned ln);

// "*name - Notepad": name = path's last component or "Untitled" (path NULL or
// empty); the '*' when modified.
void np_title(char *out, size_t size, const char *path, bool modified);

#endif
