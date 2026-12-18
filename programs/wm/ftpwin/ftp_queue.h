// ftp_queue.h: the FTP window's transfer queue (17.2c2): files waiting to go up or down, taken one
// at a time by the UI. Pure (no UI, no I/O); host-tested.
#ifndef FTP_QUEUE_H
#define FTP_QUEUE_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { FQ_UP, FQ_DOWN } fq_dir;

typedef struct {
    fq_dir dir;
    char *local, *remote;   // malloc'd paths
    int64_t size;           // bytes, -1: unknown
} fq_item;

typedef struct fq fq;

fq *fq_new(void);
void fq_free(fq *q);
// Queue a file (paths copied). 0, or -1 and errno ENOMEM.
int fq_add(fq *q, fq_dir dir, const char *local, const char *remote, int64_t size);
// The next item, which the caller owns (fq_item_free). false when none is waiting.
bool fq_take(fq *q, fq_item *out);
void fq_item_free(fq_item *it);
// Items waiting now.
int fq_pending(const fq *q);
// Counts of the current batch (from the first add after the queue was empty and reset): items
// added, items taken so far (the one running is the last taken), bytes of the known sizes.
int fq_added(const fq *q);
int fq_taken(const fq *q);
int64_t fq_bytes(const fq *q);
// Drop what is waiting. The batch counts stay until fq_reset.
void fq_clear(fq *q);
// Start a new batch: counts to zero (only with nothing waiting).
void fq_reset(fq *q);

#endif
