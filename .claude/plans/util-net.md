# 16.26a `sdk/util` and `<net_util.h>`: one connect, listen and accept for the network programs

Decision: DECISIONS "Shared helpers (16.26)". Review: `.claude/reviews/16.10-full-code-review.md`
§11.8 (httpd/telnetd) and §12.7 (connect with timeout). First task of the series: it creates
the library; 16.26b (`util-path.md`) adds two headers to it.

## Today (checked)
- Connect-with-timeout copies, all `connect_to(const struct addrinfo *ai, ...)`: nonblocking
  `connect`, `poll(POLLOUT)`, `SO_ERROR`, `ECONNRESET` -> `ECONNREFUSED` (lwIP's reset answering
  the SYN), `close` + `errno` on failure:
  - `programs/sh/ssh/ssh.c:135-163`: timeout `HANDSHAKE_MS` (30 s, `ssh.c:31`), returns the fd
    **nonblocking**.
  - `programs/sh/gopher/gopher_net.c:55-88`: `CONNECT_MS` (10 s, `:16`) plus a cancel fd
    (`wait_for(fd, POLLOUT, cancel_fd, CONNECT_MS)`, returns `E_CANCELLED`); fd left
    nonblocking.
  - `programs/sh/telnet/telnet.c:99-128`: waits forever (`poll(.., -1)`), restores blocking.
  - `programs/sh/nc/nc.c:69-100`: `timeout_s` (0 = forever), restores blocking.
  - `programs/sh/fetch/fetch.c:187-198`: plain blocking `connect`, **no timeout** (it keeps the
    `ECONNRESET` mapping).
- Servers: `programs/sh/httpd/httpd.c` `now_ms` (:69), `set_nonblocking` (:753), `accept_one`
  (:758), `listen_on` (:803); `programs/sh/telnetd/telnetd.c` the same at :59, :281, :286, :328.
  `listen_on` is identical but for the program name in the message; `accept_one` differs after
  the allow check (each fills its own connection/session record).
- Each program's own `set_blocking(fd, bool)`: `telnet.c:36`, `nc.c:43`, `gopher_net.c:~20`.
- SDK libraries are a folder per library with a flat header: e.g. `sdk/wav/wav.[ch]`, listed as
  `ACE_WAV` in `sdk/ace-program.cmake:101` and `sdk/ace.mk:89`, with `-I` in
  `ace-program.cmake:54` and `ace.mk:40`. Firmware programs list them in
  `kernel/main/rom.cmake` (`program_sources_<name>`, e.g. `:72` telnetd). Host tests are data
  blocks in `test/host.mk` (see the `test_game` block, `:410`).

## Interface (`sdk/util/net_util.h`, `sdk/util/net_util.c`)
```c
// A blocking TCP/UDP socket connected to ai, or -1 with errno set. Waits at most timeout_ms
// (-1: as long as the stack takes) -> ETIMEDOUT; gives up when cancel_fd (-1: none) becomes
// readable -> ECANCELED. A reset answering the SYN is reported as ECONNREFUSED.
int net_connect_to(const struct addrinfo *ai, int timeout_ms, int cancel_fd);
// A nonblocking IPv4 TCP socket listening on port of every address (SO_REUSEADDR), or -1
// with errno set.
int net_listen_tcp(int port, int backlog);
// The next connection on listener as a nonblocking socket, the peer's address as text in ip
// ("?" if unknown) and in host order in *addr; -1 with errno (EAGAIN: none waiting).
int net_accept(int listener, char ip[16], uint32_t *addr);
// Set or clear O_NONBLOCK: 0, or -1 with errno.
int net_set_blocking(int fd, bool blocking);
// A monotonic clock in milliseconds (wraps after ~49 days; compare with (int32_t)(a - b)).
uint32_t net_now_ms(void);
```

## Steps
1. Create `sdk/util/` with `net_util.[ch]` (`README` line in `sdk/README.md`'s list).
   `ACE_UTIL_NET := $(ACE_SDK)/util/net_util.c` in `ace.mk`, `set(ACE_UTIL_NET ...)` in
   `ace-program.cmake`, `-I .../util` in both. (One variable per header, like `ACE_WAV`, so a
   program pays only for what it uses; 16.26b adds `ACE_UTIL_PATH`, `ACE_UTIL_FILE`.)
2. Host test `sdk/util/test/test_net_util.c` (block in `test/host.mk`): on the host's loopback,
   `net_listen_tcp(0? no: a fixed high port, retry next on EADDRINUSE)`, `net_connect_to` to it
   succeeds and returns a blocking fd (`fcntl` check); `net_accept` gives `127.0.0.1`,
   `0x7f000001`, nonblocking; `net_accept` with none waiting -> -1/`EAGAIN`; connect to a
   closed port -> `ECONNREFUSED`; connect with `cancel_fd` = a pipe's read end already written
   -> `ECANCELED` (use a non-routable address, e.g. 10.255.255.1, with timeout 2000 so the
   connect stays pending; if the host has no route and fails at once, accept `ENETUNREACH`
   and skip the check with a printed note); timeout 200 ms on the same address -> `ETIMEDOUT`
   (same skip rule); `net_now_ms` moves forward across a 20 ms sleep.
3. Switch the programs (each `rom.cmake` `program_sources_<name>` gets `${ACE_UTIL_NET}`):
   - ssh: `net_connect_to(ai, HANDSHAKE_MS, -1)` then `net_set_blocking(fd, false)`.
   - gopher: `net_connect_to(ai, CONNECT_MS, cancel_fd)`; `ECANCELED` -> its `E_CANCELLED`
     path; then `net_set_blocking(fd, false)` if it relied on the nonblocking fd (check its
     reads). Its `set_blocking` goes if nothing else uses it.
   - telnet: `net_connect_to(ai, -1, -1)`; drop `connect_to`, and `set_blocking` if unused.
   - nc: `net_connect_to(ai, timeout_s > 0 ? timeout_s * 1000 : -1, -1)`; `set_blocking` stays
     only if its other users need it, else `net_set_blocking`.
   - fetch: its loop calls `net_connect_to(ai, FETCH_CONNECT_MS, -1)` with
     `#define FETCH_CONNECT_MS 10000` (gopher's value): new behavior, a dead host fails after
     10 s with "connect to HOST port N failed: Connection timed out".
   - httpd, telnetd: `listen_on` keeps its message and calls `net_listen_tcp(port, 4)`;
     `accept_one` calls `net_accept` then its own allow check and record; `now_ms` and
     `set_nonblocking` go (`net_now_ms`, `net_set_blocking`).
4. `.claude/modules/apps/` : create no new module file; add `sdk/util/` to the Code map of
   `.claude/modules/apps/ui.md`? No: add it to `.claude/design.md`'s module index as "SDK util
   library" with a new module file `.claude/modules/apps/util.md` (Code map: `net_util.[ch]`,
   tests), as the series' first task (the planning rule "Code map for series").
5. `make test`, then `make board-test BOARD_TEST_ARGS="ssh gopher telnet net fetch httpd telnetd"`
   (the file names in `test/board/`: `ssh.t`, `gopher.t`, `telnet.t`, `net.t` (nc), `fetch.t`,
   `httpd.t`, `telnetd.t`), then the full battery.

## Tests
- Host: step 2.
- Board: the existing files above, unchanged; they must pass as they do now (behavior is
  unchanged except fetch's timeout). Add to `fetch.t`, if it has network access, nothing new:
  a 10 s timeout test needs an unreachable address and slows the battery; record it as a check
  by hand in `.claude/COVERAGE.md` ("fetch http://10.255.255.1/ fails after ~10 s").

## Docs (DEVELOP updates them in the same commit)
- New `doc/developer/util.md`: the library, how to add it (make and CMake), `<net_util.h>`
  function by function (behavior, errors). Link it from `doc/developer/libs.md` and
  `doc/README.md`'s tree.
- `doc/user/apps/shell/fetch.md` (or wherever fetch's page is: `grep -rl fetch doc/user`): the
  10 s connect timeout.

## Open
- None.
