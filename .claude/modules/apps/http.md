# SDK HTTP library (`sdk/http/`)

URLs, HTTP/1.1 and a blocking client, moved out of `fetch` into the SDK (`fetch` is the only user). Behavior: `doc/developer/http.md`.

## Code map

- `sdk/http/url.[ch]`: `url_t`, parse, resolve, format (pure).
- `sdk/http/http.[ch]`: request builder and incremental response parser with callbacks, chunked (pure).
- `sdk/http/http_client.[ch]`: `http_run`, the blocking client (lookup, connect, TLS, one request and its redirects, callbacks, no printing); `fetch.c` is its first user.
- `sdk/http/http_pool.[ch]` (17.5a): `http_pool`, the keep-alive cache (mutex, entries by scheme/host/port/insecure); `http_client.c`'s `hop` takes from it and gives back, `hop_once` flags a stale pooled connection for the one retry.
- `sdk/http/http_cookie.[ch]` (17.5b): the cookie jar (`http_jar`), restored from `48b938a^`; `http_client.c` stores each hop's Set-Cookie and adds the Cookie header in `hop_once`. Also in `http_client.c` (17.5b): gzip, `inflate_body` (zlib state `z`, 4 KB `zout`, per hop, freed at `out:`), `encoded` set by `on_line`'s Content-Encoding.
- `sdk/http/test/test_url.c`, `test_http.c`, `test_http_cookie.c`, `test_http_client.c` (loopback server thread; `test/include/ace/tls.h` lets it find the SDK's TLS header without lwIP's socket headers): host tests (`test/host.mk`).
- `sdk/http/http_fetch.[ch]` (17.15b): `http_fetcher`, parallel GETs into memory on threads (32 KB stack each, watermark to be measured by 17.15c); decision in `modules/apps/wiki.md`. Host test `test/test_http_fetch.c` (its own loopback server).
- `ACE_HTTP` in `sdk/ace.mk` and `sdk/ace-program.cmake` (url.c, http.c, http_client.c, http_pool.c, http_cookie.c, `ACE_UTIL_NET`, `ACE_ZLIB`); `program_sources_fetch` in `kernel/main/rom.cmake` uses it.

## Decisions

- **2026-12-17, as built.** `ACE_HTTP` includes `ACE_UTIL_NET` (the client needs it). `on_headers` is called for every response with a `redirecting` flag, because `fetch -i` prints each hop's headers. A callback abort is `ECANCELED` with an empty message; `cancel_fd` is `ECANCELED` with "cancelled". The client traces (`> `, `< `, `* `) only through `on_trace`. The host test finds `<ace/tls.h>` through `sdk/http/test/include`, since `sdk/include` would shadow the host's `sys/socket.h`.
- **2026-12-19, Keep-alive, gzip and cookies (17.5).** (Andre.) Three optional fields in `http_req`; unset, each is today's behavior, so `fetch` is unchanged:
  - **`http_pool *pool`**: keep-alive. Open connections kept by scheme, host and port and reused by the next request there (a page with 10 images from one host pays 1 TLS handshake, not 11). The browser keeps at most 2 idle (the system has 8 TLS sessions, `sdk/include/ace/tls.h:46`), closed after 30 s idle.
  - **`bool gzip`**: sends `Accept-Encoding: gzip`; the client inflates before `on_body`, with `sdk/zlib`. `ACE_HTTP` links zlib (~25 KB in each program that uses it, `fetch` too; Andre agreed). A `fetch --compressed` is possible later.
  - **`http_jar *jar`**: 14.3's cookie jar (`sdk/http/http_cookie`, `git show 48b938a^:sdk/http/`) back as it was, file format and host test unchanged.
  - Why: the browser's slow loads (web.md "Web browser (17.5)"); these parts belong to the library, not the program. Plan `web-http.md`.
