// gemini: one fetch on a thread of its own, so the window keeps repainting and Stop works
// during a slow fetch. No UI calls: the worker talks to the UI through a pipe the program
// watches (ui_watch_fd).
#pragma once
#include <stddef.h>

#include "gemini_known.h"
#include "gemini_net.h"

typedef enum { GJ_PROGRESS, GJ_DONE, GJ_FAILED, GJ_CANCELLED, GJ_UNTRUSTED } gj_kind;
typedef struct {
    gj_kind kind;
    size_t total;   // bytes of body received so far
} gj_msg;           // what the pipe carries

typedef struct gemini_job gemini_job;

// Start fetching u on a new thread (16 KB stack, joinable). The job keeps a private copy of
// known (may be NULL: every certificate counts as new) and checks the server's certificate
// against it: a changed one (GK_CHANGED) stops the fetch with GJ_UNTRUSTED, the others go on.
// *msg_fd gets the pipe's read end: watch it, read whole gj_msg records. A GJ_PROGRESS comes
// at most every 16 KB; the last message is GJ_DONE, GJ_FAILED, GJ_CANCELLED or GJ_UNTRUSTED.
// NULL and errno.
gemini_job *gemini_job_start(const gemini_url_t *u, const gemini_known_list *known, int *msg_fd);

// As gemini_job_start, but the body goes to path (created, truncated; removed again unless
// GJ_DONE); no size cap. GJ_PROGRESS and GJ_DONE carry the bytes written. gemini_job_finish
// then gives no data. NULL and errno (ENAMETOOLONG: path over 255 bytes; or open's error).
gemini_job *gemini_job_start_file(const gemini_url_t *u, const gemini_known_list *known, const char *path,
                                  int *msg_fd);

// Ask the fetch to stop (writes one byte to the cancel pipe); its last message follows,
// GJ_CANCELLED or, if it was already over, the real end.
void gemini_job_cancel(gemini_job *j);

// After the last message: join the thread, close the pipes, free j. Any out pointer may be NULL.
//   data/len/truncated: the body in memory mode (malloc'd, caller frees; NULL when empty),
//     cut at GEMINI_BODY_MAX when *truncated;
//   resp: the header (status 0 and meta empty when none came) and the TLS facts;
//   verdict: gemini_known_check's answer (a gk_verdict) when the handshake was done, else -1;
//     hostport is "host:port" for it (size at least 270), empty when verdict is -1;
//   err: gemini_fetch's message ("HOST: reason") on GJ_FAILED.
void gemini_job_finish(gemini_job *j, char **data, size_t *len, int *truncated, gemini_resp_t *resp,
                       int *verdict, char *hostport, char *err, size_t err_size);
