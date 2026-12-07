# Plan: task 8.17, Lua `ssl` module (a LuaSec-compatible subset)

Planned 2026-12-06 with Andre. A fresh session develops it: read this file,
the "TLS (8.11)" section of `.claude/modules/kernel/networking.md` (and its
"Network programs" LuaSocket entry), `.claude/modules/apps/interpreter.md`'s
LuaSocket entry, and the LuaSocket rules in `kernel/main/rom.cmake`; follow
the steps; ask Andre before departing from them. When done, delete this file
in the same commit (decisions and open questions go in the commit message, as
usual) and mark 8.17 implemented in `TASKS.md`.

**Needs 8.11 (TLS for programs, `.claude/plans/tls.md` while not developed)
and 8.13 (LuaSocket, done) first.** Everything here sits on `<ace/tls.h>` as
8.11 builds it: `ace_tls_start(fd, &opts, err, errlen)` upgrades a connected
TCP socket in place (blocking handshake that honors `SO_RCVTIMEO`/
`SO_SNDTIMEO`), afterwards plain `read`/`write`/`poll`/`close` carry the
decrypted stream, and `poll` reports readable when mbedTLS holds decrypted
bytes. If 8.11 lands with a different interface, adapt this plan's C core
and tell Andre.

## Goal

Lua programs get `require "ssl"` and `require "ssl.https"` with the parts of
LuaSec's client API that our kernel TLS can back. LuaSocket's `socket.http`
already sends `https://` URLs to `require("ssl.https").tcp`
(`programs/luasocket/http.lua`, `SCHEMES.https`), so once the module exists
`http.request("https://...")` works with no change to LuaSocket.

## Decisions taken (Andre's choices, 2026-12-06)

1. **Thin C core plus Lua.** `ssl/core.so` only starts TLS on an fd and
   reads the session info (`ace_tls_start`, `ace_tls_info`). `ssl.lua` builds
   a LuaSec-shaped connection object that **wraps the LuaSocket TCP object**
   and hands its I/O methods to it: kernel TLS is invisible on the fd, so
   LuaSocket's buffering, patterns, timeouts and `select` serve TLS as they
   are. No own C connection object, no second copy of LuaSocket's buffer.
2. **The subset:**
   - module: `ssl.newcontext(params)`, `ssl.wrap(sock, params_or_ctx)`,
     `_VERSION`, `_COPYRIGHT`.
   - connection: `sni(name)`, `dohandshake()`, `send`, `receive`,
     `settimeout`, `close`, `getfd`, `dirty`, `getstats`, `info([field])`
     (protocol and cipher), `getpeercertificate()` (an object with
     `subject()`, `issuer()`, `notafter()`), `getpeerverification()`.
   - `ssl.https`: `request(url [, body])`, `tcp(params)`, `PORT`, `TIMEOUT`.
   - params: `mode` (`"client"` only), `protocol`, `verify`, `cafile`,
     `options` (accepted, ignored); other keys ignored, as LuaSec ignores
     unknown ones.
   - Not provided (no stubs): server mode, client certificates (`key`,
     `certificate`, `password`, `certificates`), `capath`, ALPN, DANE, PSK,
     `ssl.loadcertificate`, `ssl.config`, the `*_system_ca` calls,
     `want`, `setstats`, chains, local certificates, `getsniname`,
     `getfinished`, `exportkeyingmaterial`, certificate PEM/digest/serial/
     extensions/pubkey.
3. **Verify by default** (unlike LuaSec, whose default and whose
   `ssl.https` both skip the check): a missing `verify` means `"peer"`,
   against the kernel's built-in bundle or `cafile`. `verify = "none"` (also
   inside a list, e.g. `{"none"}`) opts out (`ACE_TLS_NO_VERIFY`). Same as
   `fetch`.
4. **`ssl.https` is our own file** (no LuaSec code copied, no new
   dependency), same API as LuaSec's, but **redirects are allowed**:
   `socket.http` follows them as for http (it already refuses an https→http
   downgrade). Proxies are refused like LuaSec (`"proxy not supported"`).
5. **Handshake timeout:** `dohandshake` copies the connection's timeout (the
   last `settimeout` value, any mode) into `SO_RCVTIMEO` and `SO_SNDTIMEO`
   for the handshake and clears them afterwards; expiry returns
   `nil, "timeout"`. With no timeout (nil, negative) or 0 it blocks until
   done. It never returns `"wantread"`/`"wantwrite"`: callers' LuaSec-style
   retry loops still work, they just don't loop.
6. **`protocol`, loose:** `"any"`, `"sslv23"`, `"tlsv1_2"`, `"tlsv1_3"` are
   accepted and all mean "TLS 1.2 or 1.3, whichever the server picks";
   `"tlsv1"`, `"tlsv1_1"`, `"sslv3"` (or anything else) give
   `nil, "protocol X not supported"`. A missing `protocol` is accepted too
   (LuaSec requires it; we don't need it). No kernel change. Documented as a
   difference from LuaSec.
7. **Layout:** sources in `programs/luassl/` (`ssl_core.c`, `ssl.lua`,
   `https.lua`); installed as `/sys/lualib/ssl.lua`, `/sys/lualib/ssl/core.so`,
   `/sys/lualib/ssl/https.lua` (LuaSec's layout); build rules in `rom.cmake`
   next to LuaSocket's, `luassl` added to `rom_skip`.
8. **Tests:** a loopback check script `/sys/tests/luasec.lua` with
   `test/board/luasec.t`, plus Lua cases in 8.11's `test/board/test_tls.py`
   against the Pi's TLS server.

## Behavior (Claude's choices)

### `ssl/core.so` (`programs/luassl/ssl_core.c`)

Two functions, plain arguments, no objects:
- `core.start(fd, host_or_nil, cafile_or_nil, noverify_bool, timeout_or_nil)`
  → `true`, or `nil, message`. Sets `SO_RCVTIMEO`/`SO_SNDTIMEO` from
  `timeout` (seconds, fractional) when > 0, calls `ace_tls_start`, then sets
  both back to 0, on success and on failure. Message: the kernel's `err`
  text when it gave one, else a text per errno: `ETIMEDOUT` → `"timeout"`
  (exactly, LuaSocket's word), `ENOTCONN` → `"socket not connected"`,
  `EALREADY` → `"already TLS"`, `ENFILE` → `"too many TLS sessions"`,
  `EINTR` → `"interrupted"`, otherwise `strerror(errno)`.
- `core.info(fd)` → a table `{protocol=, cipher=, subject=, issuer=,
  notafter=, verified=}` (notafter an integer `time_t`), or `nil, message`.

Built with `ace_lua_module` like LuaSocket's `core`. Keep it under ~100 lines.

### `ssl.lua`

- `newcontext(params)`: validates and returns a context table
  `{mode="client", noverify=bool, cafile=str|nil}`, or `nil, message`:
  `mode` missing or not `"client"` → `"server mode not supported"` (for
  `"server"`) / `"invalid mode"`; bad `protocol` (decision 6); `verify` a
  string or list of `"none"`, `"peer"`, `"client_once"`,
  `"fail_if_no_peer_cert"` (the last two are server-side: accepted, mean
  peer) and anything else → `"invalid verify option X"`; `cafile` not a
  string → error; `key`/`certificate`/`certificates` given →
  `"client certificates not supported"`. `mode` missing: LuaSec errors; we
  error too (`"invalid mode"`), to keep scripts portable.
- `wrap(sock, p)`: `p` a context (from `newcontext`, recognised by a private
  marker) or a params table (passed to `newcontext`). `sock` must be a
  LuaSocket TCP client object (`tostring` starts with `tcp{client}`), else
  `nil, "not a connected TCP socket"` (unconnected `tcp{master}` included).
  Returns a connection object (a table with a metatable, `tostring` →
  `"SSL connection: 0x..."` like LuaSec). Unlike LuaSec it does not
  invalidate `sock` (LuaSec calls `sock:setfd(-1)`): the connection holds it,
  and closing either closes the fd. `p.host`, if given, is the default SNI
  name (LuaSec's automatic hostname check).
- `conn:sni(name)`: stores the hostname (sent as SNI and checked against the
  certificate). Returns nothing.
- `conn:dohandshake()`: hostname = `sni` name, else `p.host`; with
  verification on and no hostname → `nil, "hostname needed to verify the
  certificate (call sni)"` without touching the fd. Otherwise
  `core.start(sock:getfd(), ...)`. Returns `true` or `nil, message`
  (LuaSec's wiki says `false`; its code returns `nil`; we return `nil`). A
  second call after success → `true` (no error, like LuaSec). After a failed
  handshake the fd is still plain TCP; the caller closes it.
- `send`, `receive`, `settimeout`, `close`, `getfd`, `dirty`, `getstats`:
  call the same method of `sock` with the same arguments, return its results.
  `settimeout` also records the value for `dohandshake`. `send`/`receive`
  before a successful handshake → `nil, "handshake not done"` (no plaintext
  leaks onto a socket meant to be TLS). `close` closes `sock` (the kernel
  sends `close_notify`) and returns 1.
- `conn:info([field])`: from `core.info`: `{protocol="TLSv1.3",
  cipher="TLS_AES_128_GCM_SHA256"}` (only these two: LuaSec's `bits`, `key`,
  ... come from OpenSSL's cipher string and are absent); with a field name,
  that field. Before the handshake → `nil`.
- `conn:getpeercertificate([n])`: `n` 1 or absent → an object with
  `subject()`, `issuer()`, `notafter()`; any other `n` → `nil` (we only know
  the peer's own certificate). `subject()`/`issuer()` return LuaSec's shape,
  a list of `{oid=, name=, value=}` entries parsed from the kernel's DN text
  (`"CN=example.com, O=..."` → `{ {name="CN", value="example.com"}, ... }`,
  `oid` left nil); `notafter()` returns a string `"YYYY-MM-DD HH:MM:SS GMT"`
  (LuaSec returns OpenSSL's `"Mon DD HH:MM:SS YYYY GMT"`; pick that format
  if easy, it is what LuaSec scripts parse). Before the handshake → `nil`.
- `conn:getpeerverification()`: `true` when the kernel verified the
  certificate; `false, {"certificate not verified (verify none)"}` with
  `verify = "none"`. Before the handshake → `nil`.
- `_VERSION = "1.3.2"` (the LuaSec version whose API we follow; scripts
  compare it), `_COPYRIGHT` says it's Ace of Clubs' subset.

### `ssl/https.lua`

LuaSec's shape, our own code:
- `PORT = 443`, `TIMEOUT = 60`.
- `tcp(params)` → a create function for `socket.http`. Defaults for missing
  TLS keys: `mode = "client"`, `protocol = "any"`, verification on.
  TLS params (`verify`, `cafile`, `protocol`, `options`) come from the
  request table, as in LuaSec. The created object wraps `socket.tcp()`:
  `settimeout` always uses `TIMEOUT` (as LuaSec); `connect(host, port)`
  connects, wraps, `sni(host)` (IPv6 brackets stripped), `settimeout(TIMEOUT)`,
  `dohandshake()`, all through `socket.try`; then the connection's methods
  are exposed on the object (LuaSec's `reg`).
- `request(url [, body])`: as `socket.http.request`, with the URL's default
  port 443; string form returns `body, code, headers, status`, table form
  the raw results. `http.PROXY` or `url.proxy` → `nil, "proxy not supported"`.
  A table's own `create` → refused like LuaSec (`"create function not
  permitted"`). Redirects: left to `socket.http` (decision 4). Note: on a
  scheme-changing redirect (http → https) `socket.http` resets `create` and
  calls `SCHEMES.https.create` with the new request table, so the original
  table's `cafile`/`verify` don't carry over (defaults apply); record that
  in `networking.md`.

### Build and install

- `kernel/main/rom.cmake`: `luassl` in `rom_skip`; `ace_lua_module(core
  NO_TARGET OUTPUT_DIR "${program_dir}/luassl/ssl" SOURCES .../ssl_core.c)`;
  files `lualib/ssl.lua`, `lualib/ssl/core.so`, `lualib/ssl/https.lua` added
  to the embedded list (the `luasocket_files` loop: generalize it into one
  list for both, or a second list; keep it plain).
- `<ace/tls.h>` is already in the SDK after 8.11; nothing new in
  `symbols.txt`.

## Steps

1. `ssl_core.c` and the rom.cmake rules; build; `ls /sys/lualib/ssl` on the
   board.
2. `ssl.lua` (newcontext, wrap, connection methods, DN parsing in a small
   local function).
3. `https.lua`.
4. `/sys/tests/luasec.lua` (`programs/tests/luasec.lua`) and
   `test/board/luasec.t`; iterate with `BOARD_TEST_ARGS="luasec"`.
5. Lua cases in `test/board/test_tls.py`.
6. Docs: `networking.md` "Network programs" (or the TLS section): the Lua
   `ssl` entry with the differences from LuaSec (verify default, loose
   protocol, no wantread, redirects allowed, `wrap` keeps `sock`, the
   scheme-change redirect note), sizes; `interpreter.md` a line next to
   LuaSocket; `COVERAGE.md` and `test/board/README.md` entries.
7. By hand over Wi-Fi (below), full battery once with Wi-Fi up, commit with
   `Decisions:`/`Open questions:`, push, remove the lock, delete this plan,
   check 8.17.

## Tests

`/sys/tests/luasec.lua` (prints failures and "N passed, M failed", exit 1 on
failure, like `luasocket.lua`), loopback only:
- `require "ssl"`, `require "ssl.https"`; `_VERSION`.
- `newcontext`: `mode="server"` → "server mode not supported"; no mode →
  error; `protocol="tlsv1"` → error; `"tlsv1_2"`, `"tlsv1_3"`, `"any"`,
  `"sslv23"`, absent → ok; `verify="bogus"` → error; `verify={"none"}` → ok;
  `key="k.pem"` → error; unknown key → ignored.
- `wrap`: a number, a `tcp{master}` (unconnected) → error; a connected
  loopback client → a connection; `tostring` starts with `SSL connection`.
- Before the handshake: `send`/`receive` → "handshake not done"; `info`,
  `getpeercertificate`, `getpeerverification` → nil.
- `dohandshake` with verification and no `sni` → the hostname message, and
  the socket still works as plain TCP afterwards (send a line, the server
  echoes it).
- Against a plain-text loopback server (a second `lua luasec.lua server PORT`
  that answers with an HTTP line, as `luasocket.lua server` does), with
  `verify="none"`: `dohandshake` → `nil` and a non-empty message.
- Against a silent loopback server (accepts and says nothing), `settimeout(1)`:
  `dohandshake` → `nil, "timeout"` within ~1–2 s. Then the timeouts are
  cleared: on that same socket, `settimeout(3)` and a plain `receive` from
  the silent server return `"timeout"` after ~3 s, not ~1 s (a leftover
  `SO_RCVTIMEO` of 1 s would make it fail early).
- `https.request{url=..., proxy="http://x"}` → "proxy not supported";
  `create=` given → refused.
- `socket.http.request("https://127.0.0.1:PORT/")` against the plain-text
  server → fails with a TLS message (proves the `SCHEMES.https` route loads
  our `ssl.https`).

`test/board/luasec.t`: the layout (`ls /sys/lualib/ssl`), then
`lua /sys/tests/luasec.lua` → `N passed, 0 failed`.

`test/board/test_tls.py` (8.11's Pi TLS server and test CA; same skip rule),
Lua cases through `lua -e` or a `luasec.lua` mode (`luasec.lua get URL
[cafile]` printing code and the first body line, plus info):
- `https.request{url="https://PI:PORT/", cafile="ca.pem"}` → the body, 200.
- Without `cafile` → nil and the unknown-CA text.
- `verify="none"` → the body.
- Wrong-name certificate → the "another host" text.
- `info()` → `TLSv1.3`; `getpeercertificate():subject()` has the CN;
  `getpeerverification()` → true (with cafile).
- The 1.2-only server with `protocol="tlsv1_2"` → the body.

By hand over Wi-Fi, not in the battery: `lua /sys/tests/luasocket.lua get
https://example.com/` (the existing `get` mode, now over TLS);
`https.request("https://expired.badssl.com/")` fails with its reason;
`http.request("http://github.com/")` follows the redirect to https;
a LuaSec-style raw client (wrap, sni, dohandshake, send a GET, receive
`"*a"`) against example.com; `ssl/core.so` size and Lua memory during a
request.

## Left open

- No server mode, client certificates, ALPN, DANE, PSK or full certificate
  objects: they need more from `<ace/tls.h>` first.
- `dohandshake` never returns `"wantread"`/`"wantwrite"`: an event-driven Lua
  program can't overlap a handshake with other work (follows 8.11's blocking
  handshake).
- `protocol = "tlsv1_2"` doesn't pin the version (decision 6); if exact
  pinning is ever needed it is a flag in `<ace/tls.h>`.
- A scheme-changing redirect loses the request's `cafile`/`verify` (socket.http
  behavior).
