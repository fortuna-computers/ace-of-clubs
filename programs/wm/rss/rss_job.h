// rss_job: one feed fetch on a thread of its own (17.14b), so the window keeps repainting and
// Stop works during a slow fetch. As gopher_job: no UI calls, the worker talks to the UI
// through a pipe the program watches (ui_watch_fd). The bytes go straight into the feed parser.
#pragma once
#include <stddef.h>

#include "rss.h"

typedef enum { RJ_PROGRESS, RJ_DONE, RJ_FAILED, RJ_CANCELLED } rj_kind;
typedef struct {
    rj_kind kind;
    size_t total;   // body bytes received so far
} rj_msg;           // what the pipe carries

typedef struct rss_job rss_job;

// Start fetching url on a new thread (16 KB stack, joinable). *msg_fd gets the pipe's read
// end: watch it, read whole rj_msg records. An RJ_PROGRESS comes at most every 16 KB; the last
// message is RJ_DONE, RJ_FAILED or RJ_CANCELLED. NULL and errno.
rss_job *rss_job_start(const char *url, int *msg_fd);

// Ask the fetch to stop; its last message follows (RJ_CANCELLED, or the real end if it was
// already over).
void rss_job_cancel(rss_job *j);

// After the last message: join the thread, close the pipes, free j. On RJ_DONE *doc is the
// parsed feed (the caller frees it with rss_free); otherwise *doc is NULL and err holds the
// reason ("HTTP 404", "not a feed (root <html>)", http_run's message, "cancelled"). Any out
// pointer may be NULL.
void rss_job_finish(rss_job *j, rss_doc **doc, char *err, size_t err_size);

// Raw mode (17.14e, for the pictures of an item): the body into memory instead of the feed
// parser. As rss_job_start, with max_bytes as the cap (past it the job fails with "over 1 MB",
// the text made from max_bytes). The messages are the same; RJ_DONE means the body is complete.
rss_job *rss_job_start_raw(const char *url, size_t max_bytes, int *msg_fd);

// After the last message of a raw job: join, close, free j. On RJ_DONE *data is the body
// (malloc'd, NUL-terminated, *len bytes; the caller frees it), else NULL. ctype gets the
// response's Content-Type value ("" when none). err as in rss_job_finish. Any out pointer
// may be NULL.
void rss_job_finish_raw(rss_job *j, char **data, size_t *len, char *ctype, size_t ctype_size,
                        char *err, size_t err_size);
