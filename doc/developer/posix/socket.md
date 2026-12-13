# sys/socket.h

BSD sockets on lwIP. A socket is a file descriptor, so `read`, `write`, `close`, `poll`, `dup2` and `fcntl` work on it. TCP, UDP, IPv4, IPv6 and raw ICMP are available when Wi-Fi is connected; loopback works without it. Address structures are in `netinet/in.h`, `netinet/tcp.h` and `arpa/inet.h`.

## Functions

**Supported:** `socket`, `bind`, `listen`, `accept`, `connect`, `shutdown`, `send`, `recv`, `sendto`, `recvfrom`, `sendmsg`, `recvmsg`, `getsockopt`, `setsockopt`, `getsockname`, `getpeername`

**Not supported:** `socketpair`, `accept4`, `sockatmark`, `AF_UNIX`

## Different from POSIX

- `ioctl(fd, FIONBIO, ...)` and `fcntl(O_NONBLOCK)` make a socket non-blocking.
- `close(1); dup(s)` does not move the stream behind standard output; use `dup2`.
- For TLS, see [ace/tls.h](../ace/ace-tls.md): the kernel turns a connected socket into a TLS one.
- Sockets count against the 16 descriptors of a process, and the system has a limited number in all.

## Example

See [the TCP example](../examples/ex-tcp.md).
