# Plan: task 8.4, `nc` and `host`

Planned 2026-12-06 with Andre. A fresh session develops it: read this file,
`.claude/modules/kernel/networking.md` and the socket sections of
`syscalls.md`; follow the steps; ask Andre before departing from them.
When done, delete this file in the same commit (decisions and open questions
go in the commit message, as usual) and mark 8.4 implemented in `TASKS.md`.

**Needs 8.8 (sockets) developed first** (`.claude/plans/sockets.md` while it is
not). This plan uses only what 8.8 gives: TCP and UDP sockets, `bind`,
`listen`, `accept`, `connect` (non-blocking, then `poll` POLLOUT and
`SO_ERROR`), `shutdown`, `send`/`recv`, `sendto`/`recvfrom`, `setsockopt`
`SO_REUSEADDR`, `getaddrinfo`, `inet_ntop`, `fcntl` `O_NONBLOCK`, `poll` on
a socket and stdin. No kernel change is planned; if one turns out to be
needed, ask first.

## Goal

Two small programs of our own in `/sys`:
- `nc` (netcat): a TCP/UDP byte pipe between stdin/stdout and a socket,
  as client or (with `-l`) as a one-connection server. The tool to debug
  every later network task (telnet, fetch, gopher) by hand, and a quick
  file transfer with a PC.
- `host NAME`: prints the addresses a name resolves to (DNS check).

## Decisions taken (Andre's choices, 2026-12-06)

1. **8.4 is `nc` and `host` only.** `ifconfig` is dropped: there is one
   interface, and `ace_wifi_status` already gives MAC, IP, netmask, gateway
   and DNS; `wifi status` (8.2) prints them. `traceroute` moves to
   "Maybe, later" (new task 8.16): rarely useful on a home network, and it
   needs per-packet TTL and ICMP errors on a raw socket, beyond what 8.8
   tests. Both our own code (DECISIONS "No toybox for networking").
2. **`nc` options:** `-l` (listen), `-u` (UDP), `-w SECS` (timeout),
   `-z` (port check, no data), `-v` (verbose on stderr), `-4`/`-6`.
3. **stdin EOF half-closes.** At EOF on stdin, TCP `nc` does
   `shutdown(SHUT_WR)` and keeps printing what the peer sends until the
   peer closes (OpenBSD's `-N`, always on). So `echo GET / | nc host 80`
   gets its reply.
4. **`host` prints addresses only.** No reverse lookup (lwIP has no
   reverse DNS) and no options.

## Behavior (Claude's choices, following OpenBSD nc and BIND host)

### `nc`

Usage:
```
nc [-46uvz] [-w secs] host port[-port]
nc -l [-46uv] [-w secs] port
```
Usage errors (`usage: ...` both lines on stderr, exit 2): unknown option,
wrong argument count, port not a number in 1..65535, a port range without
`-z` or with `hi < lo`, `-z` with `-l` or `-u`, `-4` with `-6`, `-w` not a
number ≥ 1. Ports are numeric only (no service names).

Client (TCP):
- `getaddrinfo(host, port, {family: -4/-6 or AF_UNSPEC, SOCK_STREAM})`;
  failure: `nc: HOST: <gai_strerror>`, exit 1.
- Try each address in order; connect non-blocking, `poll` POLLOUT for up to
  `-w` seconds (forever without `-w`), read `SO_ERROR`. If all fail:
  `nc: connect to HOST port P (tcp) failed: <strerror>` (the last error;
  `Operation timed out` for a timeout), exit 1. Socket back to blocking
  after connect.
- `-v`: `Connection to HOST port P [tcp] succeeded!` on stderr.

Client (UDP, `-u`): same lookup with `SOCK_DGRAM`, `connect` the socket to
the first address (no handshake, so no failure to report except local
errors), then the data loop.

`-z` (TCP only): for each port of the range, connect as above (timeout
`-w`, or the stack's own when not given), close at once. `-v` prints
`Connection to HOST port P [tcp] succeeded!` or
`nc: connect to HOST port P (tcp) failed: <strerror>` per port; without
`-v` nothing is printed. Exit 0 if any port was open, else 1.

Listen (`-l`):
- TCP: socket of family AF_INET (AF_INET6 with `-6`), `SO_REUSEADDR`, bind
  to the any address and the port, `listen(1)`, `accept` one connection
  (waiting at most `-w` seconds if given), close the listener, data loop.
  One connection, then exit (no `-k`). `-v`: `Listening on ADDR PORT` before
  the wait and `Connection received on ADDR PORT` (the peer) after it.
- UDP: bind as above, `recvfrom` the first datagram, write it to stdout,
  `connect` the socket to its sender, then the data loop.
- Bind failure: `nc: bind to port P failed: <strerror>`, exit 1.

Data loop (both modes): `poll` stdin (until its EOF) and the socket.
- Socket readable: `recv` up to 1024 bytes, write them all to stdout.
  `recv` 0 (peer closed): exit 0, even if stdin is still open.
- stdin readable: `read` up to 1024 bytes, `send` them all. `read` 0:
  TCP: `shutdown(SHUT_WR)`, stop polling stdin, keep reading the socket.
  UDP: stop polling stdin, keep reading (UDP has no end: Ctrl-C, or `-w`).
- `-w SECS`: if nothing moves either way for SECS seconds, exit 0.
- Errors (`recv`, `send` — `EPIPE`/`ECONNRESET` included —, stdout write):
  `nc: <what>: <strerror>`, exit 1.
- stdin a terminal: left in its normal (cooked) mode, so lines go out as
  typed, with `\n` endings; Ctrl-D is EOF; Ctrl-C ends `nc` the usual way
  (130). No termios change, unlike `ping`.

### `host`

`host NAME`: two lookups, `getaddrinfo(NAME, NULL, {AF_INET, SOCK_STREAM})`
then `{AF_INET6, SOCK_STREAM}` (one call with AF_UNSPEC would give lwIP's
single preferred address). Prints, in that order, each distinct address:
```
NAME has address 93.184.215.14
NAME has IPv6 address 2606:2800:21f:cb07:6820:80da:af6b:8b2c
```
A numeric NAME prints itself the same way. If both lookups fail:
`host: NAME: <gai_strerror of the IPv4 lookup>`, exit 1. Exit 0 if any
address was printed. Usage (`usage: host name`, exit 2) for a wrong argument
count or an option.

## Steps

1. `programs/nc/`: `nc_args.c`/`nc_args.h` (pure: parse argv into a struct
   — mode, family, proto, verbose, scan, timeout, host, port range — or a
   usage error; no I/O) and `nc.c` (lookup, connect/listen, the poll loop,
   messages). `rom.cmake` picks the folder up by itself (as `i2c` and `mq`).
2. `programs/host/host.c`: one file.
3. Host test `programs/nc/test/test_nc_args.c`, wired into
   `kernel/Makefile`'s `test` target like `sh`'s tests.
4. Board: `test/board/net.t` (below). Docs: `programs/README` (the `/sys`
   listing); a short "Network tools" paragraph in
   `.claude/modules/kernel/networking.md` (or `modules/apps/netutils.md` if
   it grows past a paragraph).
5. Full battery once, commit with `Decisions:`/`Open questions:`, push,
   remove the lock, delete this plan, check 8.4.

## Tests

Host (`make test`), `test_nc_args`:
- Each usage-error case of the list above gives an error.
- Valid forms: `host port`, `-l port`, `-u`, `-46` combinations allowed
  alone, `-w 5`, `-z host 20-25` (range bounds), `-zv`, clustered flags
  (`-uv`), port 1 and 65535 accepted, 0 and 65536 rejected.

Board, `test/board/net.t` (Wi-Fi not needed; loopback; use a writable
directory as the other `.t` files do, and a `sleep 1` after starting a
listener in the background so it is up before the client):
- TCP, client → server: `nc -l 5000 > F &`, `echo hello | nc 127.0.0.1
  5000`, `? 0`; `cat F` gives `hello`; the background job ended (half-close
  reached the server, the server closed, the client saw it).
- TCP, server → client: `echo reply | nc -l 5001 &`, then a client whose
  stdin is empty (e.g. `nc 127.0.0.1 5001 < EMPTYFILE`) prints `reply`,
  `? 0`.
- Big transfer: a ~64 KB file through `nc -l ... > G &` and
  `nc 127.0.0.1 ... < FILE`; `cmp FILE G` silent.
- IPv6: the first case on `::1` with `-6` on both sides.
- UDP: `nc -u -l -w 2 5003 > F &`, `echo hi | nc -u -w 1 127.0.0.1 5003`;
  after the timeouts `cat F` gives `hi`.
- `-z`: `nc -z 127.0.0.1 5004` with a listener up gives `? 0`; with none
  `? 1`; `nc -zv 127.0.0.1 5004-5005` (one open) prints one `succeeded!` and
  one `failed`, `? 0`. (Kill or let the listener end, e.g. with `-w`.)
- Refused: `nc 127.0.0.1 5999`: `nc: connect to 127.0.0.1 port 5999 (tcp)
  failed: Connection refused`, `? 1`.
- `-v` lines for a listen/connect pair.
- Usage: `nc`, `nc -z -l 1`, `nc 127.0.0.1 0`, `nc 127.0.0.1 1-2`, `? 2`.
- `nc nosuchhost.invalid 80` and `host nosuchhost.invalid`: the error line,
  `? 1`.
- `host 127.0.0.1`: `127.0.0.1 has address 127.0.0.1`, `? 0`; `host ::1`:
  the IPv6 line; `host`: usage, `? 2`.

By hand, once Wi-Fi is up, not in the battery: `host` a real name (A and
AAAA); `printf 'GET / HTTP/1.0\r\nHost: example.com\r\n\r\n' | nc
example.com 80` prints the reply; a file sent to a PC (`nc -l` there,
`nc PC PORT < FILE` here) and back; `nc -w 3 10.255.255.1 80` times out
after ~3 s; an interactive session typed into `nc` against a PC's `nc -l`.

## Left open

- lwIP's DNS keeps one address per family, so `host` shows at most one A
  and one AAAA even when the name has more. Record in networking.md.
- Whether lwIP's AF_INET6 listener also takes IPv4 connections
  (dual-stack); `nc -l` uses AF_INET unless `-6`. Check on the board, note.
- CRLF line endings for typed lines (OpenBSD's `-C`), `-k` (keep
  listening), `-p` (source port), `-e` (exec: needs a spawn with redirected
  fds; maybe once `sh` can do it): add when a need shows up.
- What `-w` does while connected is "idle time", not OpenBSD's exact
  meaning; fine unless it surprises in use.
