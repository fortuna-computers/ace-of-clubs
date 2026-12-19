# Plan: cJSON and the shared fetcher `sdk/http/http_fetch` (17.15a, 17.15b)

Goal: the two SDK pieces the Wikipedia program `wiki` (17.15c-f) stands on, each host-tested,
no program yet. Decisions: modules/apps/wiki.md "Wikipedia program (17.15)"; this plan adds
only what the code needs. Module file: `modules/apps/wiki.md` (17.15a writes its Code map
with the first files, 17.15b adds its own); `modules/apps/http.md` Code map gets the
`http_fetch` line too (one line, pointing to wiki.md for the decision).

Read first: `sdk/gopher/` and its recipe (`sdk/ace.mk:95`, `sdk/ace-program.cmake:108`,
`test/host.mk:341-348`) as the model of an SDK library; `doc/developer/zlib.md` as the model of
a vendored library's page; `programs/wm/gopherwin/gopher_job.[ch]` as the model of a job
(thread with an explicit stack, message pipe, cancel pipe, `ui_watch_fd` on the UI side).

## 17.15a Vendor cJSON. Effort S.

1. Into `sdk/cjson/`: `cJSON.c`, `cJSON.h`, `LICENSE`, and `README.ace` (upstream
   https://github.com/DaveGamble/cJSON, the release tag, date, "unchanged"; how to update).
   Only the core files, not `cJSON_Utils`. Build with the SDK's warnings; silence a warning
   per file in the recipe, never by editing the source.
2. Recipe `ACE_CJSON` in `sdk/ace.mk` and `sdk/ace-program.cmake` (just `cJSON.c`), next to
   the others; the header reached as `<cJSON.h>` (add the include path the way `ACE_GOPHER`
   does).
3. Host test `sdk/cjson/test/test_cjson.c` in `test/host.mk` (our use, not cJSON's own
   suite): an object with nested arrays read with `cJSON_GetObjectItemCaseSensitive`; a
   string with `\"`, `\n`, `\u00e9` and a surrogate pair (`\ud83d\ude00`) decoded to UTF-8;
   a 1 MB string value (built in the test) parsed and its length checked; malformed input
   (`{"a":}`, truncated) returns NULL and `cJSON_GetErrorPtr` points into the input;
   `cJSON_ParseWithLength` on a buffer without a terminating NUL.
4. Measure on the host what a 1 MB string costs (peak `malloc` bytes via a counting
   `cJSON_InitHooks` in the test) and write the number in the Code map line.
5. Docs: new `doc/developer/json.md` (what cJSON is, the recipe, the five calls a program
   needs, the memory note, link to upstream docs); a line in `doc/developer/libs.md` and in
   `doc/README.md`'s tree. Code map in `modules/apps/wiki.md`.

## 17.15b `sdk/http/http_fetch`. Effort M. Needs 17.5a (pool) and 17.5b (gzip).

Interface (new header `sdk/http/http_fetch.h`, added to `ACE_HTTP`; comments in the style
of `http_client.h`):

```c
typedef struct http_fetcher http_fetcher;
typedef struct {
    int tag;            // as given to http_fetch_add
    int status;         // the final HTTP status; 0 when the request failed
    char *body;         // malloc'd, NUL-terminated (not counted in len); caller frees; NULL if none
    size_t len;
    int truncated;      // the body was cut at max_bytes
    char err[96];       // "" on success, else http_run's message ("HOST: reason")
} http_fetch_result;

// parallel: requests running at once (1-4); max_bytes: body cap per request (after inflating);
// user_agent: sent on every request (copied). pool may be NULL. *msg_fd: watch it for POLLIN.
// NULL and errno (EINVAL, ENOMEM, or pipe's error).
http_fetcher *http_fetcher_new(http_pool *pool, int parallel, size_t max_bytes,
                               const char *user_agent, int *msg_fd);
// Queue a GET of url (copied), FIFO. 0, or -1 and errno (EINVAL, ENOMEM).
int  http_fetch_add(http_fetcher *f, const char *url, int tag);
// After msg_fd is readable: 1 and *r filled (one finished request), 0 none left now.
int  http_fetch_next(http_fetcher *f, http_fetch_result *r);
// Drop the queue and cancel the running requests; no results come for any of them
// (results already finished but not taken are dropped too).
void http_fetch_clear(http_fetcher *f);
// http_fetch_clear, join every thread, close the pipe, free. NULL is a no-op.
void http_fetcher_free(http_fetcher *f);
```

Each request: `http_run` with GET, `max_redirects` 5, `gzip` true, the pool, header
`User-Agent: ...`, its own `cancel_fd`, `on_body` appending into a growing buffer up to
`max_bytes` (then `truncated`, abort the body). No jar (none of its users needs cookies).

Steps:
1. `http_fetch.c`: the fetcher lives on the UI thread; `http_fetch_add` starts a thread
   (gopherwin's pattern, `pthread_attr_setstacksize`) when fewer than `parallel` run, else
   queues. A finished thread puts its result on a done list (mutex) and writes one byte to
   the message pipe; `http_fetch_next` reads one byte, joins that thread, starts the next
   queued one, returns the result. Stack: start at 32 KB (TLS handshake; `web` uses the same,
   `kernel/main/rom.cmake:32` notes for ftpwin), measure the watermark on the board in 17.15c
   and note it in the Code map.
2. Cancel: each running request has a cancel pipe; `http_fetch_clear` writes to all of them,
   marks them dropped (their results are freed when they finish, not returned) and empties
   the queue. A late byte on msg_fd for a dropped result makes `http_fetch_next` return 0.
3. Docs: `doc/developer/http.md` gets a `<http_fetch.h>` section (each call, the threads, the
   cap, what clear does); Code map lines in `modules/apps/wiki.md` and `modules/apps/http.md`.

Tests (`sdk/http/test/test_http_fetch.c`, reusing `test_http_client.c`'s loopback server
helpers if they can be shared without changing that test's behavior, else a small server of
its own):
- one GET: result with tag, status 200, body and len; `body[len] == '\0'`.
- 5 adds with parallel 2: never more than 2 connections open at once on the server side
  (counter), all 5 results come, each tag once.
- a 404 is a result (status 404, err ""), a refused connect is a result (status 0, err names
  the host).
- `max_bytes` 100 on a 1000-byte body: len 100, truncated 1.
- clear while 2 run and 3 wait (server holds the responses): no result comes for any of
  them, `http_fetcher_free` returns promptly (under 1 s), no leaked threads or fds.
- a gzip body arrives inflated (17.5b's server helper).
- User-Agent header seen by the server.
- `http_fetcher_new` with parallel 0 or 5: NULL, EINVAL.

## Open

- Whether `web` and `rss` move onto `http_fetch` (Andre's call, a later task).
