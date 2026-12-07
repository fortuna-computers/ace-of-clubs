# Plan: task 8.9, `telnet` client

Planned 2026-12-06 with Andre. A fresh session develops it: read this file,
`.claude/modules/kernel/networking.md` and the socket sections of
`syscalls.md`; follow the steps; ask Andre before departing from them.
When done, delete this file in the same commit (decisions and open questions
go in the commit message, as usual) and mark 8.9 implemented in `TASKS.md`.

**Needs 8.8 (sockets) and 8.4 (`nc`, for the board tests) developed first**
(`.claude/plans/sockets.md`, `.claude/plans/netutils.md` while they are not).
This plan uses only what they give: TCP sockets, non-blocking `connect` then
`poll` POLLOUT and `SO_ERROR`, `send`/`recv`, `getaddrinfo`, `inet_ntop`,
`poll` on a socket and stdin, plus termios (`ICANON`, `ECHO`, `ISIG`,
`ICRNL`, `VMIN`/`VTIME`) and `ioctl(TIOCGWINSZ)`. No kernel change is
planned; if one turns out to be needed, ask first.

## Goal

`telnet HOST [PORT]` in `/sys`: an interactive Telnet (RFC 854) client for
Unix logins, BBSes, MUDs and the like (telehack.com, towel.blinkenlights.nl),
and for talking to plain TCP services by hand.

## Decisions taken (Andre's choices, 2026-12-06)

1. **Our own program**, not BSD/netkit telnet (large, old, a new dependency)
   nor toybox's (DECISIONS "No toybox for networking"). Built like `nc`: a
   pure, host-tested protocol part and a thin I/O part.
2. **Ctrl-] quits at once.** No `telnet>` prompt and no local commands:
   Ctrl-] (0x1D) typed in the session closes the connection and exits.
3. **Options: ECHO, SGA, TTYPE, NAWS, BINARY.** Everything else is refused.
4. **TTYPE offers a list** (RFC 1091 cycling): `XTERM-16COLOR`, `XTERM`,
   `ANSI`. Each server `SEND` gets the next name; past the end, the last
   name is repeated (the RFC's "end of list" signal). The list starts over
   when the server turns TTYPE off and on again.
5. **Line mode vs character mode follows the server's ECHO.** Until the
   server `WILL ECHO`, the terminal stays cooked: our TTY echoes and edits the
   line, and the whole line goes out at Enter. Once the server echoes, the
   terminal goes raw and each key is sent as typed. If the server later
   `WONT ECHO` (e.g. after a password prompt), back to cooked. Enter sends
   CR LF in both modes (RFC 854's end of line).

## Behavior (Claude's choices, following BSD telnet)

Usage: `telnet host [port]`. Port numeric, 1..65535, default 23 (no service
names, as `nc`). Any option, a wrong argument count or a bad port:
`usage: telnet host [port]` on stderr, exit 2.

Connecting:
- `getaddrinfo(host, port, {AF_UNSPEC, SOCK_STREAM})`; failure:
  `telnet: HOST: <gai_strerror>`, exit 1.
- For each address: `Trying ADDR...` on stdout, connect non-blocking, `poll`
  POLLOUT with no timeout of our own (the stack's), `SO_ERROR`. On failure
  `telnet: connect to address ADDR: <strerror>` and the next address; all
  failed: exit 1.
- Connected: `Connected to HOST.` then `Escape character is '^]'.`
- The client is **passive**: it sends no option request of its own, only
  answers the server's (so a plain TCP port such as 80 or 25 sees no Telnet
  bytes unless it starts negotiating). This is BSD telnet's behavior on a
  non-23 port; we use it on every port, which is also fine for real telnetd
  (it always asks).

Option answers (the "Q method" of RFC 1143 is not needed: we never initiate,
so answering each request once per state change avoids loops — answer a
`DO`/`WILL` only when it changes our recorded state):
- Server `WILL ECHO` → `DO ECHO`, go raw. `WONT ECHO` → `DONT ECHO`, go cooked.
- Server `WILL SGA` → `DO SGA`. Server `DO SGA` → `WILL SGA`.
- Server `DO TTYPE` → `WILL TTYPE`; then each `SB TTYPE SEND` →
  `SB TTYPE IS <name> SE` (decision 4).
- Server `DO NAWS` → `WILL NAWS` and at once `SB NAWS <cols16> <rows16> SE`
  (from `ioctl(0, TIOCGWINSZ)`, 80x24 if stdin is not a terminal; a 0xFF byte
  in the size is doubled). No SIGWINCH here, so the loop rechecks the size at
  least once a second (poll timeout 1000 ms) and sends a new `SB NAWS` when it
  changed.
- `WILL BINARY` → `DO BINARY`; `DO BINARY` → `WILL BINARY`. Binary only
  changes the CR handling below (no CR NUL / CR LF rewriting of our output).
- Any other `WILL x` → `DONT x`; any other `DO x` → `WONT x`; `WONT`/`DONT`
  of something already off → nothing.
- Other commands (`NOP`, `DM`, `GA`, `AYT`, `IP`, `BRK`, ...) from the
  server are ignored. `IAC IAC` is a data byte 0xFF.

Data from the server to stdout: Telnet commands removed; outside BINARY,
`CR NUL` becomes `CR` (the `CR LF` pair is passed through as is; the
terminal handles it). Written with all bytes (loop on short writes).

Data from stdin to the server:
- 0xFF doubled (`IAC IAC`).
- Raw (character) mode: termios saved, then `ICANON`, `ECHO`, `ISIG`,
  `ICRNL` off, `VMIN` 1, `VTIME` 0. Read what is there (up to 256 bytes); a
  0x1D byte anywhere quits (bytes before it are sent first). CR from the
  keyboard → `CR LF` (outside BINARY; in BINARY, `CR` as is is also fine —
  keep `CR LF`, Linux telnetd accepts both). Ctrl-C, Ctrl-D, Ctrl-Z go to the
  server as bytes.
- Cooked (line) mode: the saved (normal) termios. Each line read ends in
  `\n`, sent with `\n` → `CR LF`. A 0x1D in the line quits (so Ctrl-] works
  in line mode only followed by Enter: our TTY has no `VEOL`; see Open
  questions). Ctrl-C ends `telnet` the usual way (130) through ISIG, which is
  the quick escape there. A `read` of 0 (Ctrl-D at the start of a line) is
  ignored: the session goes on.
- stdin not a terminal (a pipe or file): termios left alone, no mode
  switching; bytes are sent as read with `\n` → `CR LF`; at EOF stop reading
  stdin and keep printing the server's output until it closes (as `nc`, but
  no `shutdown`: a Telnet session has no half-close). This is what the board
  tests use.

Ending:
- Server closes (`recv` 0) or `recv` fails: termios restored, then
  `Connection closed by foreign host.` on stdout, exit 0 (closed) or
  `telnet: <strerror>`, exit 1 (error).
- Ctrl-]: termios restored, `Connection closed.`, exit 0.
- Termios is restored on every exit path after it was changed.

## Structure

- `programs/telnet/telnet_proto.c`/`.h`: pure, no I/O. A state machine fed
  server bytes (`telnet_from_net(state, in, n, out_data, out_reply)`: data
  for the terminal and bytes to send back), plus the stdin side
  (`telnet_from_user(state, in, n, out)`: escaping, CR LF, the 0x1D quit
  signal) and `telnet_naws(state, rows, cols, out)`. The state records each
  option's on/off, the TTYPE index, BINARY, and a "mode changed" flag the
  I/O part reads to switch termios. Exact function shapes are the
  developer's call; keep them small and buffer-based.
- `programs/telnet/telnet.c`: arguments, lookup and connect, termios, the
  `poll` loop (stdin, socket, 1 s timeout for NAWS), messages.
- `rom.cmake` picks the folder up by itself (as `nc`).

## Steps

1. `telnet_proto.c`/`.h` and the host test
   `programs/telnet/test/test_telnet_proto.c`, wired into `kernel/Makefile`'s
   `test` target like `nc`'s and `sh`'s tests.
2. `telnet.c`.
3. Board: `test/board/telnet.t` (below). Docs: `programs/README` (the `/sys`
   listing); a short "telnet" paragraph in
   `.claude/modules/kernel/networking.md` next to the netutils one (or
   `modules/apps/telnet.md` if it grows).
4. Full battery once, commit with `Decisions:`/`Open questions:`, push,
   remove the lock, delete this plan, check 8.9 in `TASKS.md`.
5. Ask Andre to try it on the real keyboard and screen against a real server
   (telehack.com or towel.blinkenlights.nl; a Linux telnetd if he has one):
   login, a full-screen program (`vi`/`top` remotely, NAWS after a font or
   resolution change), colors, Ctrl-] in both modes.

## Tests

Host (`make test`), `test_telnet_proto`:
- Plain data passes through; `IAC IAC` → 0xFF; a command split across two
  calls (`IAC` at the end of one buffer, the rest in the next; also inside
  `SB ... SE`) is handled.
- Each answer of the option table above, and no answer to a repeated
  request (no loops); unknown `DO`/`WILL` refused; `WONT`/`DONT` of an off
  option silent.
- `WILL ECHO` sets raw mode, `WONT ECHO` back to cooked (mode flag).
- TTYPE: three `SEND`s give the three names, a fourth repeats `ANSI`.
- NAWS: the right bytes for 24x80, a size with a 0xFF byte doubled.
- `CR NUL` → `CR` outside BINARY, untouched in BINARY.
- From the user: 0xFF doubled, CR → CR LF (raw), `\n` → CR LF (line),
  0x1D signals quit and the bytes before it are still returned.

Board, `test/board/telnet.t` (loopback, Wi-Fi not needed; `nc` as the
server; a writable directory and `sleep 1` after starting a listener, as
`net.t`; byte checks through `od -An -tx1`, sbase's `od`):
- Plain service: `echo reply | nc -l 5100 &`, `telnet 127.0.0.1 5100 <
  EMPTY` prints `Trying 127.0.0.1...`, `Connected to 127.0.0.1.`, `reply`,
  `Connection closed by foreign host.`, `? 0`.
- Line ending and passivity: `nc -l -w 2 5101 > F &`, `echo hi | telnet
  127.0.0.1 5101` (telnet reads EOF and waits; the server ends after 2 idle
  seconds and closes); `F` holds exactly `68 69 0d 0a` (no Telnet bytes
  sent).
- Negotiation: a file with `IAC DO TTYPE`, `IAC SB TTYPE SEND IAC SE`,
  `IAC DO NAWS`, `IAC WILL SGA`, `IAC DO 0x27` (an unknown option),
  written with `printf '\377...'` (check sbase's `printf` does octal
  escapes; otherwise a tiny file in `programs/tests/`), served by
  `nc -l -w 2 5102 < REQ > ANS &`; the client's stdin empty. `ANS` holds
  `WILL TTYPE`, `SB TTYPE IS XTERM-16COLOR SE`, `WILL NAWS`, an `SB NAWS`
  (24x80 since stdin is not a terminal), `DO SGA`, `WONT 0x27`.
- Bad usage (`telnet`, `telnet h 0`, `telnet -x h`) → `? 2`; unknown host
  → `? 1` with the `telnet: ...` line; refused port (nothing listening)
  → `? 1`.
- Raw mode is not covered by the battery (needs the real terminal): left to
  step 5.

## Open (record in OPEN_QUESTIONS if still open after development)

- Ctrl-] in line mode works only followed by Enter (no `VEOL` in our TTY);
  Ctrl-C is the immediate escape there. Adding `VEOL` to the TTY would fix
  it: a kernel change, ask Andre if it matters in practice.
- A `telnet` killed from kshell while raw leaves the terminal raw unless the
  kernel resets termios on process exit; check how `proc_termios.c` behaves
  and note it (`ping` has the same question).
- Ctrl-D in line mode is ignored; BSD telnet sends the EOF character to the
  server in some modes. Revisit if a real service needs it.
