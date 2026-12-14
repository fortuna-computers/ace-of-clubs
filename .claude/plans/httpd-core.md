# Plan 8.6b2: `httpd` core: the server loop, auth, GET/HEAD of files and folder listings

Goal: a read-only HTTP file server. `httpd [-p PORT]` serves the whole tree with Basic auth and
the LAN filter, sends files and HTML folder listings, and refuses the write methods (501) until
8.6b3. Needs 8.6b1 (`programs/lib/remote/`). One layer (a program), effort M.

## Decisions
See networking.md, DECISIONS "HTTP file server (8.6b) planned". What the code needs besides:

- Folder `programs/sh/httpd/` (so `/sys/sh/httpd`), files:
  - `httpd_req.[ch]`: incremental request-head parser, no I/O (host-tested).
  - `httpd_path.[ch]`: percent-decoding and checking of the path, percent-encoding for links,
    MIME type by extension (host-tested).
  - `httpd_list.[ch]`: a folder's entries → HTML (host-tested; entries in, buffer out).
  - `httpd.c`: `main`, the `poll` loop, the connection table, file and folder I/O, responses.
  - `test/test_httpd_req.c`, `test/test_httpd_path.c`, `test/test_httpd_list.c`.
- Constants: `HTTPD_MAX_CONN 4`, `HTTPD_HEAD_MAX 4096` (request line + headers; more: 431),
  `HTTPD_IO_BUF 4096` (per connection), `HTTPD_IDLE_MS 30000`, `HTTPD_AUTH_DELAY_MS 2000`,
  `HTTPD_PATH_MAX 256`.
- Parser result (`httpd_req_t`): method (enum GET, HEAD, PUT, DELETE, MKCOL, MOVE, OTHER),
  decoded path, the query string dropped, `content_length` (-1 if absent), `chunked` flag,
  `expect_continue` flag, `authorization` value, `destination` value. Header names are matched
  case-insensitively; unknown headers are skipped. `httpd_req_feed(r, bytes, n)` returns
  MORE / DONE (with how many bytes of body followed the head) / an error status (400, 431, 505
  for a version other than HTTP/1.0 or 1.1).
- Auth: `httpd_basic_ok(const char *authorization, const char *password)`: "Basic " + base64 of
  `user:password`; any user; the password part compared with `remote_secure_equal`. Its own
  small base64 decoder (don't touch `programs/sh/ssh/`, which is in development).
  Wrong or missing: `401` with `WWW-Authenticate: Basic realm="Ace of Clubs"`, sent 2 s later
  (a per-connection timer; the loop keeps serving others). Missing header: 401 at once (that is
  how a browser learns it must ask), only a wrong one waits.
- Paths (`httpd_path_check`): percent-decoded; refused with 400: no leading `/`, `%00` or a bad
  `%xx`, a `.` or `..` segment, a decoded path of `HTTPD_PATH_MAX` or more. `//` is folded to `/`.
- Responses: `HTTP/1.1`, always `Connection: close` and `Content-Length` (except 100), then close
  after sending. Error bodies are one line of plain text naming what failed
  (`404 Not Found: /sd/x.txt`). Status from errno: ENOENT/ENOTDIR 404, EACCES/EROFS/EPERM 403,
  other 500 with `strerror`.
- GET of a folder path without a trailing `/` → `301` to the path with `/` (relative links need
  it). GET of a file path with a trailing `/` → 404.
- Listing (`httpd_list`): HTML5, `<title>` and `<h1>` = the path, a link to the parent (not at
  `/`), a table: name (link, folders end in `/`), size (files only, in B/KB/MB), date (mtime,
  `YYYY-MM-DD HH:MM`); folders first, then by name (`strcmp`). Names are HTML-escaped and links
  percent-encoded. Each row carries `data-name` and `data-dir` attributes (b4's script uses
  them). Leave a marked place (`<!-- page script -->`) where b4 puts the script; b2 includes a
  small inline `<style>` only. Built in a `malloc`ed, growing buffer, sent from there.
- MIME table: html/htm, txt/md/c/h/lua/conf/sh (text/plain; charset=utf-8), css, js, json, png,
  jpg/jpeg, gif, bmp, svg, pdf, wav, mp3, zip, gz, tar; else `application/octet-stream`.
- 5th connection: `503` at once and close (no auth needed). Idle 30 s with nothing received or
  sent: close (no response if mid-request).
- Log line on stderr per response: `httpd: 192.168.1.5: GET /sd/x.txt 200`; also
  `httpd: listening on port 80` at start (as telnetd).
- Methods PUT, DELETE, MKCOL, MOVE: `501` in b2 (after auth); others: `405` with
  `Allow: GET, HEAD, PUT, DELETE, MKCOL, MOVE`.
- Settings: `remote_conf_load("httpd", 80, &c)`; `-p` overrides `httpd.port`.
- After `main` parses its settings: `chdir("/")` (paths are absolute anyway).

## Steps
1. `httpd_path` and its test: decode (`%20`; `%2F` is refused with 400, a separator hidden in a
   name), the checks above, encode (unreserved + `/` kept),
   MIME lookup (case-insensitive extension).
2. `httpd_req` and its test: a head split over many feeds (byte by byte), CRLF and bare LF line
   ends, header too long (431), missing version, HTTP/2.0 (505), duplicate Content-Length with
   different values (400), `Transfer-Encoding: chunked` flag, a body's first bytes after the
   head counted. `httpd_basic_ok`: right, wrong, no colon, bad base64, empty user, user with
   the password as user name, password longer than 64.
3. `httpd_list` and its test: escaping (`<a&b>.txt`, a name with `"`), encoding of spaces and
   UTF-8, sort order, root listing has no parent link, sizes 0 / 1023 / 1024 / 5 MB.
4. `httpd.c`: listener (as telnetd's `listen_on`, `programs/sh/telnetd/telnetd.c:328`), accept
   with `remote_allowed` (refused peers are closed at once, as telnetd does `:298`), a `calloc`ed
   connection table (telnetd found a big static `.bss` array came up as garbage, OPEN_QUESTIONS
   "telnetd (8.6a)"), states READ_HEAD → (AUTH_WAIT) → SEND (header + buffer or file chunks) →
   close. Non-blocking sockets; `poll` timeout from the nearest timer. A file is read in
   `HTTPD_IO_BUF` chunks only when the socket is writable. HEAD = GET without the body.
   Folder: `opendir`/`readdir`/`stat` each entry (one fd at a time).
5. Build: add the remote library to `program_sources_httpd` / `program_cflags_httpd` in
   `kernel/main/rom.cmake` (as 8.6b1 did for telnetd); host tests in `test/host.mk`. Set
   `program_stack_size_httpd` only if the default overflows (measure with the proc log).
6. Board test `test/board/httpd.t` on loopback with `fetch` (start and kill as `telnetd.t` does
   with `lua -e '... P.spawn ...'` and a PID file). Authorization header for password `pw`:
   `Authorization: Basic OnB3` (base64 of `:pw`). Cases: no password set → exit 1 and the text;
   `-x` → usage, 2; GET a file (`fetch -s -o`, `cmp` with the original); HEAD (`fetch -I`, the
   Content-Length line); no auth → 401; wrong auth → 401 and it took ≥ 2 s; folder without `/`
   → 301; listing contains a known file name; `/` lists `sd` and `sys`; missing file → 404;
   `/sd/../sys` → 400; PUT → 501; the log lines. Add the file to COVERAGE.
7. Docs: new `doc/user/apps/shell/httpd.md` (synopsis, settings `httpd.port` and the shared
   `remote.*`, what's served, the read-only `/sys`, examples with a browser and `curl -u :pw`
   using the board's IP: no mDNS, so not a host name), linked from `doc/user/apps/shell/README.md`
   and `doc/README.md`'s tree; `doc/user/configuration.md` (`httpd.port`). networking.md: a
   line under "Network programs" with the files (as telnetd's, line 47).
8. If 3.14 (service manager) is already built: add `httpd = /sys/sh/httpd` under `[services]`
   in `programs/etc/system.conf` (not to `init.services`). Otherwise 3.14's plans add it ([`service-init.md`](service-init.md), [`service-cmd.md`](service-cmd.md)
   step 5 name httpd beside telnetd).

## Tests
- `make test`; firmware builds; `BOARD_TEST_ARGS="httpd telnetd" make board-test`.
- By hand (COVERAGE "Checks by hand"): a browser on the LAN opens `http://<board IP>/`, asks for
  the password, browses `/sd`, downloads a big file (≥ 1 MB, compare checksum).

## Open
- Keep-alive is off: each request is a new TCP connection (fine for a LAN; revisit if the page
  feels slow).
