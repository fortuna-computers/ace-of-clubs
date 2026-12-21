# Networking

Networking is the `net` module (`kernel/net/`), built on ESP-IDF's **lwIP** stack
and the ESP32-S3's Wi-Fi radio, with mbedTLS for TLS. Programs see it as BSD
sockets, name lookup, `ace_wifi_*`, `ace_ntp_*` and `ace_tls_*`.

## Wi-Fi

Station mode only: the board joins a router.

- `net_init` (after the SD card, so the settings count) starts NVS, the network
  interface and the Wi-Fi driver, with power saving off (the default adds 100 ms or
  more to incoming packets). One network is saved, in flash (the `nvs` partition).
- The state is OFF, IDLE, CONNECTING or CONNECTED. If `wifi.enabled` is not `no`,
  the radio starts even with no saved network (so a scan works), and connects if
  one is saved.
- **Retry.** A disconnect reason maps, through one table (`net_policy.c`,
  host-tested), to a text and an action: retry after 1, 2, 4... up to 60 seconds,
  give up (a wrong password: wait for the user), or ignore (our own disconnect).
- A **scan** is killable: it waits in 100 ms steps that ask whether the caller was
  told to stop. Up to 32 networks are kept, strongest first.
- The radio costs about 49 KB of internal RAM.

## Sockets

- BSD sockets over lwIP: TCP, UDP, IPv4, IPv6 and raw ICMP. A socket is a file
  descriptor (the `socket` file kind). Every lwIP socket is made non-blocking, so no
  task ever waits inside lwIP and a kill never finds one there; the file kind
  retries in 10 ms steps, asking whether the process was told to stop.
- `kernel/net/net_sock.c` is the only file that includes lwIP's socket headers.
  Because the SDK's and lwIP's headers use the same names, `net_abi.h` lists every
  number, size and field offset the SDK states, and static assertions in both
  places check them.
- A refused connection (lwIP reports a reset) becomes `ECONNREFUSED`.
- At most 24 sockets in the whole system (`ENFILE`), within 32 descriptors per
  process. ESP-IDF has one table of 64 descriptors for every file and socket of
  the system; lwIP keeps its top 24 for sockets, which leaves 40 for files.
  kshell's `ps` prints how many of those 40 are open. An idle loopback TCP connection costs about 3 KB of internal RAM.
- The resolver copies lwIP's `getaddrinfo` result into the process's own memory.
  Services are port numbers only; there is no reverse lookup.

## TLS

`ace_tls_start(fd, ...)` upgrades a connected TCP socket **in place**: the kernel
runs the mbedTLS session, which belongs to the descriptor (the last close sends
`close_notify`; it is also cleaned up when the process ends). TLS 1.2 and 1.3,
client only, at most 12 sessions in the whole system. The certificate chain is
checked against Mozilla's CA bundle in flash, with the hostname and the dates, so
the clock has to be right. See [ace/tls.h](../developer/ace/ace-tls.md).

## NTP

While Wi-Fi is connected the kernel asks an NTP server when the link gets an
address, and then every `ntp.interval` seconds, and sets the system clock and the
clock chip, through `clock_set`. The clock holds UTC, so the server's time is stored as it is;
`clock.utc_offset` only sets the zone (unset: UTC, and NTP works). The clock
is stepped, never slewed. See [ace/ntp.h](../developer/ace/ace-ntp.md).

## Policy and mechanism

The kernel provides the mechanism (sockets, TLS, the clock); everything else is a
program: `wifi`, `ping`, `nc`, `host`, `telnet`, `telnetd`, `httpd`, `ssh`, `fetch`, `gopher` and the Wi-Fi
window, and the Lua modules `socket` and `ssl`. See
[Wi-Fi and network](../user/network.md).

Pages: [kernel-net](modules/kernel-net.md).
