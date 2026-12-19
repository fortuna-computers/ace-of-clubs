// HTTP/1.1, SDK HTTP library (moved out of fetch, 8.5): building a request and parsing a response,
// with no sockets and no files. The parser is fed bytes as they arrive (any
// split) and reports through callbacks. Host-tested.
#pragma once
#include <stdbool.h>
#include <stddef.h>

#include "url.h"

// --- request

// Writes the request (head only, ending with the blank line) to out.
// method: as given. body_len: -1 for no body, else a Content-Length is sent.
// content_type: sent when not NULL. headers: "Name: value" strings from -H;
// one whose name matches a default replaces it, and one with an empty value
// ("Name:") removes it. Returns the length, or -1 if it does not fit.
int http_request_build(char *out, size_t size, const char *method, const url_t *u,
                       long long body_len, const char *content_type,
                       const char *const *headers, int nheaders);

// --- response

#define HTTP_LINE_MAX    8192
#define HTTP_HEADERS_MAX 100
#define HTTP_REASON_MAX  64
#define HTTP_LOCATION_MAX 1024

typedef struct http_resp http_resp_t;

typedef struct {
    // A status or header line, without its line end. r->status is already set,
    // so r->status < 200 tells an interim (1xx) response.
    void (*line)(void *ctx, const http_resp_t *r, const char *line, size_t len);
    // The final response's headers are complete. Returns 0 to read the body,
    // 1 to stop without it (the parser is then done), -1 to abort.
    int (*headers_done)(void *ctx, const http_resp_t *r);
    // Body bytes. Returns 0, or -1 to abort.
    int (*body)(void *ctx, const char *buf, size_t n);
} http_cb_t;

enum { HTTP_MORE = 0, HTTP_DONE = 1, HTTP_ERROR = -1 };

enum {
    HTTP_E_NONE = 0,
    HTTP_E_BAD,         // not HTTP, or a malformed response
    HTTP_E_TRUNCATED,   // the connection closed too early (r->error_msg says where)
    HTTP_E_ABORTED,     // a callback returned -1
};

struct http_resp {
    // Set as the response arrives.
    int status;
    char reason[HTTP_REASON_MAX];
    long long content_length;   // -1 when unknown (chunked or until close)
    int chunked;
    char location[HTTP_LOCATION_MAX];   // "" when absent
    long long body_bytes;       // body bytes delivered so far (on the wire)
    bool inflated;              // http_client: the body on_body sees was inflated (gzip, deflate)
    size_t extra;               // bytes of the last feed after the response's end (ignored)
    int error;                  // HTTP_E_*
    char error_msg[96];         // what went wrong, for HTTP_E_BAD and HTTP_E_TRUNCATED

    // Private.
    http_cb_t cb;
    void *ctx;
    int is_head;
    int state;
    int nheaders;
    int saw_length;
    long long remaining;        // of the Content-Length body or the current chunk
    size_t line_len;
    char line[HTTP_LINE_MAX + 1];
};

// is_head: the request was HEAD (the response never has a body).
void http_resp_init(http_resp_t *r, const http_cb_t *cb, void *ctx, int is_head);

// Feeds n bytes. Returns HTTP_MORE, HTTP_DONE (extra bytes after the end are
// ignored, counted in r->extra) or HTTP_ERROR.
int http_resp_feed(http_resp_t *r, const char *buf, size_t n);

// The connection closed. HTTP_DONE for a close-delimited body, else HTTP_ERROR
// (or HTTP_DONE if the response had already ended).
int http_resp_eof(http_resp_t *r);
