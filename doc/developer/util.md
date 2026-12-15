# Util library (`sdk/util/`)

Small helpers that several of the system's programs share, as an SDK library: its
sources are compiled into each program that uses them (a static part of your program,
not the kernel's ABI, no stability promise beyond the SDK's). One source file per
header, so a program pays only for what it uses.

## Using it

Add the library's source to the program's sources: `SOURCES ${ACE_UTIL_NET}` in
CMake, `$(ACE_UTIL_NET)` as a prerequisite in make, as for [WAV](wav.md). The header
path (`-I sdk/util`) is already in the SDK's flags.

| Header | Source variable | What |
|---|---|---|
| `<net_util.h>` | `ACE_UTIL_NET` | sockets: connect with a timeout, listen, accept |

## `<net_util.h>`

```c
int net_connect_to(const struct addrinfo *ai, int timeout_ms, int cancel_fd);
int net_listen_tcp(int port, int backlog);
int net_accept(int listener, char ip[16], uint32_t *addr);
int net_set_blocking(int fd, bool blocking);
uint32_t net_now_ms(void);
```

- `net_connect_to` returns a **blocking** socket connected to `ai`, or -1 with `errno`
  set. It waits at most `timeout_ms` (-1: as long as the stack takes) and fails with
  `ETIMEDOUT`. If `cancel_fd` (-1: none) becomes readable it gives up with `ECANCELED`;
  the readable byte stays unread, the caller drains it. A reset that answers the SYN is
  reported as `ECONNREFUSED`, as on Unix.
- `net_listen_tcp` returns a **nonblocking** IPv4 TCP socket listening on `port` of
  every address (`SO_REUSEADDR`), or -1 with `errno` set.
- `net_accept` takes the next connection from a listener as a **nonblocking** socket.
  `ip` gets the peer's address as text (`"?"` if unknown), `*addr` in host order. It
  returns -1 with `errno` set; `EAGAIN` means none is waiting.
- `net_set_blocking` sets or clears `O_NONBLOCK`: 0, or -1 with `errno` set.
- `net_now_ms` is a monotonic clock in milliseconds. It wraps after about 49 days: compare
  two readings with `(int32_t)(a - b)`.

Used by `ssh`, `gopher`, `telnet`, `nc`, `fetch` (connect), `httpd` and `telnetd`
(listen, accept, clock).
