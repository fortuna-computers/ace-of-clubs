// httpd's request head parser and Basic auth check (task 8.6b2), without I/O. Host-tested.
// The caller feeds the bytes it receives until DONE or an error status; the fields
// below are then filled in (pointers into the request's own buffer).
#pragma once
#include <stddef.h>

#include "httpd_path.h"

#define HTTPD_HEAD_MAX 4096   // request line and headers; longer: 431

typedef enum {
    HTTPD_GET,
    HTTPD_HEAD,
    HTTPD_PUT,
    HTTPD_DELETE,
    HTTPD_MKCOL,
    HTTPD_MOVE,
    HTTPD_OTHER,
} httpd_method_t;

#define HTTPD_REQ_MORE 0   // the head is not complete yet
#define HTTPD_REQ_DONE 1   // complete; *used bytes of this feed were the head's, the rest is body
// Any other result is the error status to answer with: 400, 431 or 505.

typedef struct {
    // Results (valid after DONE; method_name and error also after an error).
    httpd_method_t method;
    char method_name[16];         // as sent, cut to fit
    char path[HTTPD_PATH_MAX];    // decoded and checked; the query dropped
    long content_length;          // -1 if absent
    int chunked;                  // Transfer-Encoding: chunked
    int expect_continue;          // Expect: 100-continue
    const char *authorization;    // header values, or NULL
    const char *destination;
    const char *error;            // after an error: what was wrong
    // State.
    char head[HTTPD_HEAD_MAX + 1];
    size_t len;
    size_t line_start;
} httpd_req_t;

void httpd_req_init(httpd_req_t *r);
int httpd_req_feed(httpd_req_t *r, const char *bytes, size_t n, size_t *used);

// authorization: the header's value. 1 if it is "Basic " + base64 of "user:password"
// with the right password (any user name), else 0.
int httpd_basic_ok(const char *authorization, const char *password);
