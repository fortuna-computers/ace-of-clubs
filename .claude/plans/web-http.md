# 14.3a-c: SDK HTTP library `sdk/http/` (for the web browser)

## Goal
Move fetch's URL and HTTP code into an SDK library, add a blocking client and a cookie jar,
and move `fetch` onto it with no change in its behavior. The browser (14.3h) runs this client
on a thread. Decisions: web.md "Web browser (14.3)". Module file: `.claude/modules/apps/http.md`,
created by 14.3a with a Code map.

## Facts from the code
- `programs/sh/fetch/url.[ch]` (245 lines; `url_t`, `url_parse`, `url_resolve`, ...) and
  `http.[ch]` (376 lines; `http_request_build`, the incremental response parser
  `http_resp_init/feed/eof` with callbacks, chunked) are pure and host-tested
  (`test/host.mk:334-339`, `programs/sh/fetch/test/test_url.c`, `test_http.c`).
- The I/O is in `fetch.c`: `conn_open` (`:178`, getaddrinfo + `net_connect_to` from
  `sdk/util/net_util.h:13`, which takes a timeout and a cancel fd), `tls_start` (`:163`),
  `hop` (`:419`, one request/response), the redirect loop in `main`, `drop_origin_headers` (`:410`).
- `rom.cmake:80`: `set(program_sources_fetch ${ACE_UTIL_NET})`; `rom.cmake:31` gives fetch a 16 KB stack.
- A library pattern to copy: `sdk/wav/` and `sdk/util/` (one recipe variable per library in
  `sdk/ace.mk` and `sdk/ace-program.cmake`, `-I` and the SDK header list there too;
  `modules/apps/util.md`).
- Board test: `test/board/fetch.t` must pass unchanged after each subtask.

## 14.3a: move (S, Sonnet)
1. `git mv` `url.[ch]` and `http.[ch]` to `sdk/http/`. Names stay (`url_*`, `http_*`).
   Header comments say "SDK HTTP library", not "for fetch".
2. Move `test_url.c` and `test_http.c` to `sdk/http/test/` and fix `test/host.mk`.
3. Add `ACE_HTTP` (the library's sources + `ACE_UTIL_NET`) to `sdk/ace.mk` and
   `sdk/ace-program.cmake`, and the headers to the SDK header list. fetch uses it in `rom.cmake`.
4. Create `.claude/modules/apps/http.md`: purpose, Code map, Decisions pointing to web.md
   "Web browser (14.3)". Add the module to `.claude/design.md`'s module index.
5. `doc/developer/http.md`: a new page (follow `.claude/DOCUMENTATION.md`) for `url.h` and `http.h`;
   link it from `doc/developer/libs.md` and `doc/README.md`.
6. Tests: `make test`, `make`, `fetch.t` on the board.

## 14.3b: blocking client, fetch onto it (M, Opus)
1. `sdk/http/http_client.[ch]`: fetch's `conn_*`, `tls_start`, `hop` and the redirect loop,
   with no printing (errors are returned as a code plus a message in the request struct).
   The API, proposed here (DEVELOP may adjust names, keeping the shape):
   ```c
   typedef struct http_jar http_jar;              // 14.3c; NULL: no cookies
   typedef struct {
       const char *method;                        // "GET", "POST", "HEAD"
       const char *url;
       const char *body; size_t body_len;         // NULL: no body
       const char *content_type;                  // NULL: none
       const char *const *headers; int nheaders;  // "Name: value", as fetch's -H
       int max_redirects;                         // 0: don't follow
       bool insecure;                             // fetch -k
       const char *cacert;                        // fetch --cacert; NULL: built-in
       int cancel_fd;                             // readable: give up (ECANCELED); -1: none
       http_jar *jar;
       // callbacks (ctx is user): each response's status/header lines (fetch -i/-v),
       // the final response's headers, the body in chunks; a nonzero return aborts.
       void (*on_line)(void *user, const http_resp_t *r, const char *line, size_t len);
       int (*on_headers)(void *user, const http_resp_t *r, const char *final_url);
       int (*on_body)(void *user, const char *buf, size_t n);
       void (*on_trace)(void *user, const char *prefix, const char *text, size_t len); // -v
       void *user;
   } http_req;
   // Runs the request and its redirects. 0, or -1 with errno and err (a message naming
   // what failed and on which host) filled: ECONNREFUSED, ETIMEDOUT, ECANCELED, EPROTO
   // (bad response), ELOOP (too many redirects), EPERM (https -> http redirect refused).
   int http_run(const http_req *rq, char *err, size_t err_size);
   ```
   Redirect rules are fetch's (`doc/user/apps/shell/fetch.md`, `-L`): 301/302/303 turn a POST
   into a GET, origin-bound headers are dropped across hosts, https -> http is refused.
2. `fetch.c` keeps the arguments, output, progress meter and messages, and calls `http_run`.
   Its messages and exit codes must not change: compare with `fetch.t` and
   `doc/user/apps/shell/fetch.md`.
3. Host test `sdk/http/test/test_http_client.c` on the loopback (as `test_net_util.c` does):
   a tiny server thread that answers canned responses: a 200 with a body in chunks, a 302 chain
   (followed, `final_url` right), a POST answered by a 303 (the next hop is a GET without a body),
   ELOOP after `max_redirects`, a cancel through `cancel_fd` while the server stalls (ECANCELED
   within 1 s), a truncated body (error), a connection refused (ECONNREFUSED, message names the host).
4. Docs: `doc/developer/http.md` gains `http_client.h`. The fetch page is unchanged.
5. Tests: `make test`, `fetch.t` on the board.

## 14.3c: cookie jar (S-M, Sonnet)
1. `sdk/http/http_cookie.[ch]`, pure: `http_jar_new/free`, `http_jar_set(jar, url, set_cookie_value, now)`
   (Domain, Path, Secure, HttpOnly kept but ignored, Max-Age over Expires, a host-only cookie
   when Domain is missing; a Domain that does not match the host is rejected; no public-suffix
   list: a Domain with no dot inside is rejected), `http_jar_header(jar, url, now, out, size)`
   (the `Cookie:` value: matching domain and path, Secure only over https, longer paths first),
   `http_jar_load/save(jar, path)` in Netscape/curl format (session cookies not saved), and a
   cap of 300 cookies, the oldest dropped.
2. `http_run` uses `rq->jar`: adds `Cookie` on each hop and stores every hop's `Set-Cookie`
   (also on redirects).
3. Host test `sdk/http/test/test_http_cookie.c`: domain and path matching, host-only, Secure,
   expiry by Max-Age and by Expires (HTTP date), replacement of a same name/domain/path cookie,
   deletion by Max-Age=0, the cap, save and load round trip, a rejected foreign Domain.
   Plus a `test_http_client.c` case: a 302 that sets a cookie, sent on the next hop.
4. fetch does not get cookie options (not asked for). Docs: `doc/developer/http.md`.

## Done
14.3c deletes this plan file and marks 14.3a-c done in `TASKS.md`.

## Open
- Nothing.
