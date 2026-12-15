# SDK util library (`sdk/util/`; task 16.26)

Helpers that several programs shared as copies, now one library compiled into each program that uses it (one source per header, like `sdk/wav/`). Behavior: `doc/developer/util.md`. Plan: `util-path.md` (16.26b).

## Code map

- `sdk/util/net_util.h`, `net_util.c`: connect with timeout and cancel fd, TCP listen/accept, blocking flag, monotonic ms (16.26a; `ACE_UTIL_NET` in `sdk/ace.mk` and `sdk/ace-program.cmake`; `program_sources_<name>` in `kernel/main/rom.cmake` for ssh, gopher, telnet, nc, fetch, httpd, telnetd).
- `sdk/util/test/test_net_util.c`: host test on the loopback (`test/host.mk`).

## Decisions

See DECISIONS "Shared helpers (16.26)".
