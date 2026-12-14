// ide_errscan.h -- find "file.lua:N:" in a run's output, fed in chunks.
#ifndef IDE_ERRSCAN_H
#define IDE_ERRSCAN_H
#include <stddef.h>

typedef struct ide_errscan ide_errscan;
ide_errscan *ide_errscan_new(void);                 // NULL ENOMEM
void ide_errscan_free(ide_errscan *s);
void ide_errscan_reset(ide_errscan *s);             // for a new run
void ide_errscan_feed(ide_errscan *s, const void *bytes, size_t n);
// The location found so far: 1 and path (as written; valid until the next feed or reset)
// + line, 0 none. A line counts once its newline has arrived.
int ide_errscan_result(const ide_errscan *s, const char **path, int *line);

#endif
