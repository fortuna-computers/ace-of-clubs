// files_fmt.c: see files_fmt.h.
#include "files_fmt.h"

#include <stdio.h>

void ff_size(off_t size, char *out, size_t n)
{
    double kb = (double)size / 1024;
    if (size < 1024)
        snprintf(out, n, "%lld B", (long long)size);
    else if (kb < 1024)
        snprintf(out, n, "%.1f KB", kb);
    else
        snprintf(out, n, "%.1f MB", kb / 1024);
}

void ff_date(time_t t, char *out, size_t n)
{
    struct tm tm;
    if (t == 0 || localtime_r(&t, &tm) == NULL) {
        if (n > 0)
            out[0] = '\0';
        return;
    }
    snprintf(out, n, "%04d-%02d-%02d %02d:%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday,
             tm.tm_hour, tm.tm_min);
}
