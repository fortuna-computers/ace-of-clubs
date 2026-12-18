# Wi-Fi and network

The ESP32-S3 has a Wi-Fi radio (station mode: it joins your router). Once it has
an address, programs can use TCP, UDP, IPv4 and IPv6 sockets, and the network
tools below.

## Connecting

From the shell, with [`wifi`](apps/shell/wifi.md):

```sh
wifi scan                       # the networks around, strongest first
wifi connect                    # pick one from a scan; asks for the password
wifi connect MyNetwork secret   # or name it
wifi                            # state, network, addresses
```

The network is remembered and joined again at every boot. `wifi off` switches
the radio off (and keeps it off across boots), `wifi on` switches it on, and
`wifi forget` removes the saved network.

From the desktop, open the Wi-Fi drop-down in the menu bar and choose
**Configure...**: the [Wi-Fi configuration window](apps/gui/wificonf.md) shows
the status, scans, and takes the password.

Two settings matter: `wifi.hostname` (the name given to the router) and
`wifi.enabled`. See [Configuration](configuration.md).

## The clock (NTP)

The computer can set its clock from the network. The clock holds UTC; tell it
your time zone as an offset and it shows local time:

```sh
config set clock.utc_offset -03:00
ntp sync
```

Without `clock.utc_offset` the zone is UTC, and NTP works all the same. There
is no daylight saving: change the offset when the clock changes. After that
the clock syncs by itself every `ntp.interval` seconds and each time Wi-Fi
gets an address. See [ntp](apps/shell/ntp.md).

## Network programs

| Program | What it does |
|---|---|
| [`wifi`](apps/shell/wifi.md) | join and leave networks |
| [`ntp`](apps/shell/ntp.md) | the network clock |
| [`host`](apps/shell/host.md) | the addresses a name resolves to |
| [`ping`](apps/shell/ping.md) | ICMP echo requests |
| [`nc`](apps/shell/nc.md) | send and receive bytes over TCP or UDP |
| [`telnet`](apps/shell/telnet.md) | a Telnet client |
| [`telnetd`](apps/shell/telnetd.md) | a Telnet server: a shell over the network |
| [`ssh`](apps/shell/ssh.md) | an SSH client: a remote shell or command |
| [`fetch`](apps/shell/fetch.md) | HTTP and HTTPS downloads, like `curl` |
| [`ftp`](apps/shell/ftp.md) | an FTP client: URLs and an `ftp>` prompt |
| [FTP window](apps/gui/ftp.md) | the same in a two-pane window |
| [`gopher`](apps/shell/gopher.md) | a Gopher browser |
| [Gopher window](apps/gui/gopher.md) | the same in a window |

HTTPS checks the server's certificate against the certificates built into the
firmware, and compares dates with the clock: if the clock is wrong, HTTPS
fails. There is no SSH client yet.

Programs of your own can use sockets, name lookup and TLS: see the
[developer documentation](../developer/README.md).
