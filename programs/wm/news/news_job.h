// news: one API request on a thread of its own, so the window keeps repainting and Stop works
// during a slow answer (17.16a). No UI calls: the worker talks to the UI through a pipe the
// program watches (ui_watch_fd). The shape of gopherwin's gopher_job, over http_run.
#pragma once
#include <stddef.h>

#define NEWS_MAX_ANSWER (1024 * 1024)   // a larger answer: NJ_FAILED "answer over 1 MB"

typedef enum { NJ_PROGRESS, NJ_DONE, NJ_FAILED, NJ_CANCELLED } nj_kind;
typedef struct {
    nj_kind kind;
    size_t total;   // body bytes received so far
} nj_msg;           // what the pipe carries

typedef struct news_job news_job;

// GET url on a new thread (16 KB stack, joinable; up to 3 redirects, User-Agent ace-news/1,
// no Accept-Encoding). *msg_fd gets the pipe's read end: watch it, read whole nj_msg records.
// A NJ_PROGRESS comes at most every 16 KB; the last message is NJ_DONE, NJ_FAILED or
// NJ_CANCELLED. NULL and errno.
news_job *news_job_start(const char *url, int *msg_fd);

// Ask the request to stop (one byte on the cancel pipe); its last message follows,
// NJ_CANCELLED or, if it was already over, the real end.
void news_job_cancel(news_job *j);

// After the last message: join the thread, close the pipes, free j. On NJ_DONE *body / *len
// (malloc'd, NUL-terminated, caller frees) and *status, the HTTP status, which a 4xx also
// has: the caller parses the API's error JSON. On NJ_FAILED err gets http_run's message
// (a message that names the host) and no body. Any out pointer may be NULL.
void news_job_finish(news_job *j, char **body, size_t *len, int *status, char *err, size_t err_size);
