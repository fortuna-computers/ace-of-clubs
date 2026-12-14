# Plan 8.6b3: `httpd` write methods (PUT, DELETE, MKCOL, MOVE) and `ace-upload.sh`

Goal: manage files over HTTP from the command line: upload, delete, make folders, move and
rename, plus a PC script that uploads with curl. Needs 8.6b2. Layers: the program and a small
PC script; effort M.

## Decisions
See networking.md, DECISIONS "HTTP file server (8.6b) planned". What the code needs besides:

- All four methods need auth (as GET) and are refused with `403 Forbidden: /sys is read-only`
  under `/sys` (check the path prefix before touching the file system; EROFS also maps to 403).
  The root `/` itself: 403 for every write.
- **PUT PATH** (a file path; a path ending in `/` → 409 "is a folder"):
  - No `Content-Length` → `411`; `Transfer-Encoding: chunked` → `411` too (`curl -T -` from
    stdin is not supported; say so in the doc).
  - Parent folder missing or not a folder → `409`. Target is a folder → `409`.
  - Another connection is uploading to the same path → `409` (compare with the other
    connections' targets).
  - `Expect: 100-continue` (curl sends it for big bodies): after the checks above pass, send
    `HTTP/1.1 100 Continue\r\n\r\n`, then read the body. If a check fails, send the error and
    close without reading the body.
  - The body is written to `PATH.part` (opened `O_WRONLY|O_CREAT|O_TRUNC`) as it arrives; when
    `Content-Length` bytes are in, close and `rename(PATH.part, PATH)` (`rename` replaces an
    existing file: `doc/developer/posix/stdio.md:21`). Reply `201 Created` if PATH didn't exist
    before, `204 No Content` if it was replaced.
  - Write error (ENOSPC → `507 Insufficient Storage`, other → 500), connection dropped or idle
    timeout mid-body: close and `unlink(PATH.part)`; the old file stays.
- **DELETE PATH:** a file → `unlink`; a folder → its contents, depth first, then `rmdir`, holding
  one directory fd at a time: open, read the first entry that isn't `.`/`..`, close, delete it
  (recursing for a folder), repeat until empty (the 16-fd limit stopped `rm -r` at 13 levels,
  STATUS "Seen, not fixed"). Reply `204`. A failure mid-way: 500 naming the path that failed
  (what was deleted stays deleted). Deleting `/sd` itself → 403.
- **MKCOL PATH:** `mkdir`; exists → `405`; parent missing → `409`; a request body → `415`. `201`.
- **MOVE PATH** with `Destination: <path or http://host[:port]/path>`: take the path part,
  check it like a request path (`httpd_path_check`). Missing or bad → `400`. Destination exists
  → `412 Precondition Failed` (no overwrite; `Overwrite:` header ignored). A source or
  destination under `/sys` → `403` (the only writable file system is `/sd`, so a move across
  file systems can't happen today; should `rename` give EXDEV, `502` with its text).
  Moving a folder into itself (destination starts with `PATH/`) → `409`. Same path → `403`.
  `rename`; `201`.
- Log line as for GET, e.g. `httpd: 192.168.1.5: PUT /sd/x.txt 201 (12345 bytes)`.
- `kernel/tools/ace-upload.sh FILE... DEST` (bash):
  - `ACE_HOST` required (IP or name), `ACE_PORT` (80), `ACE_PASSWORD` or else it asks once
    (`read -s`). DEST is a board folder (ends in `/`, files keep their names) or, with exactly
    one FILE, a file path. DEST must start with `/`.
  - The password goes to curl through a config on stdin (`curl -K -` with `user = ":PW"`), not
    on the command line (visible in `ps`).
  - Names are percent-encoded by the script (a small bash function: keep `A-Za-z0-9._~-/`,
    `%XX` the rest byte by byte with `LC_ALL=C`).
  - `curl -fsS --upload-file FILE URL`; prints `FILE -> DEST` per file; stops at the first
    failure with curl's message and exit 1; usage errors exit 2.

## Steps
1. Parser state: b2's `httpd_req` already records Content-Length, chunked, Expect and
   Destination; add host tests for `Destination` forms (absolute URL with and without port,
   path only, percent-encoded) through a `httpd_dest_path(value, out, size)` helper in
   `httpd_path.c`.
2. `httpd.c`: a READ_BODY state (socket readable → `write` to the `.part` fd; the bytes that came
   with the head go first), the 100-continue send, the finishing rename, cleanup on close.
3. DELETE (the one-fd recursive walk, a function `httpd_remove_tree(path, failed, size)` in its
   own file `httpd_fs.c` so it can be host-tested on a temporary folder with POSIX calls),
   MKCOL, MOVE.
4. `kernel/tools/ace-upload.sh` (executable).
5. Board test `test/board/httpd.t` (append): with `fetch -X PUT -d @FILE -H 'Authorization:
   Basic OnB3'` (check `fetch -d @file` sends Content-Length, `doc/user/apps/shell/fetch.md`)
   upload a file, `cmp` it; replace it (204); PUT under `/sys` → 403; PUT to a missing folder →
   409; MKCOL (201, again 405); MOVE a file (201; target exists → 412); MOVE a folder into itself
   → 409; DELETE a folder with three levels and files → 204, gone; DELETE missing → 404; PUT
   without auth → 401 and no file created; no `.part` left behind (`ls`). A dropped upload
   (`nc` sends a head with Content-Length 1000 and 10 bytes, then closes): old file unchanged,
   no `.part`. Update COVERAGE.
6. Docs: `doc/user/apps/shell/httpd.md`: the methods with curl examples (`curl -u :pw -T f
   http://IP/sd/`, `-X DELETE`, `-X MKCOL`, `-X MOVE -H "Destination: /sd/new"`), the statuses,
   the `.part` file, no chunked upload; a "From the PC" section for `ace-upload.sh` with its
   environment variables. `doc/internals/build.md` or wherever `kernel/tools/` scripts are
   listed (grep `screenshot.py` in `doc/`): add the script.

## Tests
- `make test` (Destination parsing, `httpd_remove_tree`); `BOARD_TEST_ARGS="httpd" make board-test`.
- By hand from this Pi (on the same LAN as the board's Wi-Fi): `ace-upload.sh` with one file,
  three files to a folder, a name with a space and an accent, a wrong password (curl's 401 error,
  exit 1), a 2 MB file (checks 100-continue; compare checksums with a GET). Record in COVERAGE
  "Checks by hand".

## Open
Nothing.
