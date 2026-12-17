# SDK HTTP library (`sdk/http/`)

URLs, HTTP/1.1 and a blocking client, moved out of `fetch` into the SDK (`fetch` is the only user). Behavior: `doc/developer/http.md`.

## Code map

- `sdk/http/url.[ch]`: `url_t`, parse, resolve, format (pure).
- `sdk/http/http.[ch]`: request builder and incremental response parser with callbacks, chunked (pure).
- `sdk/http/http_client.[ch]`: `http_run`, the blocking client (lookup, connect, TLS, one request and its redirects, callbacks, no printing); `fetch.c` is its first user.
- `sdk/http/test/test_url.c`, `test_http.c`, `test_http_client.c` (loopback server thread; `test/include/ace/tls.h` lets it find the SDK's TLS header without lwIP's socket headers): host tests (`test/host.mk`).
- `ACE_HTTP` in `sdk/ace.mk` and `sdk/ace-program.cmake` (url.c, http.c, http_client.c, `ACE_UTIL_NET`); `program_sources_fetch` in `kernel/main/rom.cmake` uses it.

## Decisions

- **2026-12-17, as built.** `ACE_HTTP` includes `ACE_UTIL_NET` (the client needs it). `on_headers` is called for every response with a `redirecting` flag, because `fetch -i` prints each hop's headers. A callback abort is `ECANCELED` with an empty message; `cancel_fd` is `ECANCELED` with "cancelled". The client traces (`> `, `< `, `* `) only through `on_trace`. The host test finds `<ace/tls.h>` through `sdk/http/test/include`, since `sdk/include` would shadow the host's `sys/socket.h`.
