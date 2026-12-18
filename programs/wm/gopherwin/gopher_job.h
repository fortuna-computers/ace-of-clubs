// gopherwin: one fetch on a thread of its own, so the window keeps repainting
// and Stop works during a slow fetch. No UI calls: the worker talks to the UI
// through a pipe the program watches (ui_watch_fd).
#pragma once
#include <stddef.h>

#include "gopher_url.h"

typedef enum { GJ_PROGRESS, GJ_DONE, GJ_FAILED, GJ_CANCELLED } gj_kind;
typedef struct {
    gj_kind kind;
    size_t total;   // bytes received so far
} gj_msg;           // what the pipe carries

typedef struct gopher_job gopher_job;

// Start fetching u on a new thread (16 KB stack, joinable). *msg_fd gets the
// pipe's read end: watch it, read whole gj_msg records. A GJ_PROGRESS comes at
// most every 16 KB; the last message is GJ_DONE, GJ_FAILED or GJ_CANCELLED.
// NULL and errno.
gopher_job *gopher_job_start(const gopher_url_t *u, int *msg_fd);

// As gopher_job_start, but the answer goes to path (created, truncated; removed
// again on GJ_FAILED or GJ_CANCELLED); no size cap. GJ_PROGRESS and GJ_DONE
// carry the bytes written. gopher_job_finish then gives no data. NULL and errno
// (ENAMETOOLONG: path over 255 bytes; or open's error).
gopher_job *gopher_job_start_file(const gopher_url_t *u, const char *path, int *msg_fd);

// Ask the fetch to stop (writes one byte to the cancel pipe); its last
// message follows, GJ_CANCELLED or, if it was already over, the real end.
void gopher_job_cancel(gopher_job *j);

// After GJ_DONE / GJ_FAILED / GJ_CANCELLED: join the thread, close the pipes,
// free j. On GJ_DONE *data/*len (malloc'd, caller frees; NULL for an empty
// answer) and *truncated (cut at GOPHER_ITEM_MAX); on GJ_FAILED err gets
// gopher_fetch's message ("HOST: reason"). Any out pointer may be NULL.
void gopher_job_finish(gopher_job *j, char **data, size_t *len, int *truncated, char *err, size_t err_size);
