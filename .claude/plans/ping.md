# Plan: task 8.14, `ping`

Planned 2026-12-06 with Andre. A fresh session develops it: read this file,
`.claude/modules/kernel/networking.md` and the socket sections of
`syscalls.md`; follow the steps; ask Andre before departing from them.
When done, delete this file in the same commit (decisions and open questions
go in the commit message, as usual) and mark 8.14 implemented in `TASKS.md`.

**Needs 8.8 (sockets) developed first** (`.claude/plans/sockets.md` while it is
not). This plan uses only what 8.8 gives: `socket(AF_INET, SOCK_RAW,
IPPROTO_ICMP)`, `socket(AF_INET6, SOCK_RAW, IPPROTO_ICMPV6)`, `sendto`,
`recvfrom`, `getaddrinfo`, `inet_ntop`, `poll` on a socket and the terminal.
No kernel change is planned; if one turns out to be needed, ask first.

## Goal

`/sys/ping HOST`: sends ICMP echo requests once a second and prints each
reply with its round-trip time, like Unix `ping`; Ctrl-C stops it and it
prints the statistics. It is the first end-to-end network test: name
lookup, a raw socket, lwIP, Wi-Fi.

## Decisions taken (Andre's choices, 2026-12-06)

1. **Our own program, no toybox.** Toybox's `ping` uses Linux's
   "ping socket" (`SOCK_DGRAM` + `IPPROTO_ICMP`, header stripped, TTL from
   an `IP_RECVTTL` control message), which lwIP lacks (its `SOCK_DGRAM` is
   always UDP). Toybox is Linux-only by design, and its shared infrastructure
   (generated headers, `lib/args.c`, `lib/` shims) would serve few of the 8.4
   tools (`ifconfig` is all Linux ioctls, `netcat -l -e` needs fork,
   `traceroute` is in `pending/`). So: no toybox for networking; 8.4 picks
   per tool (our own, or a single BSD file: BSD raw sockets match lwIP's).
   Recorded in DECISIONS ("No toybox for networking").
2. **Raw sockets, as 8.8 gives them.** IPv4: lwIP delivers the whole IP
   packet, so `ping` skips the IPv4 header (IHL × 4 bytes, options included)
   and reads the TTL from it. IPv6: lwIP's raw ICMPv6 socket delivers no IP
   header, so no TTL is shown; lwIP fills the ICMPv6 checksum itself
   (it sets the checksum offset 2 on `IPPROTO_ICMPV6` raw sockets; verify).
   For IPv4 the program computes the ICMP checksum.
3. **Stopping: `ping` reads Ctrl-C itself.** No signals here, so a Ctrl-C
   that ends the process (130) would skip the statistics. When stdin is a
   terminal (`isatty(0)`), `ping` saves its termios, turns off `ISIG`,
   `ICANON` and `ECHO` (`VMIN` 1, `VTIME` 0), and polls stdin with the
   socket: a 0x03 byte stops it cleanly (statistics printed, exit status as
   below); other bytes are read and ignored. The saved termios is restored on
   every exit path (normal end, Ctrl-C, errors after setup). When stdin is
   not a terminal, termios is left alone and Ctrl-C ends it the usual way
   (130, no statistics). Runs until Ctrl-C by default, like Linux.
4. **IPv4 and IPv6.** `getaddrinfo(host, NULL, {AF_UNSPEC, SOCK_RAW})`; the
   first address returned is used (no `-4`/`-6`). Tested on `127.0.0.1` and
   `::1`.
5. **Minimal options:** `ping [-c COUNT] [-s SIZE] HOST`.
   - `-c COUNT`: stop after COUNT replies were waited for (COUNT ≥ 1).
   - `-s SIZE`: data bytes after the 8-byte ICMP header, 0..1472 (default
     56; 1472 fills one Ethernet frame for IPv4, so no fragmentation).
   - Usage error: `usage: ping [-c count] [-s size] host` on stderr, exit 2.

## Behavior (Claude's choices, following Linux iputils)

- Header line: `PING HOST (ADDR): SIZE data bytes`.
- Each reply: `N bytes from ADDR: icmp_seq=S ttl=T time=X.XXX ms` (N = 8 +
  SIZE, the ICMP length; no `ttl=` for IPv6). Time from
  `clock_gettime(CLOCK_MONOTONIC)` (exported; check it is monotonic and
  has at least ms resolution on the board; if not, say so and ask).
- Send times are kept by the program in a small table indexed by
  `seq % 64`, not in the payload, so every SIZE (even 0) gets a time. The
  payload is a byte pattern (`i & 0xff`); a reply whose payload differs
  prints ` (corrupted)` after the time.
- Echo identifier: `getpid() & 0xffff`. A raw socket sees every ICMP
  packet: only echo replies (type 0, or 129 for IPv6) with our identifier
  count; everything else (our own requests on loopback, other pings'
  replies, errors) is skipped silently. Duplicate replies (a seq already
  answered) print ` (DUP!)` and don't count as received.
- Interval 1 s; seq starts at 1. With `-c`, after the last request it waits
  up to 2 s for the replies still missing, then stops.
- Statistics, on stop:
  `--- HOST ping statistics ---`
  `T packets transmitted, R received, L% packet loss` (L integer, rounded
  down), and when R > 0:
  `round-trip min/avg/max = a/b/c ms` (3 decimals).
- Exit status: 0 if any reply came, 1 if none, 2 on errors (usage,
  `ping: HOST: <gai_strerror text>` for a failed lookup, a socket or send
  error named with `perror`-style text). A send error mid-run (e.g. no
  route: Wi-Fi down) prints once per seq and counts as transmitted-not-
  received; the run goes on.

## Steps

1. `programs/ping/`: `ping.c` (options, lookup, socket, the poll loop,
   termios, output) and `ping_icmp.c`/`ping_icmp.h` (pure logic, no I/O:
   checksum, building an echo request, parsing a received packet for v4/v6
   into {type, id, seq, ttl, payload ok}, the statistics accumulator and its
   text). `rom.cmake` picks the folder up by itself (as `i2c` and `mq`);
   update `programs/README` (the `/sys` listing).
2. Host test `programs/ping/test/test_ping.c`, wired into `kernel/Makefile`'s
   `test` target like `sh`'s tests (see below).
3. Board: `test/board/ping.t` and an interactive check for Ctrl-C
   (below). Docs: `programs/README`; a `ping` paragraph in
   `.claude/modules/kernel/networking.md` (or a new `modules/apps/ping.md` if
   it grows past a paragraph).
4. Full battery once, commit with `Decisions:`/`Open questions:`, push,
   remove the lock, delete this plan, check 8.14.

## Tests

Host (`make test`), `test_ping`:
- Checksum: RFC 1071 example bytes, odd length, all-ones/zero data.
- Build a request (id, seq, size 0/56/1472): type 8, checksum verifies to 0,
  pattern payload.
- Parse IPv4: IHL 5 and IHL > 5 (options), TTL read, our id/seq; wrong id,
  type 8 (our own request), ICMP error types, short packets (shorter than
  the IP header, than IHL, than 8 bytes of ICMP) all rejected without
  reading past the end; a bad payload flagged.
- Parse IPv6: no header; type 129 accepted, 128 skipped.
- Statistics: 0 sent; 3 sent 0 received (100%, no rtt line); 3/2 (33%);
  min/avg/max text; DUP doesn't count.

Board, `test/board/ping.t` (Wi-Fi not needed; loopback):
- `ping -c 3 127.0.0.1`: header, three `icmp_seq=1..3 ttl=\d+ time=` lines,
  `3 packets transmitted, 3 received, 0% packet loss`, rtt line, `? 0`.
- `ping -c 2 ::1`: two lines without `ttl=`, `? 0`.
- `ping -c 1 -s 0 127.0.0.1` and `-s 1472`: one reply each, `8 bytes` /
  `1480 bytes`.
- `ping`, `ping -c 0 x`, `ping -s 1473 x`, `ping -z x`: usage, `? 2`.
- `ping nosuchhost.invalid`: `ping: nosuchhost.invalid: ...`, `? 2`.
- Ping's stdin not a terminal: `echo | ping -c 1 127.0.0.1` works, `? 0`.

Board, interactive (`test_ping.py` or an added case in `test_terminal.py`):
- `ping 127.0.0.1`, wait for two replies, send 0x03: statistics printed,
  prompt back, `echo $?` gives 0; then a plain Ctrl-C at the next running
  `sleep 5` still ends it with 130 (termios restored).

By hand, once Wi-Fi is up (`wifitest connect SSID PASS`), not in the
battery: `ping -c 3` the router's address, `ping -c 3` a name (DNS through
the router), and a ping running while the router is turned off and on
(errors or losses, then replies again).

## Left open

- A `ping` ended by force (`kill` from elsewhere) can't restore termios:
  `ISIG`/`ICANON`/`ECHO` stay off, and `sh` saves whatever it finds as its
  "cooked" mode at each prompt (`programs/sh/sh.c`, the line editor), so
  Ctrl-C stays dead in that terminal. Candidate fix, outside this task: `sh`
  resets the terminal to the default modes after a child ends by a signal.
  Mention to Andre; record in OPEN_QUESTIONS if not fixed.
- Printing ICMP errors (destination unreachable, time exceeded) for our
  requests, as Linux does: skipped for now.
- Options left out (`-i`, `-t`, `-W`, `-w`, `-q`, `-4`/`-6`, `-f`): add
  when a need shows up.
- A name with both A and AAAA records uses whichever `getaddrinfo` lists
  first; check which on the board and record it.
