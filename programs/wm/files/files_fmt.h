// files_fmt.h: the file list's size and date text (pure, host-tested).
#ifndef FILES_FMT_H
#define FILES_FMT_H

#include <stddef.h>
#include <sys/types.h>
#include <time.h>

// "12 B", "1.5 KB", "3.0 MB".
void ff_size(off_t size, char *out, size_t n);
// "2026-12-15 10:04" in local time; "" when t is 0 (a ROM file has no date).
void ff_date(time_t t, char *out, size_t n);

#endif
