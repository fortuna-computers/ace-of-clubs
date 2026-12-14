# Plan 8.6b1: shared remote-access settings (`programs/lib/remote/`), telnetd moved to `[remote]`

Goal: one password and one LAN filter for every remote server. The code telnetd has for them
moves to a private library that httpd (8.6b2) will also compile in; telnetd reads
`remote.password` and `remote.allow` instead of `telnetd.password`/`telnetd.allow`.
One layer (programs), effort S.

## Decisions
See networking.md, DECISIONS "HTTP file server (8.6b) planned" (the `[remote]` section and the
library's place). What the code needs besides:

```c
// programs/lib/remote/remote.h: shared by our network servers (telnetd, httpd).
#pragma once
#include <stddef.h>
#include <stdint.h>

#define REMOTE_PASSWORD_MAX 64

// addr: the peer's IPv4 address in host order. allow_any: 1 for `remote.allow = any`.
// Under `lan` only 127/8, 10/8, 172.16/12, 192.168/16 and 169.254/16 pass.
int remote_allowed(uint32_t addr, int allow_any);

// Equal strings, in time that depends on the longer length only.
int remote_secure_equal(const char *a, size_t alen, const char *b, size_t blen);

// "1".."65535" -> 0 and *port; anything else -> -1.
int remote_parse_port(const char *s, int *port);

typedef struct {
    char password[REMOTE_PASSWORD_MAX + 1];
    int allow_any;
    int port;
} remote_conf_t;

// Reads remote.password, remote.allow and PROG.port (default_port if unset). On a bad or
// missing setting prints the error on stderr, prefixed "PROG: ", and returns -1.
int remote_conf_load(const char *prog, int default_port, remote_conf_t *c);
```

- `remote.c`: `remote_allowed`, `remote_secure_equal`, `remote_parse_port` (pure, host-tested).
  `remote_conf.c`: `remote_conf_load` (calls `ace_config_get`/`ace_config_has`; board-tested
  through telnetd.t, not host-tested).
- Error texts (keep telnetd's current shape, `programs/sh/telnetd/telnetd.c:471-489`):
  `telnetd: no password set (config set remote.password ...)`,
  `telnetd: remote.allow: 'x' is not lan or any`, `telnetd: telnetd.port: 'x' is not a port`.
- No fallback to the old `telnetd.*` keys (they are days old, only on Andre's board).

## Steps
1. Create `programs/lib/remote/remote.h`, `remote.c`, `remote_conf.c`. Move the bodies of
   `telnetd_allowed` (`programs/sh/telnetd/telnetd_addr.c`) and `telnetd_secure_equal`
   (`telnetd_auth.c:17`) there under the new names. Delete `telnetd_addr.[ch]`;
   `telnetd_auth.c` calls `remote_secure_equal` (keep `TELNETD_PASSWORD_MAX` or alias it to
   `REMOTE_PASSWORD_MAX`, one of them, not both).
2. `telnetd.c` `main`: replace the password/allow/port block with `remote_conf_load("telnetd", 23, &c)`;
   `-p` still wins over `telnetd.port` (parse it with `remote_parse_port`).
3. Build: `programs/lib/` is not in `rom_subdirs` (the `rom_subdirs` line in `kernel/main/rom.cmake`), so it isn't
   packed. In `rom.cmake` next to the other extra sources ("Extra sources per program"), add
   `set(program_sources_telnetd <lib>/remote.c <lib>/remote_conf.c)` and
   `set(program_cflags_telnetd -I <lib>)` (check how `program_cflags_*` and `program_sources_*`
   are applied; if a program's cflags already exist, append).
4. Host tests (`test/host.mk:255-265`): replace `test_telnetd_addr` with `test_remote`
   (`programs/lib/remote/test/test_remote.c`): the old addr cases, the secure_equal cases moved
   from `test_telnetd_auth.c:22-27`, and `remote_parse_port` ("1", "65535", "0", "65536", "",
   "23x", "-1", " 23"). `test_telnetd_auth` gains the remote sources.
5. `test/board/telnetd.t`: `telnetd.password` → `remote.password`, `telnetd.allow` →
   `remote.allow`, the expected error texts. Unset `remote.*` at the end as today's file does
   for its keys.
6. Docs: `doc/user/apps/shell/telnetd.md` (settings table and example: `remote.password`,
   `remote.allow`; say the same settings serve httpd), `doc/user/configuration.md` (a `[remote]`
   section if the page lists sections). networking.md line 47: `telnetd_addr.c` → the library;
   add `programs/lib/remote/` to the "Network programs" paragraph. OPEN_QUESTIONS "telnetd (8.6a)"
   names `programs/telnetd/`: fix to `programs/sh/telnetd/` while there.

## Tests
- `make test` (test_remote, test_telnetd_auth), the firmware builds, `BOARD_TEST_ARGS="telnetd config" make board-test`.

## Open
Nothing.
