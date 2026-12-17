# SDK HTTP library (`sdk/http/`; task 14.3)

URLs and HTTP/1.1 moved out of `fetch` so the web browser (14.3h) shares them. Behavior: `doc/developer/http.md`.

## Code map

- `sdk/http/url.[ch]`: `url_t`, parse, resolve, format (pure).
- `sdk/http/http.[ch]`: request builder and incremental response parser with callbacks, chunked (pure).
- `sdk/http/http_client.[ch]`: `http_run`, the blocking client (lookup, connect, TLS, one request and its redirects, callbacks, no printing); `fetch.c` is its first user.
- `sdk/http/http_cookie.[ch]`: the cookie jar (`http_jar_*`: set, header, Netscape load/save; pure, time passed in); `http_run` stores each hop's Set-Cookie and sends the Cookie header when `rq->jar` is set.
- `sdk/http/test/test_url.c`, `test_http.c`, `test_http_cookie.c`, `test_http_client.c` (loopback server thread; `test/include/ace/tls.h` lets it find the SDK's TLS header without lwIP's socket headers): host tests (`test/host.mk`).
- `ACE_HTTP` in `sdk/ace.mk` and `sdk/ace-program.cmake` (url.c, http.c, http_client.c, http_cookie.c, `ACE_UTIL_NET`); `program_sources_fetch` in `kernel/main/rom.cmake` uses it.

## Decisions

See web.md "Web browser (14.3)".
