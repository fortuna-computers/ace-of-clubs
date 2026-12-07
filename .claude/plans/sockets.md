# Plan: task 8.8, sockets for programs

Planned 2026-12-06 with Andre. A fresh session develops it: read this file,
`.claude/modules/kernel/networking.md`, `files.md` ("Waiting on several files")
and `syscalls.md`; follow the steps; ask Andre before departing from them.
When done, delete this file in the same commit (decisions and open questions go
in the commit message, as usual), mark 8.8 and 6.4 implemented in `TASKS.md`.

## Goal

Programs use standard BSD sockets on lwIP. A socket is one of our fds (a file
kind), so `read`/`write`/`close`/`poll`/`select` and spawn's stdio work on it.
`getaddrinfo` resolves names. Ported network code (toybox netutils, telnet,
HTTP, LuaSocket in 8.13, ping in 8.14) compiles nearly unchanged.

Already settled before this plan (DECISIONS 2026-12-06 "Socket API for
programs (8.8)"): BSD sockets, the SDK ships `<sys/socket.h>`,
`<netinet/in.h>`, `<arpa/inet.h>`, `<netdb.h>`; no `ace_` convenience call.

## Decisions taken (Andre's choices, 2026-12-06)

1. **Modules: the mq split.** `kernel/net/net_sock.c` wraps lwIP (declared
   in `kernel/net.h`; nothing outside `net/` includes lwIP's socket headers).
   `kernel/file/file_sock.c` is the socket file kind (declared in
   `kernel/file.h`, like `file_open_mq`). `kernel/proc/proc_sock.c` holds the
   exported calls (resolver calls may go in `proc_netdb.c` if it grows).
2. **Headers: ours, with lwIP's layout.** Hand-written SDK headers with lwIP's
   exact struct layouts (4.4BSD style: `sa_len`/`sin_len`/`sin6_len` first
   byte, then a 1-byte family) and lwIP's constant values (`AF_*`, `SOCK_*`,
   `SOL_SOCKET` 0xfff, `SO_*`, `IPPROTO_*`, `TCP_NODELAY`, `MSG_*`, `EAI_*`,
   `AI_*`, `NI_*`, `INADDR_*`, ...). The kernel passes structs straight
   through, no translation. `static_assert`s in `net_sock.c` check every size,
   field offset and constant value the SDK headers state against lwIP's.
   Programs that never set `sin_len` must work (lwIP ignores it; verify).
3. **Blocking: non-blocking inside.** Every lwIP socket the kernel opens is
   set non-blocking at once. A blocking call (`connect`, `accept`, `recv*`,
   `send*`, `read`, `write`) tries; on `EWOULDBLOCK`/`EINPROGRESS` it waits a
   step (point 4), calls the wait check (`proc_io_check`, so Ctrl-C and kill
   reach it) and tries again. The program's `O_NONBLOCK` and its
   `SO_RCVTIMEO`/`SO_SNDTIMEO` are kept in the file, never given to lwIP
   (`setsockopt`/`getsockopt` of those two are answered by the kernel; a
   timeout gives `EAGAIN`). A blocking `connect` waits for writability, then
   reads `SO_ERROR`. `getaddrinfo`/`gethostbyname` still block inside lwIP's
   DNS (seconds at most); a kill lands when it returns.
4. **poll wake-up: short steps.** lwIP has no public readiness hook (its
   `event_callback` is static). While a poll set or a blocked call includes
   a socket, the waiter sleeps at most 10 ms between looks (other kinds still
   wake it at once through `file_poll_wake`). The socket kind's `poll` op asks
   lwIP with a zero-timeout `lwip_poll` on that one socket (`LWIP_SOCKET_POLL`
   is on by default) and maps the bits. In `file_poll.c`/`proc_poll.c`: the
   step is 10 ms if any fd in the set is a socket, else 100 ms as now. A
   watcher task (lwip_select on all waited sockets) is the upgrade if the
   steps are measured to cost too much: not now.
5. **Raw sockets allowed now.** `SOCK_RAW` (e.g. `IPPROTO_ICMP`) passes
   through to lwIP for any process (no root). 8.8 tests it lightly; 8.14
   builds `ping` on it.
6. **IPv6 passed through.** `AF_INET6`, `sockaddr_in6`, `in6_addr`,
   `in6addr_any`/`in6addr_loopback` (or their macros), `getaddrinfo` with
   `AF_UNSPEC` answering both families. Tested on `::1` only.
7. **Limit: 16 sockets system-wide.** `CONFIG_LWIP_MAX_SOCKETS=16` in
   `kernel/sdkconfig.defaults` (plus the per-process 16 fds). Past it:
   `ENFILE` (map lwIP's error if it gives another). Measure internal RAM with
   a few TCP connections open on loopback and record it in `networking.md`.
8. **Broken connection: `EPIPE` only.** A write/send to a socket whose peer is
   gone returns `EPIPE` (or `ECONNRESET`, as lwIP says); the process is *not*
   ended with 141 as for pipes (programs can't ignore SIGPIPE here, since
   `signal()` is ENOSYS). As if `MSG_NOSIGNAL` were always set; `MSG_NOSIGNAL`
   is defined and accepted. Make sure `proc_pipe_broken` and the stdio stream
   path don't treat a socket's EPIPE as a pipe's.
9. **Resolver:** `getaddrinfo`, `freeaddrinfo`, `gai_strerror`, `getnameinfo`
   (numeric only: `NI_NUMERICHOST`/`NI_NUMERICSERV`; a name lookup without
   them gives `EAI_FAIL` or the numeric form per POSIX, choose and record),
   and `gethostbyname` (static result per process, not thread-safe, as on
   Unix). No `gethostbyaddr` (lwIP has no reverse DNS).
10. **`fcntl` joins the ABI (small).** `F_GETFL`/`F_SETFL` (`O_NONBLOCK`
    honored on sockets and message queues; other kinds accept and ignore it,
    as now), `F_GETFD`/`F_SETFD` (`FD_CLOEXEC` accepted, no exec), `F_DUPFD`;
    other commands `EINVAL`. Also `SOCK_NONBLOCK` (and `SOCK_CLOEXEC`,
    accepted) in `socket()`'s type, `ioctl` `FIONBIO` and `FIONREAD` on
    sockets.
12. **`dup` and `dup2` join the ABI too** (Andre, 2026-12-06), for every file
    kind: `dup` gives the lowest free fd sharing the file (`file_ref`);
    `dup2(old, new)` closes `new` first if open, `old == new` returns `new`
    unchanged if `old` is open; bad fds `EBADF`. Same table code as
    `F_DUPFD`. stdio streams on the old fd are untouched.
11. **Tests: loopback + manual LAN modes** (see Tests).

## Call list (exported in `sdk/symbols.txt`, kernel targets `proc_*`)

`socket`, `bind`, `listen`, `accept`, `connect`, `shutdown`, `send`, `recv`,
`sendto`, `recvfrom`, `sendmsg`/`recvmsg` (if lwIP's map cleanly; else leave
out and note), `getsockopt`, `setsockopt`, `getsockname`, `getpeername`,
`getaddrinfo`, `freeaddrinfo`, `gai_strerror`, `getnameinfo`,
`gethostbyname`, `inet_pton`, `inet_ntop`, `inet_addr`, `inet_aton`,
`inet_ntoa` (static buffer per process, or lwIP's own if it is per-call safe
enough; decide and note), `htons`/`htonl`/`ntohs`/`ntohl` (header macros or
inline functions, no export needed), `fcntl`, `dup`, `dup2`. `socketpair` is not offered
(lwIP has none): leave it out.

`read`/`write` on a socket are `recv`/`send` with flags 0; `lseek` is
`ESPIPE`; `fstat` is `S_IFSOCK`; `isatty` false. A socket op on a non-socket
fd is `ENOTSOCK`.

## Rules to keep

- **A process owns what it gets.** lwIP's `getaddrinfo` allocates its result
  with lwIP's allocator, which the process can't own. The kernel copies the
  result into the process's tracked memory (one block per list, so
  `freeaddrinfo` is one free) and frees lwIP's at once; `freeaddrinfo` is
  the kernel's. Same for `gethostbyname`'s static result: a per-process
  buffer (allocated on first use with the process's malloc), never lwIP's
  global one (shared by every process).
- Sockets close with their last holder (`file_close` → `lwip_close`), so a
  process's end, crash or kill closes its sockets. Since every lwIP call is
  non-blocking, a force-stop never finds a task waiting inside lwIP; note in
  `networking.md` the remaining risk (a task force-deleted inside a short
  lwIP call holding lwIP's core lock).
- Errors: kernel functions return `-errno`; exported calls set `errno`.
  lwIP on ESP-IDF uses newlib's errno values (verify).
- `poll`/`select`: a socket counts toward `FD_SETSIZE` 64 like any fd.

## Steps

1. Take the development lock (`.claude/DEV.lock`). Read the docs named above
   and `kernel/file/file_mq.c`, `kernel/proc/proc_mq.c`, `file_poll.c`,
   `proc_poll.c` as the pattern.
2. `sdkconfig.defaults`: `CONFIG_LWIP_MAX_SOCKETS=16`; check loopback
   (`CONFIG_LWIP_NETIF_LOOPBACK`, default y) and IPv6 are on and that
   127.0.0.1 and ::1 work with Wi-Fi off and with the radio idle.
3. `net_sock.c` + `net.h`: thin wrappers over `lwip_*` that return `-errno`,
   set non-blocking on create/accept, a `net_sock_poll(s, events)` readiness
   query, the resolver with the copy-out rule, the static asserts.
   Plain mapping logic that can run on the host (lwIP poll bits → ours,
   addrinfo copy into one block) goes in a host-testable file under
   `kernel/net/` with a test in `make test`.
4. `file_sock.c`: the kind (read, write, close, stat, poll ops), its own
   `O_NONBLOCK` and timeouts, the wait loop of decision 3 (10 ms steps, wait
   check each step).
5. `file_poll.c`/`proc_poll.c`: 10 ms step when a socket is in the set.
6. `proc_sock.c` (and `proc_netdb.c` if needed): the calls; `fcntl`,
   `dup`, `dup2` in `proc_files.c`; `ioctl` `FIONBIO`/`FIONREAD`; EPIPE rule of decision 8.
7. SDK headers: `sdk/include/sys/socket.h`, `netinet/in.h`,
   `netinet/tcp.h` (`TCP_NODELAY`), `arpa/inet.h`, `netdb.h`, `sys/un.h`?
   (no: no Unix-domain sockets); add `F_*` to whatever header programs get
   `fcntl` from (newlib's `<fcntl.h>` may already declare it: check). A
   comment in each header states errors and limits. Check the SDK include
   path doesn't pick up ESP-IDF's lwIP headers.
8. `sdk/symbols.txt`: the calls; check every program still links.
9. `/sys/tests/socktest` (`programs/tests/socktest/`) and
   `test/board/sock.t` (below); battery file named `sock`.
10. Docs: `networking.md` (a "Sockets (task 8.8)" section like the Wi-Fi
    one), `files.md` (the socket kind, the 10 ms step), `syscalls.md` (table
    row: Sockets; `fcntl` under Files), the 6.4 note in `TASKS.md`.
    DECISIONS entries are added by `/wrapup` from the commit message.
11. Targeted board runs while iterating (`BOARD_TEST_ARGS="sock poll"`), the
    full battery once before committing. Commit with `Decisions:` and
    `Open questions:`, push, remove the lock.

## Tests

`make test` (host): the readiness-bit mapping, the addrinfo copy (one block,
pointers inside it, `ai_next` chain, canonname), the static-assert file
compiles.

`/sys/tests/socktest` (no network needed; checks counted like `mqtest`):
- TCP on 127.0.0.1: listen on port 0, `getsockname` gives the port, connect,
  accept, both directions with `send`/`recv` and `read`/`write`, large
  transfer (≥ 64 KB, checksum), `shutdown(SHUT_WR)` gives the peer 0,
  close gives the peer 0, write after the peer closed gives `EPIPE` or
  `ECONNRESET` and the process lives on, `getpeername`.
- Connect to a closed port: `ECONNREFUSED`. Non-blocking connect:
  `EINPROGRESS`, then `poll` POLLOUT, then `SO_ERROR` 0.
- UDP on 127.0.0.1: `sendto`/`recvfrom`, datagram boundaries kept, a
  `connect`ed UDP socket with `send`/`recv`.
- IPv6: TCP and UDP on `::1`.
- Raw: `socket(AF_INET, SOCK_RAW, IPPROTO_ICMP)` opens; an ICMP echo to
  127.0.0.1 gets a reply.
- Non-blocking: `SOCK_NONBLOCK`, `fcntl(F_SETFL, O_NONBLOCK)`, `FIONBIO`
  each give `EAGAIN` on an empty recv; `F_GETFL` reports it; `FIONREAD`
  counts waiting bytes. `SO_RCVTIMEO` 200 ms: recv gives `EAGAIN` after about
  that long.
- `poll`/`select` mixing a socket and a pipe: each wakes it; timeout respected.
- Kill/Ctrl-C while blocked in `accept`, `recv`, `connect` (mode for
  `sock.t`; the process ends 137/130 within ~200 ms; its sockets are closed:
  the port can be bound again).
- A socket as a child's stdin/stdout through `posix_spawn` file actions
  (child is `/sys/tests/upper` or `cat`).
- Limit: open sockets until `ENFILE`/`EMFILE` (16 per process collides with
  16 system-wide: open from two processes to see `ENFILE`), all close
  cleanly, then one opens again.
- Resolver: `getaddrinfo("127.0.0.1", "80")`, `("::1", ...)`, `"localhost"`,
  `AI_PASSIVE` with NULL host, a bad name gives an `EAI_*` code with Wi-Fi
  off; `gai_strerror` text; `freeaddrinfo` leaves no leak (the debug
  console's leak line stays quiet); `getnameinfo` numeric; `gethostbyname`
  of a dotted quad; `inet_pton`/`inet_ntop` round trips, bad input.
- Bad use: socket ops on a pipe fd `ENOTSOCK`, a bad fd `EBADF`, `lseek`
  `ESPIPE`, `fstat` `S_IFSOCK`, unknown family `EAFNOSUPPORT`.
- `fcntl`: `F_DUPFD` gives the lowest free fd ≥ arg sharing the file,
  `F_GETFD`/`F_SETFD`, unknown command `EINVAL`, on a pipe and a file too.
- `dup`/`dup2`: on a socket, a pipe and a file; `dup2` onto an open fd closes
  it first; `dup2(fd, fd)`; `dup2` onto stdout redirects `printf` output
  after `fflush` (the stream writes through fd 1); bad fds `EBADF`; both fds
  work until the last is closed (a socket stays open while one remains).

Manual modes, tried by hand once Wi-Fi is up (`wifitest connect SSID PASS`),
not in the battery: `socktest resolve NAME` (prints addresses),
`socktest get HOST PORT [PATH]` (plain HTTP GET, prints the reply's first
lines; try against a server on the Pi, e.g. `python3 -m http.server`).

`test/board/sock.t`: runs `socktest`, the kill modes, a Ctrl-C mode; checks
all pass and nothing leaks. `poll.t` still passes.

## Left open

- Whether the 10 ms steps cost too much (CPU while a program waits on a
  socket): measure with one and with several waiting processes; the watcher
  task (decision 4) is the upgrade.
- `sendmsg`/`recvmsg`, `inet_ntoa`'s buffer, `getnameinfo` with names: decide
  while building, record in the commit message.
- Real-network behavior (router off/on with a connection open, DNS through
  the router) is tried by hand, not tested.
