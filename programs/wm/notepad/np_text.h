// Notepad's text helpers: pure functions, host-tested (test/test_notepad.c).
#ifndef NP_TEXT_H
#define NP_TEXT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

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

// Find flags: the same values as ui.h's UI_FIND_* (notepad.c asserts it).
#define NP_FIND_CASE 0x01
#define NP_FIND_WORD 0x02
#define NP_FIND_UP   0x04
#define NP_FIND_WRAP 0x08

// The next match of what in text[0..len) from off (the selection's end going
// down, its start going up). CASE: exact (else ASCII letters fold); WORD: the
// neighbours are not word characters (ASCII letters, digits, '_', bytes >=
// 0x80); UP: backward, a match must end at or before off; WRAP: go on from the
// other end. True and [*s, *e) when found; empty what never matches.
bool np_find(const char *text, size_t len, size_t off, const char *what,
             unsigned flags, size_t *s, size_t *e);

// A malloc'd copy of text with every match of what replaced by with (flags
// CASE and WORD; UP and WRAP ignored); *count = the matches. NULL on ENOMEM.
char *np_replace_all(const char *text, const char *what, const char *with,
                     unsigned flags, size_t *count);

// "HH:MM YYYY-MM-DD" of t in local time (size >= 17).
void np_time_date(char *out, size_t size, time_t t);

#endif
