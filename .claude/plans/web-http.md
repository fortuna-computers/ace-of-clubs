# Plan: `sdk/http` keep-alive, gzip and cookies (17.5a, 17.5b)

Goal: the three optional `http_req` fields the browser needs to load faster and keep cookies.
Decisions: http.md "Keep-alive, gzip and cookies (17.5)"; the browser's reasons in web.md
"Web browser (17.5)". Unset, every new field leaves `http_run` exactly as today, so `fetch`, its
page and `test/board/fetch.t` do not change.

Starting point: `sdk/http/http_client.c` (431 lines). One request hop is `hop()`
(`http_client.c:285`): build the head, `conn_open` (lookup, connect, TLS, `:154`), send, feed
`http_resp_feed` until `HTTP_DONE`, then `close(fd)` (`:343`). The request builder adds
`Connection: close` unless the caller's headers override it (`sdk/http/http.c:72`). The parser
knows the body's end (`content_length`, `chunked`, `sdk/http/http.h:53`). TLS lives on the fd
(`ace_tls_start`), so a kept connection is just an fd.

Docs: `doc/developer/http.md`, section `<http_client.h>` (new fields, `<http_pool.h>`,
`<http_cookie.h>`). Module file `modules/apps/http.md`: Code map lines for the new files.

## 17.5a Keep-alive pool. Effort M.

Interface (new header `sdk/http/http_pool.h`, in `ACE_HTTP`):

```c
typedef struct http_pool http_pool;
// A cache of idle connections, safe to share between threads (one mutex).
// max_idle: idle connections kept (oldest closed past it); idle_secs: older ones are closed
// when the pool is next used. NULL and errno ENOMEM / EINVAL (max_idle < 1, idle_secs < 1).
http_pool *http_pool_new(int max_idle, int idle_secs);
// Closes every idle connection and frees the pool. NULL is a no-op. No request may be using it.
void http_pool_free(http_pool *p);
// Idle connections now (for tests and the browser's status).
int http_pool_idle(http_pool *p);
```

`http_req` gains `http_pool *pool; // NULL: a new connection per request, Connection: close`.

Steps:
1. `http_pool.c`: entries `{fd, scheme (http/https), host, port, last_used}`; `pool_take(p,
   u)` removes and returns a matching fd, closing any that are older than `idle_secs` on the
   way; `pool_give(p, u, fd)` stores it, closing the oldest past `max_idle`. Both under a
   `pthread_mutex_t` (or C11 `mtx_t`, whichever `sdk/gopher` or `ftp_queue` already use).
   A connection is the caller's alone between take and give, so two threads never share an fd.
2. `hop()`: with a pool, ask `pool_take` before `conn_open`; send `Connection: keep-alive`
   (an entry in the header list so `http.c:72` is overridden; no change to `http.c`). Trace
   `* reusing connection to HOST` / `* connection kept` when tracing.
3. After the hop, give the fd back only when all hold: the response was `HTTP/1.1`, no
   `Connection: close` from the server (watch it in `on_line`), the parser reached `HTTP_DONE`
   with a known length (`content_length >= 0` or chunked; not "until close"), the body was read
   (not stopped by `on_headers` returning 1, not aborted, not cancelled), and no bytes are left
   over past the response in the last `recv` (a server that sent more is closed, not trusted).
   Otherwise close as today. Redirect hops reuse the same way (a redirect to the same host
   then costs no handshake).
4. A pooled connection the server already closed: if `send` fails or `recv` ends (0 or
   `ECONNRESET`) before any byte of the response, and the method is GET or HEAD, close it and
   run the hop once more on a fresh connection (not from the pool). Other methods fail as
   today (a POST is never sent twice).
5. `doc/developer/http.md`: the pool, which responses keep the connection, the retry rule.
   `modules/apps/http.md` Code map.

Tests (`sdk/http/test/test_http_client.c`, its loopback server thread, extended to answer
several requests on one connection and to count accepts):
- two GETs to the same server with a pool: one accept; `http_pool_idle` is 1 after each.
- no pool: one accept per request, `Connection: close` sent (unchanged behavior).
- server answers `Connection: close`: not kept (idle 0); next request opens a new one.
- HTTP/1.0 response, or a body until close: not kept.
- chunked body: kept; Content-Length body: kept.
- `on_headers` returns 1 (stop without body): not kept.
- cancelled mid-body: not kept; the fd is closed (no leak: count open fds, or the server sees
  the close).
- server closes the idle connection, then a GET: retried once on a new connection, succeeds;
  the same with POST: fails with the recv/send error, the server saw one POST.
- `max_idle` 1 with two hosts (two ports): the older one is closed.
- `idle_secs` 1, sleep 2 s, GET: a new connection (old one closed).
- redirect 302 to a path on the same server: one accept for both hops.
- `http_pool_new(0, 30)` -> NULL, EINVAL; `http_pool_free(NULL)` is fine.
- Board: `make board-test` with `BOARD_TEST_ARGS="fetch gopherwin"` (fetch is unchanged).

## 17.5b gzip and the cookie jar. Effort M.

Interface: `http_req` gains
```c
bool gzip;       // send Accept-Encoding: gzip; a gzip or deflate body is inflated before on_body
http_jar *jar;   // NULL: no cookies (comment as 48b938a^'s http_client.h)
```
and `http_resp_t` gains `bool inflated; // the body on_body sees was inflated` (so the browser's
progress can say so; `content_length` stays the bytes on the wire).

Steps:
1. Cookie jar: restore `sdk/http/http_cookie.[ch]` and `sdk/http/test/test_http_cookie.c`
   from `48b938a^` unchanged, the `jar` field and its wiring in `http_client.c` (the `setcookie`
   and `cookie_hdr` buffers in the run state, `on_line`'s Set-Cookie, the Cookie header per hop:
   `git diff 48b938a^ 48b938a -- sdk/http/http_client.c` shows every line), the test's entry in
   `test/host.mk`, `http_cookie.c` in `ACE_HTTP` (`sdk/ace.mk:94` and
   `sdk/ace-program.cmake`), the doc section from `git show 48b938a^:doc/developer/http.md`.
2. gzip: with `gzip`, add `Accept-Encoding: gzip, deflate` unless the caller set
   `Accept-Encoding`. Watch `Content-Encoding` in `on_line`. For `gzip` or `deflate`,
   `inflateInit2(&z, 32 + MAX_WBITS)` (auto-detects gzip and zlib headers) when the final
   response's headers are done; each `on_body` chunk is inflated into a 4 KB heap buffer and
   handed on in pieces; the stream must end (`Z_STREAM_END`) when the body does, else `EPROTO`
   "bad compressed data from HOST". zlib's state is heap (~40 KB with the window): note it in
   the doc. Other encodings (`br`, never asked for) are passed through as they are, and
   `inflated` stays false. Without `gzip`, nothing is inflated even if the server compresses.
3. `ACE_HTTP` adds `$(ACE_ZLIB)` (`sdk/ace.mk:68`) and the cmake equivalent; check `fetch`
   still builds and note its new size in the commit.
4. `doc/developer/http.md`: the two fields, `inflated`, the zlib cost. Code map lines.

Tests:
- jar: `test_http_cookie.c` as restored (its checks pass unchanged); client: a Set-Cookie on a
  302 is sent on the next hop; a caller's own Cookie header wins (as before).
- gzip: the loopback server sends a gzip body (made in the test with zlib's `deflateInit2`,
  windowBits 16+15), chunked and with Content-Length: `on_body` gets the original bytes,
  `inflated` true. Same with zlib (deflate) encoding. Request has `Accept-Encoding: gzip,
  deflate`.
- a body cut in the middle of the gzip stream (server closes after Content-Length bytes of a
  truncated stream): `EPROTO`. Corrupt bytes: `EPROTO`.
- `gzip` false and the server sends gzip anyway: bytes passed through, `inflated` false.
- `Content-Encoding: br`: passed through.
- inflated body bigger than 4 KB per chunk (a 200 KB repetitive text): arrives whole, in order.
- with the pool (17.5a): a gzip body ending exactly at Content-Length keeps the connection.
- Board: `BOARD_TEST_ARGS="fetch"`; by hand, nothing (the browser exercises it in 17.5c1).

## Open
- `deflate` servers that send raw deflate without the zlib header (an old IIS bug): left as
  `EPROTO`; browsers retry with raw inflate. Add only if a real site shows it.
