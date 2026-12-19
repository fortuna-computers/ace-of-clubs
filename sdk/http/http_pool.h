// Keep-alive connection pool for the HTTP client (17.5a): idle connections kept by scheme,
// host and port, reused by the next request there (one TLS handshake per host, not per
// request). Set http_req.pool to use one; see http_client.h. Host-tested.
#pragma once
#include <stdbool.h>

typedef struct http_pool http_pool;

// A cache of idle connections, safe to share between threads (one mutex).
// max_idle: idle connections kept (the oldest is closed past it); idle_secs: older ones are
// closed when the pool is next used. NULL with errno ENOMEM or EINVAL (max_idle < 1 or
// idle_secs < 1).
http_pool *http_pool_new(int max_idle, int idle_secs);

// Closes every idle connection and frees the pool. NULL is a no-op. No request may be using it.
void http_pool_free(http_pool *p);

// Idle connections now (for tests and the browser's status).
int http_pool_idle(http_pool *p);

// Used by http_client.c. A connection is the caller's alone between take and give.
// take: an idle fd for the origin, or -1 (stale entries are closed on the way). insecure is
// part of the key: a connection made without the certificate check is never handed to a
// request that wants the check. give: stores fd (closing the oldest past max_idle).
int http_pool_take(http_pool *p, const char *scheme, const char *host, int port, bool insecure);
void http_pool_give(http_pool *p, const char *scheme, const char *host, int port, bool insecure, int fd);
