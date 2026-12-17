# SDK HTTP library (`sdk/http/`; task 14.3)

URLs and HTTP/1.1 moved out of `fetch` so the web browser (14.3h) shares them. Behavior: `doc/developer/http.md`. Plan: `.claude/plans/web-http.md` (14.3b blocking client, 14.3c cookie jar still to do).

## Code map

- `sdk/http/url.[ch]`: `url_t`, parse, resolve, format (pure).
- `sdk/http/http.[ch]`: request builder and incremental response parser with callbacks, chunked (pure).
- `sdk/http/test/test_url.c`, `test_http.c`: host tests (`test/host.mk`).
- `ACE_HTTP` in `sdk/ace.mk` and `sdk/ace-program.cmake` (url.c, http.c, `ACE_UTIL_NET`); `program_sources_fetch` in `kernel/main/rom.cmake` uses it. The I/O (`conn_open`, `tls_start`, `hop`, redirects) is still in `programs/sh/fetch/fetch.c` until 14.3b.

## Decisions

See web.md "Web browser (14.3)".
