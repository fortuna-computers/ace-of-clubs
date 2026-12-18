// ftp: the pure text helpers (17.2b): the long listing line and the word splitter of the
// interactive prompt. No I/O. Host-tested (test/test_ftp_cli.c).
#pragma once
#include <stddef.h>

#include "ftp_list.h"

// "d          -  2026-12-17 10:04  name": type (d, l or -), size ("-" if unknown), date in
// local time ("?" if unknown), name. 0, or -1 if it does not fit.
int ftp_fmt_long(const ftp_entry *e, char *out, size_t size);

// Splits line in place into words on blanks; "..." keeps blanks (and \" is a quote) inside
// one word. A trailing newline is dropped. Returns the word count, -1 for a missing closing
// quote or more than max words. argv[n] is NULL when n < max.
int ftp_split_words(char *line, char **argv, int max);
