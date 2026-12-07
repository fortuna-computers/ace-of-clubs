# Plan: task 8.11, TLS for programs (and HTTPS in `fetch`)

Planned 2026-12-06 with Andre. A fresh session develops it: read this file,
`.claude/modules/kernel/networking.md`, the socket parts of `files.md` and
`syscalls.md` ("Adding a call"); follow the steps; ask Andre before departing
from them. When done, delete this file in the same commit (decisions and open
questions go in the commit message, as usual) and mark 8.11 implemented in
`TASKS.md`.

**Needs 8.8 (sockets), 8.4 (`nc`) and 8.5 (`fetch`) developed first**
(`.claude/plans/sockets.md`, `netutils.md`, `fetch.md` while they are not).
This plan builds on 8.8's socket file kind (`kernel/file/file_sock.c`, its
`wait_for`/attempt loop) and on `fetch`'s `conn_send`/`conn_recv` layer.
Also 8.2's `wifi` command for the board tests (or `/sys/tests/wifitest`).

## Goal

Programs get TLS clients through the kernel: a program connects a TCP socket
as usual, then upgrades that fd to TLS in place with `ace_tls_start`; from
then on `read`/`write`/`send`/`recv`/`poll`/`close` carry the encrypted
stream. The kernel runs ESP-IDF's mbedTLS (no new dependency), checks the
server's certificate against ESP-IDF's CA bundle in flash, and owns each
session (freed on close or when the process ends). `fetch` gains `https://`.

## Decisions taken (Andre's choices, 2026-12-06)

1. **TLS in the kernel, as part of the socket file kind** (not mbedTLS in an
   SDK library, not mbedTLS's own functions exported). Why: small programs,
   one CA bundle in flash, and the ABI rule "a process owns what it gets":
   the session is a kernel object tied to the fd, freed with it. mbedTLS's
   API and config stay out of the ABI.
2. **Certificates verified by default** against the full ESP-IDF bundle
   (`CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_DEFAULT_FULL`, Mozilla's 142 roots,
   ~65 KB of flash), hostname and dates included. A flag skips verification
   (fetch `-k`). A program may give a PEM file of its own CAs, which then
   **replaces** the bundle for that connection (curl's `--cacert` meaning).
3. **The interface, `<ace/tls.h>`:**
   ```c
   #define ACE_TLS_NO_VERIFY 0x1      // skip the certificate check (-k)

   typedef struct {
       const char *hostname;   // sent as SNI and checked against the
                               //   certificate; NULL only with NO_VERIFY
       const char *ca_file;    // PEM file of trusted CAs; NULL = the
                               //   built-in bundle
       unsigned flags;
   } ace_tls_opts_t;

   // Upgrade connected TCP socket fd to TLS, in place: blocks through the
   // handshake (Ctrl-C and kill still reach it). On failure fd is still a
   // plain socket, and err (may be NULL) gets a one-line reason, e.g.
   // "certificate has expired". Returns 0 or -1 with errno.
   int ace_tls_start(int fd, const ace_tls_opts_t *opts,
                     char *err, size_t errlen);

   typedef struct {
       char version[16];       // "TLSv1.3"
       char cipher[64];        // the suite's name
       char subject[128];      // the peer certificate's subject DN
       char issuer[128];       // and issuer DN
       int64_t not_after;      // its expiry, as time_t
       bool verified;          // false with ACE_TLS_NO_VERIFY
   } ace_tls_info_t;

   // The session's details, for -v style output.
   int ace_tls_info(int fd, ace_tls_info_t *info);
   ```
   errno for `ace_tls_start`: `EBADF`; `ENOTSOCK` (not a socket); `EINVAL`
   (opts NULL, hostname NULL without NO_VERIFY, not a TCP socket);
   `ENOTCONN`; `EALREADY` (already TLS); `ENFILE` (8 sessions open);
   `ENOENT`/`EACCES`/`EIO` (ca_file can't be read; err names the file);
   `ECONNABORTED` (handshake or verification failed; err says why);
   `ENOMEM`; `EINTR`. `ace_tls_info`: `EBADF`, `EINVAL` (not a TLS fd, or
   info NULL). Errors are written in the header like `<ace/wifi.h>`'s.
4. **TLS 1.2 and 1.3** (`CONFIG_MBEDTLS_SSL_PROTO_TLS1_3=y`; 1.2 is on by
   default). Client side only.
5. **At most 8 TLS sessions at once**, system-wide (`ENFILE` beyond). Each
   holds ~45 KB of kernel memory in PSRAM.
6. **fetch:** `https://` (default port 443), `-k` (no verification) and
   `--cacert FILE` (the first long option in fetch), as curl.
7. **Lua is not in 8.11.** A LuaSec-compatible `ssl` module is a new task,
   8.17 (needs 8.11 and 8.13).
8. **Board tests: loopback in a `.t` file, plus a `test_tls.py` file whose
   harness runs a TLS server on the Pi** (Python's built-in `ssl` module),
   with real handshakes when the board is on Wi-Fi; it skips itself
   otherwise.

## Behavior (Claude's choices)

### Kernel

- **Modules (the 8.8 split):** `kernel/net/net_tls.c` wraps mbedTLS
  (declared in `kernel/net.h`; nothing outside `net/` includes mbedTLS
  headers): session create/handshake step/read/write/close-notify/free, the
  bundle, the error texts, the info. `kernel/file/file_sock.c` gets an
  optional session pointer in its socket file: `file_sock_tls_start(f, ...)`
  (declared in `kernel/file.h`) does the handshake through `wait_for`, and
  `sock_read`/`sock_write`/`file_sock_send`/`file_sock_recv` go through the
  session when it is set. `kernel/proc/proc_tls.c` holds `ace_tls_start` and
  `ace_tls_info` (copying into the ABI types, as `proc_ace_wifi.c` does).
- **mbedTLS 4.1.1 is PSA-based**: `psa_crypto_init()` once at boot (in
  `net_init`, or lazily under a lock on the first session), no ctr_drbg;
  check IDF's `components/mbedtls` examples (`esp-tls`) for the 4.x calls.
  BIO callbacks call lwIP `send`/`recv` on the (already non-blocking) socket
  and map `EWOULDBLOCK` to `MBEDTLS_ERR_SSL_WANT_READ/WRITE`; the attempts
  in `file_sock.c` map those back to `-EAGAIN`, so the existing wait loop
  (10 ms steps, `proc_io_check`) serves the handshake, reads and writes.
- **The handshake always blocks**, even with `O_NONBLOCK` (simpler, and
  every caller wants it done). The socket's `SO_RCVTIMEO`/`SO_SNDTIMEO`
  apply to it (timeout → `ETIMEDOUT`, err "handshake timed out").
- **After the handshake** reads and writes honor `O_NONBLOCK` and the
  timeouts as plain sockets do. `send`/`recv` flags: `MSG_DONTWAIT` and
  `MSG_NOSIGNAL` are honored; `MSG_PEEK`, `MSG_OOB`, `MSG_WAITALL` give
  `EOPNOTSUPP`; `sendto`/`recvfrom` with an address give `EISCONN`;
  `sendmsg`/`recvmsg` give `EOPNOTSUPP` on a TLS fd. A `close_notify` from
  the peer reads as end of file (0); a TCP close without it also reads as
  0 (servers commonly skip it; truncation is the HTTP layer's job).
- **poll:** readable when mbedTLS holds decrypted bytes
  (`mbedtls_ssl_get_bytes_avail`) or the socket is readable; writable as the
  socket. A readable socket may hold only part of a record, so a
  non-blocking read can still give `EAGAIN`, which POSIX allows.
- **close / process end:** send `close_notify` (one non-blocking try, no
  waiting), free the session, close the socket. `shutdown(SHUT_WR)` on a
  TLS fd sends `close_notify` first. `dup`ed fds and spawn's stdio share the
  file, so they share the session, as they share the socket.
- **Memory:** mbedTLS allocations in PSRAM
  (`CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y`, in `sdkconfig.defaults`). This is
  global, so Wi-Fi's WPA code also allocates there: measure internal RAM
  and check that Wi-Fi still joins (wifitest, or a real network). If WPA
  misbehaves, ask Andre before switching to the default allocator.
  Default 16 KB in / 4 KB out buffers; record the measured per-session size
  (`mem` in kshell or `heap_caps_get_free_size` before/after) in
  `networking.md`.
- **Limit:** a counter in `net_tls.c` under a lock; the 9th gives `ENFILE`.
- **Bundle:** `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE=y`, `_DEFAULT_FULL`;
  `esp_crt_bundle_attach` on each session's config unless `ca_file` is
  given, then `mbedtls_x509_crt_parse_file` into the session (path resolved
  like any program path: the kernel's path calls, relative to the process's
  cwd; read through our VFS).
- **SNI** is always sent when a hostname is given (also with NO_VERIFY).
  Hostname check: `mbedtls_ssl_set_hostname` (IP addresses match the
  certificate's IP SAN).
- **Error texts** (`err`), short and specific, from a table mapping mbedTLS
  error codes and verify flags (`MBEDTLS_X509_BADCERT_*`) to text:
  "certificate has expired", "certificate not yet valid", "certificate is
  for another host", "unknown certificate authority", "handshake failed:
  server sent alert N", "connection closed during handshake", "no shared
  protocol or cipher", "CA file: ...". If the dates check fails and the
  clock reads before the firmware's build date, the text says "system clock
  not set (date reads YYYY-MM-DD)" instead. The table is pure: host-tested.
- **Logging:** one debug-console line per handshake (host, version, cipher,
  verified or the reason), as the other modules log at their boundary.

### fetch

- `https://` accepted; default port 443 (Host header omits `:443`).
  Redirects between http and https just work under `-L`.
- After connect, `ace_tls_start` with the URL's host (brackets stripped for
  IPv6), `ca_file` from `--cacert`, `ACE_TLS_NO_VERIFY` with `-k`.
  `conn_send`/`conn_recv` stay as they are (the fd is the same).
- Failure: `fetch: HOST: TLS: <err>`, exit 1 (e.g. `fetch: example.com: TLS:
  certificate has expired`). The next address of `getaddrinfo` is not tried
  after a TLS failure (only connect failures move on).
- `-v` adds, after `* Connected to ...`:
  `* TLS: TLSv1.3, TLS_AES_128_GCM_SHA256`,
  `* Certificate: <subject>, issued by <issuer>, expires YYYY-MM-DD`,
  and `* Certificate not verified (-k)` with `-k`.
- `--cacert FILE` and `--cacert=FILE` both accepted; a missing argument or
  any other `--` option is a usage error (exit 2). `-k`/`--cacert` with an
  `http` URL are ignored. The usage line gains `[-k] [--cacert file]`.
- `https is not supported yet` goes away; the host test that refused
  `https` now expects it parsed with port 443.

### SDK

- `sdk/include/ace/tls.h` (above); `sdk/symbols.txt` gains `ace_tls_start`
  and `ace_tls_info` in a TLS area; `sdk/README.md`'s list of `<ace/AREA.h>`
  gains `tls`; `syscalls.md`'s ABI types list gains `ace_tls_opts_t`,
  `ace_tls_info_t`.

## Steps

1. Config: `sdkconfig.defaults` (TLS 1.3, bundle full, external mem alloc).
   Build; note the image size change and the boot's internal RAM line.
2. `net_tls.c` with the error table apart (`net_tls_err.c`, host test
   `test_net_tls_err` in `kernel/Makefile`'s `test`, like `test_net_policy`).
3. `file_sock.c` hook-up, `proc_tls.c`, `<ace/tls.h>`, `symbols.txt`.
4. `/sys/tests/tlstest` (`programs/tests/tlstest/`): checks for every errno
   case of decision 3 that needs no server (bad fd, a pipe fd → ENOTSOCK, a
   UDP socket → EINVAL, an unconnected TCP socket → ENOTCONN, NULL hostname,
   `ace_tls_info` on a plain socket), and a handshake against a plain-text
   loopback server → ECONNABORTED with a non-empty err. ENFILE needs 8 live
   sessions and a process has at most 8 threads, so it takes modes driven from `tls.t`: `tlstest listen PORT` (accepts any
   number of connections and stays silent), `tlstest hold PORT N` (N threads,
   each blocked in a handshake against it), `tlstest enfile PORT` (one more
   handshake: prints whether it got ENFILE). Plus a manual mode
   `tlstest get HOST [PORT] [-k] [--cacert F]` that connects, prints the
   info and the first line of an HTTP GET (for the by-hand checks).
5. `fetch`: options, https, `-v` lines; host tests updated.
6. Board: `test/board/tls.t` (loopback, below), `test/board/test_tls.py`
   (Pi server, below), fixtures, `COVERAGE.md` and `test/board/README.md`
   entries.
7. Docs: a "TLS (8.11)" section in `networking.md` (interface, memory
   measured, bundle, limits); `syscalls.md` as above.
8. By hand on a real network (below), then the full battery once (with
   Wi-Fi up, so `test_tls.py` runs), commit with `Decisions:`/`Open
   questions:`, push, remove the lock, delete this plan, check 8.11.

## Tests

Host (`make test`):
- `test_net_tls_err`: each mapped mbedTLS code and verify flag gives its
  text; several verify flags at once give one text, in this order: unknown CA
  (nothing else about an untrusted certificate matters), then another host,
  then the dates; the
  "clock not set" case; an unknown code gives "TLS error -0xNNNN".
- fetch's `test_url` (https, port 443, `https://[::1]/`) and
  `test_fetch_args` (`-k`, `--cacert F`, `--cacert=F`, `--cacert` with no
  argument, `--bogus`).

Board, `test/board/tls.t` (no Wi-Fi):
- `/sys/tests/tlstest` → all checks pass, `? 0`.
- ENFILE: `tlstest listen 8444 &`, `tlstest hold 8444 4 &` twice, then
  `tlstest enfile 8444` → ENFILE; kill the two holds; `tlstest enfile 8444`
  → no ENFILE (`enfile` sets a 2 s `SO_RCVTIMEO`, so against the silent
  listener it ends with ETIMEDOUT); kill the listener.
- `fetch https://127.0.0.1:8443/` against `nc -l 8443 < R` (R a plain HTTP
  reply) → `fetch: 127.0.0.1: TLS: ...`, `? 1`.
- `fetch --cacert` → `? 2`; `fetch --bogus https://x/` → `? 2`;
  `fetch --cacert /nonexistent https://127.0.0.1:8443/` against a listener
  → the CA file error, `? 1`.

Board, `test/board/test_tls.py` (Pi TLS server; skipped with `run.Skip`
unless the board reports Wi-Fi connected and the Pi's LAN address is
reachable from it):
- Fixtures in `test/board/tls/`: a test CA (key and cert, 100 years,
  committed). At the start of the file the harness makes server
  certificates signed by it with the `openssl` CLI (already on the Pi):
  one for the Pi's current LAN IP (IP SAN), one for another name
  (`wrong.test`), one expired (OpenSSL 3's `x509 -not_before/-not_after`,
  or `openssl ca` with past dates). The CA cert is copied to the board
  (`/sd/...` via a `printf`/heredoc-free method the other tests use, or
  `fetch` from a Pi HTTP server) as `ca.pem`.
- A Python `ssl` server thread per case, answering one HTTP request with a
  fixed body (TLS 1.3 and a 1.2-only variant, `ssl.TLSVersion`).
- Cases: `fetch --cacert ca.pem https://PI:PORT/` → body, `? 0`;
  without `--cacert` → unknown CA, `? 1`; with `-k` → body, `? 0`;
  wrong-name cert → "another host", `? 1`; expired → "expired", `? 1`;
  1.2-only server → body; `-v` shows `* TLS: TLSv1.3` and the subject;
  a 256 KB body `cmp`s equal with `-o`. (ENFILE is `tlstest`'s, in
  `tls.t`.)

By hand on a real network, not in the battery: `fetch https://example.com`;
`fetch -I https://www.google.com`; `fetch https://expired.badssl.com/`,
`https://wrong.host.badssl.com/`, `https://self-signed.badssl.com/` (each
fails with its reason, passes with `-k`); `fetch -L
http://github.com` (http → https redirect); a few MB to `/sd` with `-O`
(rate vs plain HTTP; `ps`/`mem` during it); Ctrl-C mid-handshake and
mid-download; the clock set to 2000 in kshell then an https fetch (the
"clock not set" text).

## Left open

- No TLS servers (with 8.6/8.7 if ever), no client certificates, no
  session resumption, no ALPN (HTTP/2 not planned), no certificate pinning.
- No way to update the CA bundle without a firmware build; a `/sd` bundle
  file overriding the built-in one could come later.
- TLS memory is the kernel's, not counted in the process's `ps` memory.
- The handshake ignores `O_NONBLOCK`; a non-blocking handshake API can be
  added if an event-driven program needs it.
- Lua: task 8.17 (`ssl` module, LuaSec subset over `<ace/tls.h>`).
- SSH (8.12) needs crypto primitives, not TLS: how programs get them is
  decided at that task.
