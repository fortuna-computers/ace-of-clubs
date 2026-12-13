# poll.h and sys/select.h

Waiting for several descriptors at once.

## Functions

**Supported:** `poll`, `select`

**Not supported:** `ppoll`, `pselect`, `epoll_create`

## Different from POSIX

- Descriptors that never wait (files and directories) always report `POLLIN | POLLOUT`. `POLLPRI` and the band flags are never reported.
- A pipe's write end is `POLLOUT` when 512 bytes are free.
- `poll` takes at most 64 entries (`EINVAL` beyond that).
- `select` leaves the `timeout` unchanged (Linux lowers it).
- The values of the `POLL*` constants are ESP-IDF's, not Linux's: always use the names.
