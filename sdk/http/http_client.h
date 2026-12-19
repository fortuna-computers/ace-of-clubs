// Blocking HTTP client, SDK HTTP library (moved out of fetch, 8.5/8.11): lookup, connect,
// TLS for https, one request and its redirects, with no printing. Everything the caller wants
// to see comes through the callbacks; failures come back as an errno plus a message.
// Runs on the calling thread (a program can run it on a worker thread and cancel it through
// cancel_fd). The request/response format itself is in http.h, URLs in url.h.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#include "http.h"
#include "http_cookie.h"
#include "http_pool.h"

typedef struct {
    const char *method;                         // "GET", "POST", "HEAD"...
    const char *url;                            // as url_parse reads it
    const char *body;                           // NULL: no body; "" sends Content-Length: 0
    size_t body_len;
    const char *content_type;                   // NULL: none
    const char *const *headers;                 // "Name: value", as fetch -H (see http_request_build)
    int nheaders;
    int max_redirects;                          // 0: a redirect is a final response
    bool insecure;                              // https without the certificate check (fetch -k)
    const char *cacert;                         // PEM file replacing the built-in CAs; NULL: built-in
    int cancel_fd;                              // readable: give up (ECANCELED); -1: none
    http_pool *pool;                            // NULL: a new connection per request, Connection: close.
                                                // Else idle connections are reused and kept (http_pool.h)
    bool gzip;                                  // send Accept-Encoding: gzip, deflate (unless "headers" has
                                                // one); a gzip or deflate body is inflated before on_body
                                                // (r->inflated). Costs ~40 KB of heap while inflating.
                                                // Off: bodies pass as the server sent them.
    http_jar *jar;                              // NULL: no cookies. Each hop sends its Cookie header
                                                // (unless "headers" has one) and every hop's Set-Cookie
                                                // is stored, also on redirects

    // Callbacks; each may be NULL. user is passed to all of them.
    // A status or header line of any response, without its line end (r->status is set).
    void (*on_line)(void *user, const http_resp_t *r, const char *line, size_t len);
    // The headers of a response are complete. redirecting: the client will follow it (the
    // return value is then ignored, except -1); final_url is the URL that was requested.
    // For a final response: 0 reads the body, 1 finishes without it (http_run returns 0),
    // -1 aborts (http_run returns -1, errno ECANCELED, err empty).
    int (*on_headers)(void *user, const http_resp_t *r, const char *final_url, bool redirecting);
    // Body bytes of the final response, in chunks. 0, or -1 to abort (as above).
    int (*on_body)(void *user, const char *buf, size_t n);
    // What a verbose client prints: prefix "> " (request lines, "" is the blank line),
    // "< " (response lines) or "* " (notes: connected, TLS, redirects); text has no line end.
    // The client does the work of tracing only when this is set.
    void (*on_trace)(void *user, const char *prefix, const char *text, size_t len);
    void *user;
} http_req;

// Runs the request and follows up to max_redirects redirects (the rules are fetch -L's:
// 301/302/303 turn the request into a GET without a body, 307/308 keep it, headers that
// name the origin are dropped across hosts, https -> http is refused). 0 when a final
// response arrived (whatever its status), else -1 with errno and err filled with a
// message that names what failed and the host (it has no "fetch: " prefix, no newline):
//   EHOSTUNREACH the lookup failed; ECONNREFUSED, ETIMEDOUT, ... the connect's errno
//   EPROTO       TLS failed, or the response was bad (also a gzip body that is corrupt or cut short)
//   ECONNRESET   the connection closed before the body was complete
//   ELOOP        more redirects than max_redirects
//   EPERM        a redirect from https to http, refused
//   EINVAL       a bad URL (also a redirect's)
//   ECANCELED    cancel_fd became readable (err "cancelled"), or a callback aborted (err "")
//   other        the errno of send or recv
int http_run(const http_req *rq, char *err, size_t err_size);
