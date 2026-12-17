# HTTP library (`sdk/http/`)

URLs and HTTP/1.1 as an SDK library: parsing and resolving URLs, building a request and
parsing a response as the bytes arrive. It does no I/O (no sockets, no files), so it is
the part of a client that is easy to test; [`fetch`](../user/apps/shell/fetch.md) is built
on it. Its sources are compiled into each program that uses them (a static part of your
program, not the kernel's ABI, no stability promise beyond the SDK's).

## Using it

Add `ACE_HTTP` to the program's sources: `SOURCES ${ACE_HTTP}` in CMake, `$(ACE_HTTP)` as
a prerequisite in make, as for [WAV](wav.md). It holds `url.c`, `http.c` and the
[network helpers](util.md) the client needs to connect. The header path (`-I sdk/http`)
is already in the SDK's flags.

```c
#include <url.h>
#include <http.h>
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
