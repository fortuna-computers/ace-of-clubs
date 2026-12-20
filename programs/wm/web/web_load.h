// web_load: one page request on its own thread (task 14.3h). The UI library is not thread-safe
// and the lookup and the TLS handshake block, so http_run runs on a C11 thread; when it ends it
// writes a byte to a pipe the UI watches (ui_watch_fd), and the UI collects the result on its
// own thread. Only the UI thread calls these functions.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#include <http_client.h>

#include "web_util.h"

#define WEB_BODY_MAX (4u * 1024 * 1024)     // a bigger page is cancelled ("page too large")

typedef struct {
    int err;                    // 0, or an errno value when nothing usable arrived
    char msg[256];              // what went wrong (err != 0)
    int status;                 // HTTP status (0 when err != 0 before the headers)
    char url[WEB_URL_MAX];      // the final URL, after redirects
    char content_type[128];     // the response's Content-Type header, "" when absent
    char *body;                 // malloc'd, NUL-terminated (body_len bytes); NULL when empty
    size_t body_len;
    bool download;              // the type is not one web shows: no body was read (see web_req.save_path)
    bool saved;                 // the body went to save_path (body_len is its size)
    bool inflated;              // the server compressed the body (gzip): body_len is the inflated size
    size_t wire_bytes;          // body bytes on the wire (= body_len unless inflated)
    // Where the time went, in ms: lookup+connect, TLS handshake, waiting for the first byte of
    // the headers, receiving the rest. A reused connection has connect = tls = 0.
    int ms_connect, ms_tls, ms_first, ms_body;
} web_result;

// What the job is waiting for (web_job_stage); only ever moves forward within one hop.
typedef enum { WEB_ST_CONNECT, WEB_ST_TLS, WEB_ST_WAIT, WEB_ST_BODY, WEB_ST_DONE } web_stage;

typedef struct {
    const char *url;
    const char *body;           // NULL: a GET; else a POST of body_len bytes, urlencoded form data
    size_t body_len;
    http_pool *pool;            // NULL: a connection per request; else kept-alive connections (owned by the caller, outlives the job)
    http_jar *jar;              // NULL: no cookies. Only the job's thread touches it while it runs
    size_t max_body;            // 0: WEB_BODY_MAX. A bigger body (after inflating) fails the job (EFBIG)
    bool any_type;              // load whatever the type is (pictures): no stop at result.download
    const char *save_path;      // NULL: load to memory, and stop at a type web can't show
                                // (result.download). Else the body is written to this file, with
                                // no size cap; a stop or a failure removes it
} web_req;

typedef struct web_job web_job;

// Starts the request. NULL and errno on failure (EMFILE, ENOMEM, EAGAIN, or open's for save_path).
web_job *web_job_start(const web_req *rq);
// Readable when the job has ended.
int web_job_fd(const web_job *j);
// Body bytes received so far (also while saving) (for the status line).
size_t web_job_bytes(const web_job *j);
// The stage the job is in (for the status line); readable from the UI thread while it runs.
web_stage web_job_stage(const web_job *j);
// After web_job_fd is readable: joins the thread, hands over the result (free its body with
// web_result_free) and frees the job.
void web_job_finish(web_job *j, web_result *res);
// Stop: cancels the request, joins the thread and frees the job; the result is dropped.
void web_job_cancel(web_job *j);
void web_result_free(web_result *res);
