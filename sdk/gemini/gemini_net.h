// gemini: the network side: look up, connect, TLS, request, header, body into a sink.
#pragma once
#include <ace/tls.h>
#include <stddef.h>

#include "gemini_resp.h"
#include "gemini_url.h"

#define GEMINI_BODY_MAX (1024 * 1024)   // a page kept in memory

// Called with each piece of the body. Returns 0 to go on, 1 to stop reading and count it a
// success, -1 for an error (errno set).
typedef int (*gemini_sink_t)(void *ctx, const char *data, size_t n);

// Decides on the certificate before the request is sent: 0 go on, -1 stop (the fetch
// returns GEMINI_UNTRUSTED). hostport is "host:port"; info is ace_tls_info's answer.
typedef int (*gemini_trust_t)(void *ctx, const char *hostport, const ace_tls_info_t *info);

typedef struct {
    int status;             // 10-69, or 0 when no header came
    char meta[GEMINI_META_MAX + 1];
    ace_tls_info_t tls;     // filled once the handshake is done
} gemini_resp_t;

enum { GEMINI_OK = 0, GEMINI_CANCELLED = 1, GEMINI_UNTRUSTED = 2 };

// Connect (SNI = host, ACE_TLS_NO_VERIFY: trust is the caller's), ask trust (may be NULL),
// send the URL, read the header into r, then, for status 20-29, the body into sink (may be
// NULL). With cancel_fd >= 0 a byte that arrives there cancels: it is read and dropped.
// Returns GEMINI_OK, GEMINI_CANCELLED or GEMINI_UNTRUSTED; -1 failed, with "HOST: reason"
// in err ("HOST: bad response header" for a header that is too long or malformed).
int gemini_fetch(const gemini_url_t *u, int cancel_fd, gemini_trust_t trust, void *tctx,
                 gemini_sink_t sink, void *ctx, gemini_resp_t *r, char *err, size_t err_size);

// A sink that keeps the body in memory, up to GEMINI_BODY_MAX.
typedef struct {
    char *p;
    size_t len, cap;
    int truncated;
    void (*progress)(void *ctx, size_t total);   // optional, after each piece
    void *progress_ctx;
} gemini_mem_t;

int gemini_mem_sink(void *ctx, const char *data, size_t n);
