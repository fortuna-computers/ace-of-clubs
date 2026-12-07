# Plan: task 8.13, Lua `socket` module (LuaSocket)

Planned 2026-12-06 with Andre. A fresh session develops it: read this file,
`.claude/modules/apps/interpreter.md`, `.claude/modules/kernel/networking.md`
(its "Sockets" section, written by 8.8) and `syscalls.md`; follow the steps;
ask Andre before departing from them. When done, delete this file in the same
commit (decisions and open questions go in the commit message, as usual) and
mark 8.13 implemented in `TASKS.md`.

**Needs 8.8 (sockets) committed first.** If `.claude/plans/sockets.md` still
exists, 8.8 isn't done: stop and tell Andre.

## Goal

`require "socket"` works in `lua` as on any Unix: LuaSocket's C core
(`socket.core`, `mime.core`) on top of 8.8's BSD sockets, and all of
upstream's pure-Lua modules (`socket.http`, `socket.url`, ...), installed in
`/sys/lualib/` in LuaSocket's standard layout, so existing Lua code and
tutorials run unchanged.

Already settled before this plan (DECISIONS 2026-12-06 "Lua sockets are
LuaSocket (8.13)"): port LuaSocket (MIT), approved as a dependency; not our own
module, not socket calls in `posix`.

## Decisions taken (Andre's choices, 2026-12-06)

1. **Layout: the sbase pattern.** Upstream's `src/` goes into
   `programs/luasocket/` **unchanged** (plus its `LICENSE`). Everything we
   need is in `programs/luasocket-port/`: a header forced into every
   LuaSocket C file (`-include`, as `programs/lua/lua_ace.h` does for Lua) and
   the shims of decision 2. Both folders go in `rom_skip` in
   `kernel/main/rom.cmake`. New rules there (like `rom_sbase_tool`) build the
   C modules and install the Lua files in the standard layout:
   ```
   /sys/lualib/socket.lua   ltn12.lua   mime.lua
   /sys/lualib/socket/core.so
   /sys/lualib/socket/http.lua  url.lua  headers.lua  tp.lua  ftp.lua  smtp.lua
   /sys/lualib/mbox.lua
   /sys/lualib/mime/core.so
   ```
   (Use upstream's own makefile's install names; `mbox.lua` goes where its
   makefile puts it.) Lua's existing paths already find them:
   `socket.core` → `/sys/lualib/socket/core.so` through `package.cpath`'s
   `/sys/lualib/?.so`; `socket.http` → `/sys/lualib/socket/http.lua`.
   Upgrading LuaSocket = copying the new `src/` over.
2. **Missing libc calls: the kernel exports three real ones.** LuaSocket
   needs calls `sdk/symbols.txt` doesn't have. Export, as standard calls:
   - `gettimeofday` (wall clock, from the same source as `clock_gettime`;
     `tz` ignored, may be NULL).
   - `nanosleep`: Ctrl-C and kill stop it at once, like `sleep`/`usleep`
     (`killable_sleep` in `kernel/proc/proc_libc.c`; `proc_thrd_sleep` in
     `proc_c11.c` is the same shape); `EINVAL` on a bad `tv_nsec`;
     `remaining` filled with 0 when given.
   - `gethostname`: the host name the network uses, i.e. the `wifi.hostname`
     setting with `net_wifi.c`'s default (`NET_HOSTNAME_DEFAULT`) when unset
     or empty. Don't duplicate that rule: move it into one function in
     `kernel/net/` (declared in `net.h`) that both `net_wifi.c` and the
     export call. Too small a buffer: `ENAMETOOLONG`. No `sethostname`.
     Put it with 8.8's resolver calls (`proc_netdb.c`).
   Add their prototypes to the SDK headers if newlib's don't already declare
   them (`<sys/time.h>`, `<time.h>`, `<unistd.h>`: check).
   **Shims in `luasocket-port/`** (no ABI change) for what lwIP can't do:
   `gethostbyaddr` (always NULL, `h_errno` = `HOST_NOT_FOUND`: lwIP has no
   reverse DNS) and `hstrerror`. If `h_errno` isn't something 8.8's
   `<netdb.h>` provides, the shim keeps its own. Mark every shim and every
   forced-header line with a comment saying why.
3. **All of upstream's Lua modules ship** (unchanged): `socket`, `ltn12`,
   `mime`, `socket.http`, `.url`, `.headers`, `.tp`, `.ftp`, `.smtp`, `mbox`.
   FTP/SMTP are not tested beyond loading.
4. **Version: LuaSocket 3.1.0**, the release tarball from
   `github.com/lunarmodules/luasocket` (tag `v3.1.0`). Record its sha256 in
   `interpreter.md`, as for Lua. It targets Lua 5.1–5.4: fixes for 5.5 go in
   the forced header if at all possible, never in upstream's files; if one
   can't, stop and ask Andre.
5. **Tests: our own Lua test + a battery file** (see Tests). Upstream's test
   suite is not ported.

## Things known about the C core (verify while building)

- C files for `socket/core.so`: `luasocket.c timeout.c buffer.c io.c
  auxiliar.c compat.c options.c inet.c except.c select.c tcp.c udp.c
  usocket.c`; for `mime/core.so`: `mime.c compat.c`. Left out: `unix*.c`
  (no Unix-domain sockets), `serial.c`, `wsocket.c` (Windows). Check against
  upstream's `src/makefile` (`SOCKET_OBJS`, `MIME_OBJS`) and its defines
  (`LUASOCKET_NODEBUG`, `LUASOCKET_API`, ...).
- Define `SOCKET_POLL` so `usocket.c` waits with `poll` (native here)
  instead of `select` (ours is `poll` underneath anyway). `socket.select`
  still uses `select`: `FD_SETSIZE` is 64.
- `usocket.c` calls `signal(SIGPIPE, SIG_IGN)`; ours fails (ENOSYS) and that
  is harmless: 8.8 never raises SIGPIPE on a socket (EPIPE only). Leave it.
- It sets its sockets non-blocking with `fcntl` and does its own timeouts;
  8.8 provides `fcntl` `O_NONBLOCK`.
- The SDK's link check (`check_program.cmake`, LUA_MODULE mode) lists any
  other symbol missing from `symbols.txt`. Anything beyond decision 2's
  list: stop and ask Andre (export vs shim) before choosing.
- Build with `ace_lua_module(core ...)` twice (two outputs called `core.so`
  in different folders: use `NO_TARGET` and distinct `OUTPUT_DIR`s). Our
  `-Werror` is for our code only: upstream's files build with warnings off
  if they warn (as sbase and neatvi do).

## Steps

1. Take the development lock (`.claude/DEV.lock`). Check 8.8 is done (top).
2. Download the 3.1.0 tarball into the scratchpad, check and record its
   sha256, copy `src/` (and `LICENSE`) into `programs/luasocket/`.
3. ROM: let `rom.cmake` put files two folders deep (`lualib/socket/http.lua`).
   The file system side (`kernel/fs/fs_rom_dir.c`) already works on full
   names with slashes; check `fs_rom_is_dir`/`fs_rom_dir_next` with a
   two-level directory (`/sys/lualib` lists `socket` and `mime` once each;
   `ls /sys/lualib/socket` lists its files) and add host test cases for it
   to the existing `fs_rom_dir` tests (`make test`). Name rules
   (`FS_ROM_NAME_MAX` per component, no quotes) still apply.
4. Kernel exports of decision 2 (`gettimeofday`, `nanosleep`,
   `gethostname`), `symbols.txt` entries with a short comment each, the
   shared host-name function in `kernel/net/`.
5. `programs/luasocket-port/`: the forced header and the shims; the build
   rules in `rom.cmake`; build until the link check passes. Check every
   other program still links.
6. `/sys/tests/luasocket.lua` (below) and `test/board/luasocket.t`.
   Iterate with `BOARD_TEST_ARGS="luasocket" make board-test`.
7. Measure: size of `socket/core.so` and `mime/core.so`; heap a `lua` process
   uses after `require "socket.http"` (`ps` or `ace.ps()`); `lua`'s stack peak
   during the test if the tooling allows. Record in `interpreter.md`.
8. Docs: `interpreter.md` (a "LuaSocket (task 8.13)" bullet in "Now": source,
   sha256, layout, port folder, what works and what doesn't: reverse DNS,
   Unix-domain sockets, serial; upgrade recipe); `syscalls.md` (the three new
   calls); `networking.md` (`gethostname`). DECISIONS entries are added by
   `/wrapup` from the commit message.
9. Full battery once, then commit with `Decisions:` and `Open questions:`,
   push, remove the lock.

## Tests

`make test` (host): `fs_rom_dir` with two-level names (step 3).

`/sys/tests/luasocket.lua` (no network needed; checks counted like
`syscalls.lua`, prints `N passed, M failed` and exits non-zero on failure):
- Loading: `require` of `socket`, `socket.core`, `mime`, `ltn12`, and each of
  `socket.http/url/headers/tp/ftp/smtp`, `mbox`; `socket._VERSION` is
  "LuaSocket 3.1.0".
- TCP on 127.0.0.1: `socket.bind("127.0.0.1", 0)`, `getsockname` gives the
  port, `socket.connect`, `accept`, `send`/`receive` both ways with each
  pattern (`"*l"`, `"*a"`, a byte count), a large transfer (≥ 64 KB,
  compared), `close` gives the peer `nil, "closed"`, `shutdown("send")`.
  Connect to a closed port fails with `"connection refused"`.
- Timeouts: `settimeout(0.2)` on an idle `receive` returns
  `nil, "timeout"` after about 0.2 s (`socket.gettime` before/after; allow
  slack); `settimeout(0)` returns `"timeout"` at once; partial results come
  back as the third value.
- `socket.select` on a listening socket and a client: readable when data or
  a connection waits; the timeout is respected; mixing with a `posix.pipe`
  fd is not supported by LuaSocket (skip).
- UDP on 127.0.0.1: `sendto`/`receivefrom`, `setpeername` + `send`/`receive`,
  datagram boundaries kept. IPv6: `socket.tcp6()`/`udp6()` on `::1`.
- `socket.sleep(0.1)` and `socket.gettime()` advance by about that much.
- DNS without the network: `socket.dns.toip("127.0.0.1")`,
  `socket.dns.getaddrinfo("localhost")`, `socket.dns.gethostname()` equals
  `ace.config_get("wifi", "hostname")` (or the default); a bad name gives
  `nil, msg`; `socket.dns.tohostname("127.0.0.1")` gives `nil, msg` (no
  reverse DNS), not a crash.
- Pure Lua: `socket.url.parse`/`build` round trip, `escape`/`unescape`;
  `mime.b64`/`unb64` and quoted-printable round trips through `ltn12`
  filters and `ltn12.pump.all`.
- `socket.http.request` against a tiny HTTP server: the test spawns a second
  `lua` running `/sys/tests/luasocket.lua server PORT` with `posix.spawn`
  (it answers one or two requests and exits); check status 200, headers, a
  body with both `Content-Length` and chunked replies, and a sink
  (`ltn12.sink.table`). Wait for the server's pid at the end.
- Resource cleanup: open and garbage-collect 20 sockets in a loop (past 8.8's
  16-socket limit) and connect again after: closed by `__gc`, nothing leaks
  (no leak line on the debug console when `lua` ends).

Manual modes, not in the battery (run once Wi-Fi is up, `wifitest connect`):
`lua /sys/tests/luasocket.lua get URL` (prints status, headers, first lines;
try `python3 -m http.server` on the Pi), `lua /sys/tests/luasocket.lua dns
NAME`.

`test/board/luasocket.t`: runs the test, checks it all passed; Ctrl-C while
`lua` waits in `receive` with no timeout ends it (130) and its port can be
bound again.

## Left open

- `socket.gettime` and LuaSocket's timeouts use wall-clock time
  (`gettimeofday`), so setting the clock (`date`, NTP in 8.3) during a wait
  stretches or cuts it. Upstream has the same issue on Unix; a monotonic
  clock in the forced header would be a local change. Decide if it bites.
- Whether `/sys/lualib/` should hold precompiled or stripped Lua (RAM and
  load time of `socket.http`): measure first.
- HTTPS in `socket.http` waits for 8.11 (TLS) and a LuaSec-like module.
