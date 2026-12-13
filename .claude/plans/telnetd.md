# Plan: telnet server `telnetd` (task 8.6a)

## Goal
A Telnet server on the board, so a shell can be reached over Wi-Fi from the Pi or a
laptop (`telnet <board>`). This also solves the bench problem: UART0 is wired either
to the graphics card or to the Pi's USB bridge. Each session is a `/sys/sh` on a pty.
Services don't exist yet (3.14), so telnetd runs in the foreground and is started by
hand (`telnetd &`).

## Decisions
The entry is `networking.md` "telnet server (8.6a) planned" (one process with one `poll`
loop, 4 sessions, password, LAN filter, options). This plan adds only what the code needs.

- **Program:** `programs/telnetd/`, installed as `/sys/telnetd`. If task 1.7 (ROM
  layout) is done by then, use `programs/sh/telnetd/` and `/sys/sh/telnetd`.
  Usage: `telnetd [-p PORT]`. Exit codes: 0 never (it runs until killed), 1 for a
  setup error (no password, bind/listen failed), 2 for a usage error.
- **Settings** (`ace_config_get`, read once at start):
  - `telnetd.port`: default 23. `-p` overrides it.
  - `telnetd.password`: required. Unset or empty: print
    `telnetd: no password set (config set telnetd.password ...)` to stderr and exit 1.
  - `telnetd.allow`: `lan` (default) or `any`. Any other value is a setup error:
    `telnetd: telnetd.allow: 'x' is not lan or any`, exit 1.
- **LAN filter** (`allow = lan`): the peer's IPv4 address is in 127/8, 10/8, 172.16/12,
  192.168/16 or 169.254/16. Anything else is closed right after `accept`, with no bytes
  sent, and logged as `rejected`. The server listens on IPv4 `INADDR_ANY` only.
- **Limits:** `TELNETD_MAX_SESSIONS 4`. A fifth connection gets `too many sessions\r\n`,
  then close.
- **Login:** on connect, send the option requests (below), then
  `Ace of Clubs telnet\r\n` and `Password: `. Keyboard bytes are collected (no echo; the
  server has said WILL ECHO) up to CR or LF; at most 64 bytes, and bytes past that are
  dropped while the line keeps being read, so a long line counts as wrong. Wrong: `\r\nLogin incorrect\r\n`,
  then a 2 s pause in which input is discarded, then `Password: ` again. On the 3rd wrong
  try: `Login incorrect\r\n` and close. 60 s from connect without a correct password:
  `\r\ntimed out\r\n` and close. The comparison is constant-time (XOR over the longer
  length, the length difference folded in). The pty is opened only after login, so
  the debug console's pty mirror never sees the password.
- **Telnet options:** the server sends `IAC WILL ECHO`, `IAC WILL SGA`, `IAC DO NAWS`,
  `IAC DO TTYPE` at connect. On `WILL TTYPE` it sends `IAC SB TTYPE SEND IAC SE` once
  and takes the first `IS` answer, lowercased and at most 31 bytes, as `TERM`. If none
  has arrived by the end of login, `TERM=xterm-16color`. BINARY: accept `DO`/`WILL`
  BINARY (reply WILL/DO once). Any other `DO x` gets `WONT x`, any other `WILL x` gets
  `DONT x`. Never answer an answer: track per-option state so there are no negotiation
  loops (RFC 1143 "Q method" lite: only reply when the state changes).
- **NAWS:** each `SB NAWS w w h h` → `ioctl(master, TIOCSWINSZ)`. One that arrives before
  the pty exists is kept and applied when the pty opens. The default size is 80x24.
- **Input to the pty:** CR LF → CR, CR NUL → CR, CR alone → CR (the pty's line
  discipline makes Enter of it); `IAC IAC` → 0xFF; commands and SB stripped. `IAC IP`
  → the byte 0x03 (Ctrl-C), `IAC EC` → 0x7F, `IAC EL` → 0x15; other commands (NOP, AYT,
  BRK, AO, GA, DM) ignored.
- **Output to the network:** 0xFF → `IAC IAC`. LF → CR LF only if the pty doesn't
  already send CR LF: check the pty's output processing first (`tty_pty.c`, OPOST/ONLCR).
  If it does, send the bytes as they are and say so in the commit.
- **The shell:** `openpty(&m, &s, NULL, NULL, &ws)`, then `posix_spawn` `/sys/sh` with
  fds 0-2 = the slave (spawn file actions or `dup2` around the spawn, whichever the SDK
  supports; see how `programs/term/` starts its shell) in a new process group, `PATH` and
  `HOME` from telnetd's environment (init's), `TERM` per session. The working directory is
  `$HOME`, falling back to `/`, as init does (3.13). Close the slave in telnetd after
  the spawn. The master is `O_NONBLOCK`-agnostic (it ignores the flag): only read it
  when `poll` says `POLLIN`.
- **Ends:** sh exits → the master reads EIO or polls POLLHUP → flush, close the socket and
  the master, `waitpid` the child (reap with `WNOHANG` on every loop pass too). Socket
  EOF/error → close the master (sh gets the hang-up, exit 129), close the socket, reap.
  telnetd killed → the kernel closes its fds and every sh hangs up.
- **Back-pressure:** each session has a 1 KB buffer per direction. Only poll for reading
  on a source while its buffer to the other side has room, and poll POLLOUT on the
  destination while bytes are waiting. A slow client then slows only its own session.
- **Timers:** `poll` timeout = the nearest session deadline (login 60 s, the 2 s
  pause) or -1 if there is none; use `clock_gettime(CLOCK_MONOTONIC)` if exported, else
  `gettimeofday`.
- **Logs** (stderr, one line each): `telnetd: listening on port N`,
  `telnetd: A.B.C.D: connected | rejected | too many sessions | login failed | logged in | timed out | closed`.
  Never the password.
- **`kshell` in a session:** not blocked (OPEN_QUESTIONS "telnetd (8.6a)").

## Code (new files)
- `telnetd_proto.c/.h`: the server-side Telnet parser and negotiation, with no I/O.
  `telnetd_proto_init(p)`, `telnetd_proto_hello(p, out)` (the 4 requests),
  `telnetd_from_net(p, in, n, data, &data_len, reply, &reply_len)` (data = bytes for the
  pty or the login line, reply = negotiation answers; also reports a new size or `TERM`
  through fields in `p`, with a `changed` flag), `telnetd_to_net(in, n, out)` (IAC
  doubling, plus the CR LF rule if needed). Same buffer conventions as
  `programs/telnet/telnet_proto.h` (chunk sizes, maximum reply size).
- `telnetd_auth.c/.h`: `telnetd_login_t` (line buffer, tries, deadline, pause-until),
  `telnetd_login_feed(l, bytes, n, now, password)` → `NEED_MORE | OK | WRONG | FAILED`,
  `telnetd_login_timer(l, now)` → `TIMED_OUT` or none, and the constant-time compare.
  The texts to send are returned too, so the I/O stays dumb.
- `telnetd_addr.c/.h`: `telnetd_allowed(uint32_t addr_host_order, int allow_any)`.
- `telnetd.c`: args, config, listen, the `poll` loop, the session table, spawn, logs.
- `test/test_telnetd_proto.c`, `test/test_telnetd_auth.c`, `test/test_telnetd_addr.c`:
  host tests wired into `kernel/Makefile` next to `test_telnet_proto`.
- Stack: start at the default 8 KB. If the board test overflows it, add
  `program_stack_size_telnetd` in `rom.cmake` (16 KB, like fetch). Session buffers
  go in the session table, which is a static array, not on the stack.

## Steps
1. Host-tested pure parts: `telnetd_addr`, `telnetd_auth`, `telnetd_proto`, with their
   tests in `kernel/Makefile` (`make test` passes).
2. `telnetd.c`: listen and accept, the LAN filter, the session limit, the login over
   the socket (no pty yet). Try it by hand with `nc 127.0.0.1 2323` from sh.
3. The pty and sh, the relay with back-pressure, NAWS/TTYPE applied, the ends and reaping.
4. Board test `test/board/telnetd.t` (below); add it to `.claude/COVERAGE.md`.
5. Docs: `modules/kernel/networking.md`: a `telnetd` line under "Network programs"
   (files, limits, the test), and turn the decision entry's "planned" into "as built"
   with anything that changed. `doc/`: if the network programs' pages exist
   (12.2c), add a `telnetd` page (usage, settings, LAN only, the clear-text warning, `kshell`
   note); otherwise nothing (12.2c lists it).
6. Delete this plan and update the `TASKS.md` row (move 8.6a to Part 2), in the same commit.

## Tests
**Host** (`make test`):
- addr: each private range in and just outside its edges (9.255.255.255, 11.0.0.0,
  172.15.255.255, 172.32.0.0, 192.167.255.255, 192.169.0.0, 169.253.255.255), 127.0.0.1,
  8.8.8.8 refused under `lan`, everything allowed under `any`.
- auth: right password at the 1st and at the 3rd try; 3 wrong → FAILED; CR LF, LF, CR NUL
  as line ends; an empty line is a wrong try; 65+ bytes is wrong, even if it starts with the
  password; bytes during the 2 s pause discarded; timeout at 60 s exactly, not at 59.9;
  backspace isn't special (a typo is just a wrong try; note it in the doc page).
  Compare: equal, a prefix, longer, empty.
- proto: hello bytes; WILL TTYPE → SEND once; IS answer → TERM lowercased and truncated;
  NAWS with an IAC-doubled 255 inside; a NAWS split across two feeds; DO BINARY → WILL once,
  a repeat → no reply; an unknown DO/WILL → WONT/DONT once; an answer to our own request
  gets no reply (no loop); CR LF / CR NUL / lone CR at a chunk boundary; IAC IAC in data;
  IAC IP → 0x03; to_net doubles 0xFF.

**Board** (`test/board/telnetd.t`, loopback, `telnetd -p 2323 &` with
`config set telnetd.password` set by the test and unset at the end):
- No password set → exit 1 with the message; a bad `allow` → exit 1; usage → exit 2.
- Log in with our `telnet` client, stdin from a pipe
  (`(sleep 1; echo PW; echo 'echo hi-$TERM'; echo exit) | telnet 127.0.0.1 2323`):
  `hi-xterm-16color` (or whatever our client's first TTYPE answer is, lowercased) is in
  the output, and the session ends by itself after `exit`.
- A wrong password 3 times → `Login incorrect` 3 times and the connection is closed.
- 5 clients at once (four held by `sleep` pipes) → the fifth gets `too many sessions`.
- The client killed mid-session → the session's sh is gone (no leftover process: check with
  `ps` if sh has it, otherwise the next login still works and a 4-session fill still
  succeeds, proving the slot and pty were freed).
- `kill` telnetd → its sessions end; after a restart 4 new sessions still open (the
  ptys and sockets were freed).
- `allow = lan` can't be tested on loopback; that's covered by the host tests.

**By hand** (add to COVERAGE "Checks by hand"): from the Pi over Wi-Fi, `telnet <board>`:
log in, `vi` inside (arrows, resize the Pi terminal → NAWS), Ctrl-C stopping `count`,
`exit`; a laptop client (PuTTY or macOS `nc`-less telnet) if handy.

## Open
- Supervision by init and boot start: 3.14 (then telnetd needs no change, apart
  perhaps from logging to the debug console when stderr isn't a terminal).
- `kshell` from a session: OPEN_QUESTIONS "telnetd (8.6a)".
- No IPv6, no TLS (SSH server would be its own task).
