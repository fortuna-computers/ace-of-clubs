# Plan: task 8.5, `fetch` (plain HTTP)

Planned 2026-12-06 with Andre. A fresh session develops it: read this file,
`.claude/modules/kernel/networking.md` and the socket sections of
`syscalls.md`; follow the steps; ask Andre before departing from them.
When done, delete this file in the same commit (decisions and open questions
go in the commit message, as usual) and mark 8.5 implemented in `TASKS.md`.

**Needs 8.8 (sockets) and 8.4 (`nc`, for the board tests) developed first**
(`.claude/plans/sockets.md`, `.claude/plans/netutils.md` while they are not).
This plan uses only what they give: TCP sockets, `connect`, `send`/`recv`,
`getaddrinfo`, `gai_strerror`, `inet_ntop`. Also `isatty`, `clock_gettime`,
`strncasecmp` (all in `sdk/symbols.txt`). No kernel change and no new ABI
symbol are planned; if one turns out to be needed, ask first.

## Goal

`fetch URL` in `/sys`: a curl-like HTTP client. It writes the body to stdout,
or to a file with `-o`/`-O`. Plain HTTP only. HTTPS comes with 8.11 (TLS),
which plugs into the I/O layer described below.

## Decisions taken (Andre's choices, 2026-12-06)

1. **curl-style output.** `fetch URL` writes the body to stdout. `-o FILE`
   saves it to FILE; `-O` saves it under the URL's last path segment, in
   the current directory.
2. **The code lives inside `fetch`** (`programs/fetch/`), not in an SDK
   library. Andre first picked an SDK library, then settled on private code
   "for now". The pure parts (URL, HTTP request/response) are kept apart
   from the I/O, so they can move into a library when a second C user
   shows up.
3. **HTTP/1.1 with `Connection: close`**, one request per connection. Bodies
   framed by `Content-Length`, by `Transfer-Encoding: chunked`, or by the
   server closing the connection.
4. **Redirects only with `-L`**, as in curl: up to 10 hops.
5. **Options:** `-o FILE`, `-O`, `-i`, `-I`, `-f`, `-s`, `-v`, `-L`,
   `-d DATA`, `-X METHOD`, `-H 'Name: value'`. No timeout option (`-m`).
6. **A one-line progress meter** when the body goes to a file and stderr is
   a terminal; `-s` turns it off.
7. **Exit codes: 0 success, 1 any failure, 2 usage error** (like `nc`). Not
   curl's numbered codes.

## Behavior (Claude's choices, following curl unless noted)

### Command line

```
fetch [-fiIsvL] [-o file | -O] [-d data] [-X method] [-H header]... url
```
Clustered flags (`-sL`) and an option's argument either attached or as the
next word (`-ofile`, `-o file`). Usage errors print `usage: fetch ...` on
stderr and exit 2. They are: an unknown option, a missing argument, no URL
or more than one, `-o` together with `-O`, `-I` together with `-d`, and a
`-H` with no `:`.

- `-d DATA`: send DATA as the request body, with
  `Content-Type: application/x-www-form-urlencoded` and the method POST
  (unless `-X` is given). `-d @FILE` reads the body from FILE (`@-` reads
  stdin), sent as is. Repeated `-d`s are joined with `&`, as curl does.
- `-X METHOD`: the request's method, used as given (e.g. `-X DELETE`).
- `-H 'Name: value'`: an extra header, repeatable. A name that matches a
  default header (case-insensitive) replaces it. `-H 'Name:'` (empty value)
  removes that default header.
- `-I`: send HEAD and print the response headers only.
- `-i`: print the response's status line and headers, then the body, to the
  same output (stdout or the `-o` file). Header lines are printed as
  received, with CR LF.
- `-f`: if the final status is ≥ 400, write no body and print
  `fetch: URL: HTTP 404 Not Found` (status and reason). Exit 1.
- `-s`: no progress meter and no error messages (curl's `-s`); the exit
  code still tells.
- `-v`: trace on stderr: `* ` lines for info (`* Connected to HOST (ADDR)
  port P`, `* Following redirect to URL`), `> ` for each request line and
  header sent, and `< ` for each status/header line received.
- `-L`: follow 301, 302, 303, 307 and 308 (`Location` header). 301/302/303
  change the method to GET and drop the body (HEAD stays HEAD); 307/308
  keep both. The `Location` is resolved against the current URL (absolute,
  `//host/...`, `/path`, or relative path, with `.`/`..` segments removed,
  RFC 3986 §5.2). Hop 11: `fetch: too many redirects`, exit 1. A 3xx with
  no `Location` is the final response. With `-i`, every response's headers
  are printed (curl does the same). Without `-L`, a 3xx is a final
  response like any other: its body is printed and the exit code is 0.

### Request

```
METHOD TARGET HTTP/1.1
Host: HOST[:PORT]          (the port only when not 80; IPv6 in brackets)
User-Agent: fetch/1.0 (Ace of Clubs)
Accept: */*
Connection: close
[Content-Length: N]        (with a body)
[Content-Type: application/x-www-form-urlencoded]   (with -d)
[-H headers]
```
TARGET is the URL's path and query, as given (no re-encoding), `/` if empty.
The fragment (`#...`) is never sent.

### URL

`[http://]host[:port][/path][?query][#fragment]`. A URL with no scheme is
taken as `http` (as curl does). The scheme is compared case-insensitively.
`https` gives `fetch: https is not supported yet`; any other scheme gives
`fetch: SCHEME: unsupported scheme`; both exit 1. The host may be a name,
an IPv4 address, or an IPv6 literal in brackets (`[::1]`). The port must be
numeric, 1..65535; the default is 80. `user:pass@` in the URL gives
`fetch: URL: credentials in URLs are not supported`, exit 1. A bad URL
(empty host, bad port, bad brackets) gives `fetch: URL: bad URL`, exit 1.

### Response

- **Status line:** `HTTP/1.x NNN reason`. Anything else gives
  `fetch: bad response from HOST`, exit 1. `1xx` interim responses are
  skipped (printed with `-v`, not with `-i`).
- **Headers:** one per line. CR LF or a bare LF both end a line.
  Continuation lines (obsolete folding) are a bad response. A line longer
  than 8 KB, or more than 100 headers, is a bad response too. Names are
  case-insensitive.
- **Body framing,** in order: no body for HEAD, 1xx, 204 and 304; chunked if
  `Transfer-Encoding` ends in `chunked` (chunk extensions ignored, trailers
  read and dropped); else `Content-Length` (two different values are a bad
  response); else until the server closes.
- **Truncation:** if the connection closes before the `Content-Length` or
  the last chunk, write what came and then print
  `fetch: connection closed early (got N of M bytes)` (or `... in chunked
  body`), exit 1.

### Output

- stdout by default. With `-o`/`-O` the file is created (truncated) only
  once the final response's headers are in, so a failed connect, a `-f`
  error or a redirect leaves no file behind. A transfer that fails later
  leaves a partial file, as curl does.
- `-O` takes the last segment of the original URL's path (query dropped). If
  that segment is empty (`http://h/` or `http://h/dir/`), it prints
  `fetch: no file name in URL`, exit 1.
- A write error gives `fetch: FILE: <strerror>` (`stdout` for stdout), exit 1.
  A broken pipe to stdout (`fetch URL | head`) ends quietly, the way sh's
  pipelines handle it today.

### Progress meter

Shown when the output is a file, stderr is a terminal, and `-s` is not
given. It is one line on stderr, redrawn with `\r` at most every 250 ms
(`clock_gettime(CLOCK_MONOTONIC)`):
```
  45.2K / 120.0K  37%  12.3K/s        (total known: Content-Length)
  45.2K  12.3K/s                       (total unknown)
```
Sizes in B/K/M with one decimal (1K = 1024). The rate is the average since
the body started. At the end the line is drawn once more and ended with `\n`.
`-v` doesn't turn it off.

### Errors and exit codes

- Name lookup: `fetch: HOST: <gai_strerror>`. Connect: try each address of
  `getaddrinfo` in order (blocking `connect`, the stack's own timeout). If
  all fail: `fetch: connect to HOST port P failed: <strerror of the last>`.
  `send`/`recv` errors: `fetch: send: ...` / `fetch: recv: ...`.
- Exit 0: a response was received and written (any status, except with
  `-f`). Exit 1: every failure above. Exit 2: usage. Ctrl-C ends it like any
  program (130).
- No timeout: a server that stalls holds `fetch` until Ctrl-C.

## Structure

`programs/fetch/` (`rom.cmake` picks the folder up by itself, as for `i2c`
and `mq`):

- `fetch_args.c/.h` (pure): argv → `struct fetch_args`, or a usage error.
- `url.c/.h` (pure): `url_parse(text, &url)` gives scheme, host (brackets
  stripped), port, target, and the last segment for `-O`.
  `url_resolve(base, location, &url)` resolves a redirect. All fields live
  in fixed buffers inside the struct, or in one allocation it owns; no
  global state.
- `http.c/.h` (pure): `http_request_build(...)` gives the request text from
  the method, URL, body length and the header list (defaults merged with the
  `-H`s). The response side is a byte-fed state machine: `http_resp_init`,
  `http_resp_feed(r, buf, n)`, `http_resp_eof(r)`. It reports through
  callbacks: a status/header line (for `-i`/`-v`), headers done (status,
  Location, content length if known), and body bytes. It also reports a
  "done" or an error state with a message. It knows nothing about sockets or
  files, so the host tests feed it bytes, whole or one at a time.
- `fetch.c`: `main`, lookup and connect, sending the request, the recv loop
  into the parser, output, `-L`, progress, messages. All socket I/O goes
  through two small functions (`conn_send`, `conn_recv`) over an
  opaque connection, so 8.11 can put TLS under them without touching the
  rest.

Buffers: 2 KB recv buffer; the parser's line buffer is 8 KB (heap). The
default program stack should be enough. Check `ps` during a large download.

## Steps

1. `url.c`, `http.c`, `fetch_args.c` with their host tests
   (`programs/fetch/test/test_url.c`, `test_http.c`, `test_fetch_args.c`),
   wired into `kernel/Makefile`'s `test` target like `sh`'s tests.
2. `fetch.c`: a plain GET to stdout first (board, against `nc -l` with a
   canned reply), then `-o`/`-O` and progress, `-i`/`-I`/`-v`, `-d`/`-X`/`-H`,
   `-f`/`-s`, `-L`.
3. Board: `test/board/fetch.t` (below); `.claude/COVERAGE.md` entry.
4. Docs: `programs/README` (the `/sys` listing); a short "fetch" paragraph
   in `.claude/modules/kernel/networking.md` next to the network tools of
   8.4, or `modules/apps/fetch.md` if it grows past a paragraph.
5. Full battery once, then commit with `Decisions:`/`Open questions:`,
   push, remove the lock, delete this plan, and check 8.5.

## Tests

Host (`make test`):
- `test_url`: scheme default/case, `https` and other schemes refused, host
  name/IPv4/`[::1]`, ports (default, 1, 65535; 0, 65536, `:`, `:x`
  refused), empty path → `/`, query kept, fragment dropped, credentials
  refused, `-O` segment (`/a/b.txt?x` → `b.txt`, `/` and `/dir/` → none).
  `url_resolve`: absolute, scheme-relative, absolute path, relative path,
  `../` past the root, `./`, a query-only reference.
- `test_http` (each case fed whole and one byte at a time): Content-Length
  body; chunked (upper/lower hex, extensions, trailers, a zero chunk only);
  close-delimited (`http_resp_eof` ends it); HEAD/204/304 with a
  Content-Length → no body; `100 Continue` then 200; bare-LF lines; header
  names in any case; truncated Content-Length and chunked bodies → error
  with byte counts; a bad status line, a folded header, an 8 KB+ line, 101
  headers, two different Content-Lengths → error. Request building: Host
  with and without port, IPv6 brackets, default headers, `-H` replace and
  remove, Content-Length with a body.
- `test_fetch_args`: each usage error above; clustered flags; attached
  and separate arguments; repeated `-H`/`-d`; `-d @file` kept as a
  reference (read by `fetch.c`, not the parser).

Board, `test/board/fetch.t` (no Wi-Fi: loopback, with `nc -l` from 8.4
as the server). Each case writes a canned reply with `printf` to a file R,
then runs `nc -l PORT < R > Q &` and `sleep 1`, then `fetch`. Q holds the
request as received. Use a writable directory, as the other `.t` files do:
- GET: reply `HTTP/1.1 200 OK` + `Content-Length: 5` + `hello`;
  `fetch http://127.0.0.1:8080/x` prints `hello`, `? 0`; Q has
  `GET /x HTTP/1.1`, `Host: 127.0.0.1:8080`, `Connection: close`.
- Chunked reply → the joined body. Close-delimited reply (no length) → the
  body (nc half-closes at the end of R).
- `-o F` and `-O` (file named from the URL); `cmp` a 64 KB body (generated
  file, Content-Length) with `-o`.
- `-i` prints the status line and headers before the body; `-I` sends
  `HEAD` (Q) and prints headers only.
- `-d a=1 -d b=2`: Q has `POST`, `Content-Length: 7`, body `a=1&b=2`;
  `-X PUT -d @F`; `-H 'X-Test: 1'` and `-H 'User-Agent: t'` in Q.
- `-f` on a 404 reply: no output, the error line, `? 1`; without `-f`:
  the body, `? 0`.
- `-L`: a 302 with `Location: http://127.0.0.1:8082/b` on one listener,
  a 200 on 8082 → the second body, `? 0`; without `-L` the 302's body.
- Truncated Content-Length → partial body, the error line, `? 1`.
- `fetch https://x/` → `? 1`, message; `fetch ftp://x/` → `? 1`;
  `fetch http://127.0.0.1:5999/` (refused) → `? 1`;
  `fetch nosuchhost.invalid` → `? 1`; `fetch`, `fetch -o a -O u` → `? 2`.
- `-v` shows `> GET` and `< HTTP/1.1 200 OK` lines.

By hand, once Wi-Fi is up, not in the battery: `fetch http://example.com`;
`fetch -L http://httpbin.org/redirect/3`; a chunked reply
(`http://httpbin.org/stream/5`); `fetch -I http://neverssl.com`; a few MB
to `/sd` with `-O` (progress meter, rate, memory in `ps`); `fetch URL |
head` (broken pipe); Ctrl-C mid-download.

## Left open

- No timeout (`-m`, connect timeout): add it if stalls turn out to bite.
- The HTTP code moves to an SDK library when a second C user appears
  (decision 2 above); 9.3 apps might be the first.
- No keep-alive, no compression (`Accept-Encoding` not sent), no cookies, no
  proxy, no auth (`-u`, credentials in URLs), no `-C` resume, no IDN, and no
  percent-encoding of a typed URL (sent as given). Add them when a need shows
  up.
- HTTPS: 8.11 (TLS under `conn_send`/`conn_recv`; redirects to `https`
  then just work).
- `-s` hides errors too (curl's meaning). curl's `-S` (show errors) is not
  included. Revisit if it is a nuisance in scripts.
