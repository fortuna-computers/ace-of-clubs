# HTTP library (`sdk/http/`)

URLs and HTTP/1.1 as an SDK library: parsing and resolving URLs, building a request and
parsing a response as the bytes arrive (`url.h`, `http.h`: no I/O, so easy to test), and a
blocking client that runs a request with its redirects (`http_client.h`).
[`fetch`](../user/apps/shell/fetch.md) is built on it. Its sources are compiled into each program that uses them (a static part of your
program, not the kernel's ABI, no stability promise beyond the SDK's).

## Using it

Add `ACE_HTTP` to the program's sources: `SOURCES ${ACE_HTTP}` in CMake, `$(ACE_HTTP)` as
a prerequisite in make, as for [WAV](wav.md). It holds `url.c`, `http.c`, `http_client.c`, `http_pool.c`, `http_cookie.c`, `http_fetch.c`, zlib (for `gzip`) and the
[network helpers](util.md) the client needs to connect. The header path (`-I sdk/http`)
is already in the SDK's flags.

```c
#include <url.h>
#include <http.h>
#include <http_client.h>
```

## `<url.h>`

```c
typedef struct {
    char scheme[16];             // lower case, "http" or "https"
    char host[URL_HOST_MAX];     // brackets of an IPv6 literal stripped
    int port;                    // 1..65535
    char target[URL_TARGET_MAX]; // path and query as given, "/" if empty; no fragment
} url_t;

int url_parse(const char *text, url_t *u);
int url_default_port(const url_t *u);
int url_resolve(const url_t *base, const char *location, url_t *out);
int url_filename(const url_t *u, char *out, size_t size);
int url_host_header(const url_t *u, char *out, size_t size);
int url_format(const url_t *u, char *out, size_t size);
```

- `URL_HOST_MAX` is 256 and `URL_TARGET_MAX` 1024.
- `url_parse` reads `[http[s]://]host[:port][/path][?query][#fragment]`; the port
  defaults to the scheme's (80, 443). It returns `URL_OK`, or `URL_BAD` (empty host, bad
  port or brackets, control characters, too long), `URL_SCHEME` (any other scheme;
  `u->scheme` is set) or `URL_CREDS` (`user:pass@host`).
- `url_resolve` resolves a redirect's `Location` against `base` (RFC 3986 section 5.2).
- `url_filename` gives the last path segment, query dropped; -1 when there is none
  (`""`, `.` and `..` count as none) or it does not fit.
- `url_host_header` writes `host` or `host:port` for the `Host` header (brackets for
  IPv6, port omitted when it is the scheme's default).
- `url_format` writes the whole URL as text, for messages.
- The last three return 0, or -1 if the result does not fit.

## `<http.h>`

```c
int http_request_build(char *out, size_t size, const char *method, const url_t *u,
                       long long body_len, const char *content_type,
                       const char *const *headers, int nheaders);

void http_resp_init(http_resp_t *r, const http_cb_t *cb, void *ctx, int is_head);
int  http_resp_feed(http_resp_t *r, const char *buf, size_t n);
int  http_resp_eof(http_resp_t *r);
```

- `http_request_build` writes the request head (ending with the blank line) and returns
  its length, or -1 if it does not fit. `body_len` is -1 for no body, else a
  `Content-Length` is sent. `content_type` is sent when not NULL. Each of `headers` is a
  `"Name: value"` string: one whose name matches a default header replaces it, and one
  with an empty value (`"Name:"`) removes it.
- The response parser is fed bytes in any split. `http_resp_init` takes the callbacks
  (`http_cb_t`), a context pointer and `is_head` (the request was HEAD: the response has
  no body). `http_resp_feed` returns `HTTP_MORE`, `HTTP_DONE` (bytes after the end are
  ignored) or `HTTP_ERROR`. `http_resp_eof` tells it the connection closed: `HTTP_DONE`
  for a close-delimited body, else `HTTP_ERROR`.
- Callbacks: `line` (each status or header line without its line end; `r->status < 200`
  tells an interim response), `headers_done` (the final headers are complete: return 0 to
  read the body, 1 to stop without it, -1 to abort) and `body` (return 0, or -1 to abort).
- `http_resp_t` fields to read: `status`, `reason`, `content_length` (-1 when unknown),
  `chunked`, `location` (`""` when absent), `body_bytes`, and on `HTTP_ERROR` `error`
  (`HTTP_E_BAD`, `HTTP_E_TRUNCATED`, `HTTP_E_ABORTED`) with `error_msg`. Chunked bodies
  are decoded before `body` sees them.
- Limits: a line is at most `HTTP_LINE_MAX` (8192) bytes, a response has at most
  `HTTP_HEADERS_MAX` (100) headers, `Location` is kept up to `HTTP_LOCATION_MAX` (1024).

## `<http_client.h>`

A blocking client: lookup, connect (10 s limit), TLS for `https` (<ace/tls.h>), one request
and its redirects, with no printing. It runs on the calling thread; another thread stops it
by writing to `cancel_fd`.

```c
typedef struct {
    const char *method, *url;          // "GET", "POST", "HEAD"...; as url_parse reads it
    const char *body; size_t body_len; // NULL: no body; "" sends Content-Length: 0
    const char *content_type;          // NULL: none
    const char *const *headers; int nheaders;   // "Name: value", as for http_request_build
    int max_redirects;                 // 0: a redirect is a final response
    bool insecure;                     // https without the certificate check
    const char *cacert;                // PEM file replacing the built-in CAs; NULL: built-in
    int cancel_fd;                     // readable: give up; -1: none
    http_pool *pool;                   // NULL: a new connection per request; else keep-alive
    bool gzip;                         // ask for gzip/deflate and inflate the body
    http_jar *jar;                     // the cookie jar (`<http_cookie.h>`); NULL: no cookies
    void (*on_line)(void *user, const http_resp_t *r, const char *line, size_t len);
    int  (*on_headers)(void *user, const http_resp_t *r, const char *final_url, bool redirecting);
    int  (*on_body)(void *user, const char *buf, size_t n);
    void (*on_trace)(void *user, const char *prefix, const char *text, size_t len);
    void *user;
} http_req;

int http_run(const http_req *rq, char *err, size_t err_size);
```

- `http_run` returns 0 when a final response arrived, whatever its status (a 404 is a
  response, not an error), else -1 with `errno` and `err` set. `err` is one line that names
  what failed and the host (`"connect to example.com port 80 failed: Connection refused"`),
  with no prefix and no newline.
- Errors: `EHOSTUNREACH` (lookup), the connect's own errno (`ECONNREFUSED`, `ETIMEDOUT`),
  `EPROTO` (TLS failed, or a bad response), `ECONNRESET` (the connection closed before the
  body was complete), `ELOOP` (more redirects than `max_redirects`), `EPERM` (a redirect from
  https to http, refused), `EINVAL` (a bad URL, also a redirect's), `ECANCELED`, or the errno
  of `send`/`recv`.
- `ECANCELED` means `cancel_fd` became readable (`err` is `"cancelled"`; the byte stays
  unread, so the caller drains it) or a callback returned -1 (`err` is empty: the callback
  knows why). The lookup (`getaddrinfo`) and the TLS handshake cannot be interrupted.
- Redirects (when `max_redirects` > 0) follow `fetch -L`: 301, 302 and 303 turn the request
  into a GET without a body (HEAD stays HEAD), 307 and 308 keep method and body; a headers
  entry that names the origin (`Authorization`, `Cookie`, `Host`, `Proxy-Authorization`) is
  dropped when the next URL has another scheme, host or port. A redirect needs a `Location`.
- Callbacks, all optional. `on_line`: each status or header line of every response.
  `on_headers`: called when the headers of each response are complete; `redirecting` says the
  client will follow it (the result then only matters if it is -1), and `final_url` is the
  URL of this hop as text. For a final response return 0 to read the body, 1 to finish without
  it, -1 to abort. `on_body`: the final response's body in chunks, 0 or -1.
- `on_trace` (set it only for a verbose client): `"> "` request lines (`""` is the blank
  line), `"< "` response lines, `"* "` notes (connected, TLS version and certificate,
  "Following redirect to"). Text has no line end.
- The client allocates its state (about 9 KB) on the heap, so a 16 KB stack is enough.

### Compression and cookies

- **`gzip`**: the request carries `Accept-Encoding: gzip, deflate` (unless `headers` has an
  `Accept-Encoding` of its own). If the final response says `Content-Encoding: gzip`, `x-gzip` or
  `deflate`, the client inflates the body (zlib's `inflateInit2` with header auto-detection, so
  gzip and zlib-wrapped deflate both work) and `on_body` gets the original bytes, in pieces of at
  most 4 KB. `r->inflated` (in `on_headers` and after) says so; `content_length` stays the
  bytes on the wire. A stream that is corrupt, or that the body's end cuts short, fails with
  `EPROTO` ("bad compressed data from HOST"); the connection is then not kept. Other encodings
  (`br`) and every response when `gzip` is off pass through untouched, with `inflated` false.
  A redirect's body is never inflated. Cost: zlib's state, about 40 KB of heap while a body inflates, and ~25 KB
  of code in the program (`fetch` included). Raw deflate without the zlib header (an old IIS bug) is
  not handled.
- **`jar`**: each hop sends a `Cookie` header (unless `headers` has its own) and every hop's
  `Set-Cookie` is stored, also on redirects. A `Set-Cookie` over 4 KB is ignored.

### Keep-alive: `<http_pool.h>`

With `pool` set, the client reuses connections instead of opening one per request (a page with
ten images from one host pays one TLS handshake, not eleven). Unset, every request opens its own
connection and sends `Connection: close`, as before.

```c
http_pool *http_pool_new(int max_idle, int idle_secs);  // NULL: ENOMEM, or EINVAL for a value < 1
void       http_pool_free(http_pool *p);                // closes the idle connections; NULL is fine
int        http_pool_idle(http_pool *p);                // idle connections now
```

- The pool keeps up to `max_idle` idle connections, by scheme, host and port (the oldest is
  closed to make room) and closes those idle for `idle_secs` when it is next used. One mutex
  makes it safe to share between threads; a connection belongs to one request at a time.
  Free the pool only when no request is using it. The system has 8 TLS sessions, so keep
  `max_idle` small (the browser uses 2).
- A request through a pool sends `Connection: keep-alive`. A header of your own named
  `Connection` turns keep-alive off for that request.
- A connection goes back to the pool only when the response was `HTTP/1.1` without
  `Connection: close`, its end was known (`Content-Length` or chunked, not "until close"),
  the body was read to the end (not stopped by `on_headers` returning 1, not aborted or
  cancelled) and the server sent nothing after it. Anything else closes it. A redirect's
  body is read and dropped so the next hop (often the same host) reuses the connection.
- A connection made with `insecure` is never handed to a request that wants the certificate
  check, and the reverse.
- If a reused connection turns out closed by the server before any byte of the response (send
  fails, or the read ends or resets), a `GET` or `HEAD` is sent again once on a new connection
  (`on_trace` shows "retrying"). Other methods fail with the `send`/`recv` error: a POST is
  never sent twice.
- `on_trace` notes: `* reusing connection to HOST`, `* connection kept`.

## `<http_fetch.h>`

Parallel GETs into memory on worker threads, for a GUI program that wants several small
documents (a JSON answer, then images) and a Stop button. Each request is `http_run` with GET,
up to 5 redirects, `gzip`, the fetcher's pool and `User-Agent`, and no cookie jar. The fetcher
belongs to one thread (the UI thread); only its workers run elsewhere.

```c
http_fetcher *http_fetcher_new(http_pool *pool, int parallel, size_t max_bytes,
                               const char *user_agent, int *msg_fd);
int  http_fetch_add(http_fetcher *f, const char *url, int tag);
int  http_fetch_next(http_fetcher *f, http_fetch_result *r);
void http_fetch_clear(http_fetcher *f);
void http_fetcher_free(http_fetcher *f);
```

```c
typedef struct {
    int tag;         // as given to http_fetch_add
    int status;      // the final HTTP status; 0 when the request failed
    char *body;      // malloc'd, NUL-terminated (not counted in len); you free it; NULL if empty
    size_t len;
    int truncated;   // the body was cut at max_bytes
    char err[96];    // "" on success, else the client's message ("HOST: reason")
} http_fetch_result;
```

- `http_fetcher_new`: `parallel` (1 to 4) requests run at once, the rest wait in a FIFO queue;
  `max_bytes` caps each body after inflating (a longer body is cut: `truncated` is 1 and the
  request still counts as done); `user_agent` is copied (NULL sends none); `pool` may be NULL.
  `*msg_fd` is a pipe's read end, already non-blocking: watch it for `POLLIN`
  (`ui_watch_fd`). Failure: NULL with `errno` (`EINVAL` for `parallel` outside 1-4 or
  `max_bytes` 0).
- `http_fetch_add` copies `url` and starts a thread (32 KB stack) when fewer than `parallel`
  run. `-1` with `EINVAL` or `ENOMEM`.
- `http_fetch_next`: when `msg_fd` is readable, call it until it returns 0. Each call that
  returns 1 hands over one finished request and starts the next waiting one. Any HTTP status
  is a result (a 404 has `status` 404 and `err` empty); a failure (lookup, connect, TLS,
  reset) has `status` 0, no body and `err` naming the host.
- `http_fetch_clear` drops the queue and cancels the running requests: no result comes for any
  of them, including those finished and not yet taken. The fetcher is reusable at once.
- `http_fetcher_free` clears, joins every thread, closes the pipe and frees. A host lookup
  cannot be cancelled, so it can wait for one.

## `<http_cookie.h>`

A cookie jar (RFC 6265, simplified), with no I/O: the caller passes the time.

```c
http_jar *http_jar_new(void);
void http_jar_free(http_jar *jar);
int http_jar_count(const http_jar *jar);
int http_jar_set(http_jar *jar, const char *url, const char *set_cookie, time_t now);
int http_jar_header(http_jar *jar, const char *url, time_t now, char *out, size_t size);
int http_jar_save(const http_jar *jar, const char *path, time_t now);
int http_jar_load(http_jar *jar, const char *path);
```

- `http_jar_set` stores the value of a `Set-Cookie` header received for `url`. `Domain`, `Path`,
  `Max-Age`, `Expires` (HTTP date, also the old `15-Jan-27` form), `Secure` and `HttpOnly` are
  kept; `Max-Age` wins over `Expires`; with no `Domain` the cookie is host-only; with no
  `Path` it gets the directory of the URL's path. A cookie that is already expired
  (`Max-Age` <= 0, `Expires` in the past or unreadable) deletes the stored one of the same
  name, domain and path. A cookie with the same name, domain and path replaces the old one.
  Returns 0, or -1 with `errno` `EINVAL` (no `name=value`, a bad URL, a `Domain` that does
  not match the host, or that has no dot inside: there is no public-suffix list) or `ENOMEM`.
- `http_jar_header` writes the `Cookie` header's value (`a=1; b=2`): the cookies whose domain
  and path match (a path matches at a `/` boundary), `Secure` ones only for `https`, longer
  paths first, then older first. Returns its length, 0 for none (`out` is `""`), or -1 when
  it does not fit.
- The jar holds at most `HTTP_JAR_MAX` (300) cookies; a new one drops the oldest.
- `http_jar_save`/`http_jar_load` use curl's `cookies.txt` (Netscape) format, one tab-separated
  line per cookie, `#HttpOnly_` before the domain for `HttpOnly`. Session cookies and expired
  ones are not saved. Both return the number of cookies, or -1 with `errno`. A save writes
  `path.tmp` and renames it.
- Not done: `SameSite`, per-domain limits.
