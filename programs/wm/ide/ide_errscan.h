// ide_errscan.h -- find "file.lua:N:" or "file.tl:N:" (maybe "file.tl:N:C:", as tl writes)
// in a run's output, fed in chunks.
#ifndef IDE_ERRSCAN_H
#define IDE_ERRSCAN_H
#include <stddef.h>

typedef struct ide_errscan ide_errscan;
ide_errscan *ide_errscan_new(void);                 // NULL ENOMEM
void ide_errscan_free(ide_errscan *s);
void ide_errscan_reset(ide_errscan *s);             // for a new run
void ide_errscan_feed(ide_errscan *s, const void *bytes, size_t n);
// The location found so far: 1 and path (as written; valid until the next feed or reset)
// + line + col (1-based, -1 when the location has none), 0 none. A line counts once its
// newline has arrived. The first location found stays, unless a later line starting with
// "lua: " has one: that one wins and stays.
int ide_errscan_result(const ide_errscan *s, const char **path, int *line, int *col);

// The location under or nearest left of byte offset col in one line of text (a line may
// hold two: a traceback's "file:L:" after the message's): 1 with path (at most path_max
// bytes, NUL included), line and colno (-1: none), 0 when there is none. No ANSI codes.
int ide_errscan_line(const char *line, size_t len, int col, char *path, size_t path_max,
                     int *lineno, int *colno);

#endif
