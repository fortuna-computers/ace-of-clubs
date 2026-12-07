# Networking

Part of the kernel. See [design.md](../../design.md) for the overview.

A kernel module for Wi-Fi networking, built on ESP-IDF's lwIP stack and its BSD sockets API.

Related: [drivers](drivers.md) (Wi-Fi).

Roadmap: milestone 8 in `.claude/TASKS.md` (order decided 2026-12-06, DECISIONS). Config storage (7) and `poll()` (6.4) are done.

Notes for the design:
- Wi-Fi + lwIP take roughly 50-100 KB of internal RAM (not PSRAM); measure when 8.1 lands.
- mbedTLS ships with ESP-IDF: TLS (8.11) needs no new dependency, but it costs memory.

## Wi-Fi (task 8.1, done 2026-12-06)

Decisions: DECISIONS "Wi-Fi in the kernel (8.1)", "Wi-Fi settings move to config (8.1)", "Wi-Fi as built (8.1)".

- **Interface.** Kernel: `kernel/net.h` (`net_init`, `net_wifi_connect/on/off/forget/scan/status`). Programs: `<ace/wifi.h>` through `kernel/proc/proc_ace_wifi.c` (errno: ENODEV not started, EINVAL, ENOENT setting not saved, ENETDOWN off, EBUSY, ETIMEDOUT, EINTR). Lua: `ace.wifi_*` ([interpreter](../apps/interpreter.md)).
- **Bring-up** (`net_wifi.c`, `net_init` from `main.c` after the SD card): NVS (erased and started over if full or from another version), `esp_netif` station, `esp_wifi_init` (driver storage FLASH: the one saved network), station mode, power save off (`WIFI_PS_NONE`: the default adds 100+ ms to incoming packets), hostname from `wifi.hostname`. If `wifi.enabled` isn't `no`/`off`/`0`, the radio starts even with no saved network (so scan works); `WIFI_EVENT_STA_START` connects if a network is saved. Boot never waits.
- **States** OFF / IDLE / CONNECTING / CONNECTED, in `s` behind `state_lock`. `api_lock` serializes the control calls. `state_lock` is never held across a driver call, because the event task takes it too.
- **Retry** (`net_policy.c`, host-tested): a disconnect reason maps to a text (`last_error`) and an action through one table: retry after 1, 2, 4... 60 s (one-shot `esp_timer`), give up (wrong password: reasons 15, 23, 202, 204 → IDLE), or ours (8, `ASSOC_LEAVE`: our own disconnect, ignored). Disconnects in OFF or IDLE are ignored too. `IP_EVENT_STA_GOT_IP` resets the wait.
- **Scan** is kill-safe: it starts a non-blocking driver scan under the locks, then waits with no lock held, in 100 ms steps that call the caller's check (`proc_io_check`, which may end a killed process). `WIFI_EVENT_SCAN_DONE` copies up to 32 results (sorted by signal) into `s.scan` and frees the driver's list, whether anyone still waits or not. One scan at a time (EBUSY); `net_wifi_off` ends a waiting scan with ENETDOWN. `ace_wifi_scan` writes straight into the caller's array (`ace_wifi_ap_t` has `net_wifi_ap_t`'s layout, checked by static asserts).
- **Memory**: 49 KB of internal RAM (240 → 191 KB free at boot, radio on, not connected; logged as `net: internal RAM`). Buffers stay in internal RAM; `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` is the fallback if it gets tight.
- **lwIP clash**: lwIP exports `mem_free`, so `kernel/mem`'s became `mem_release`.
- **Tests**: `make test` (`test_net_policy`), `/sys/tests/wifitest` (58 checks; manual modes `status`, `scan`, `connect SSID [PASS]`, `on`, `off`, `forget`), `test/board/wifi.t`. Connecting to a real network is tried by hand.

## Sockets (task 8.8, done 2026-12-06)

Decisions: DECISIONS "Socket API for programs (8.8)"; the rest in the 8.8 commit message (Decisions:).

- **Interface.** Programs: BSD sockets, `<sys/socket.h>`, `<netinet/in.h>`, `<netinet/tcp.h>`, `<arpa/inet.h>`, `<netdb.h>` in `sdk/include` (ours, with lwIP's struct layouts and numbers), plus `fcntl`, `dup`, `dup2`, `ioctl` `FIONBIO`/`FIONREAD`. Kernel: `net.h`'s `net_sock_*`, `net_getaddrinfo`, `net_gethostbyname`, `net_inet_*`; the file kind `file_open_sock` and `file_sock_*` in `file.h`.
- **Modules.** `kernel/net/net_sock.c` is the only file that includes lwIP's socket headers: thin wrappers returning `-errno`. `kernel/file/file_sock.c` is the socket file kind (waiting, `O_NONBLOCK`, timeouts; [open files](files.md) "Socket files"). `kernel/proc/proc_sock.c` (the socket calls) and `proc_netdb.c` (resolver, address text) are what programs call (`sdk/symbols.txt`).
- **ABI check.** One file can't include both lwIP's and the SDK's headers (same names), so `kernel/net_abi.h` lists every number, size and field offset the SDK states (X-macro tables); `net_sock.c` checks lwIP's headers against it and `proc_sock.c` the SDK's (`_Static_assert`s). The kernel sees the SDK's headers first (`sdk/include` is on its include path ahead of lwIP's). A few numbers are only ours: `SOCK_NONBLOCK` (0x4000, newlib's `O_NONBLOCK`) and `SOCK_CLOEXEC`, `EAI_AGAIN`/`EAI_BADFLAGS`/`EAI_SOCKTYPE` (ESP-IDF's `sys/errno.h` values: 2, 3, 10), `EAI_OVERFLOW` 208, `EAI_SYSTEM` 209, `NI_*`.
- **Blocking.** Every lwIP socket is set non-blocking when made (`net_sock_open`, `net_sock_accept`): no task ever waits inside lwIP, so a kill never finds one there. The file kind retries in 10 ms steps, asking `proc_io_check` each time. A blocking `connect` waits for writability and reads `SO_ERROR`; lwIP's reset in answer to a SYN (`ECONNRESET`) becomes `ECONNREFUSED`; a send timeout during it gives `EINPROGRESS`. `SO_RCVTIMEO`/`SO_SNDTIMEO` are kept by the file, never given to lwIP. Name lookups do wait inside lwIP's DNS (a few seconds at most); a kill lands when they return.
- **Cost of the steps.** Two processes blocked in `recv`: ~0.3% CPU each (kshell `tasks`). Fine; the upgrade (a watcher task doing `lwip_select` on every waited socket and nudging pollers) is not needed now.
- **Addresses.** lwIP wants an address length of exactly `sizeof(struct sockaddr_in)` or `sockaddr_in6`; `proc_sock.c` accepts any length that holds the family's struct (programs pass `sizeof(struct sockaddr_storage)`). `sin_len` is ignored by lwIP: programs needn't set it.
- **Limits.** `CONFIG_LWIP_MAX_SOCKETS=16` in the whole system (`ENFILE`; lwIP's `ENOBUFS` when its netconns run out is mapped to it), within 16 fds per process. `CONFIG_LWIP_SO_RCVBUF=y`, which `FIONREAD` needs. Memory: 4 idle loopback TCP connections (8 sockets) took 13 KB of internal RAM (156 → 143 KB free), ~3 KB per connection.
- **Broken connections.** A send to a closed peer fails (`ENOTCONN` from lwIP once the reset came; `EPIPE` or `ECONNRESET` otherwise) and the process goes on: `proc_write` and the stdio stream path call `proc_pipe_broken` only for non-sockets.
- **Resolver.** lwIP's `getaddrinfo` result is copied into one block of the process's memory (`net_addrinfo.c`, host-tested: entries, then addresses, then canonical names; `ai_addrlen` set to the family's size, since lwIP gives `sockaddr_storage`'s, which its own `connect` refuses) and lwIP's freed at once; `freeaddrinfo` is one `free`. Services are port numbers only. `AF_UNSPEC` gives one family per name (IPv4 first). "localhost" and numeric addresses need no network. `getnameinfo` is numeric whatever the flags (`NI_NAMEREQD`: `EAI_NONAME`). `gethostbyname` and `inet_ntoa` write to one buffer per process (`rec->netdb`, its own memory, released quietly at its end), never lwIP's static ones. `inet_pton` is strict (four decimal parts; lwIP's parser takes `inet_aton`'s forms); `inet_ntop` gives IPv6 in small letters (lwIP: capitals).
- **Risk left.** A thread force-deleted (a busy one after 2 s) while inside a short lwIP call could leave lwIP's per-thread semaphore or core state half done. Every socket call is short and non-blocking, and waiting threads end at their next 10 ms step, so this needs a thread busy in a tight loop of socket calls.
- **Tests.** `make test` (`test_net_addrinfo`, `test_proc_fd`'s `proc_fd_add_from`), `/sys/tests/socktest` (217 checks on loopback; modes `accept`, `recv`, `fill`, `hold N`, `resolve NAME`, `get HOST PORT [PATH]`), `test/board/sock.t`, `test_terminal.py` (Ctrl-C in `accept` and `recv`). Tried by hand over Wi-Fi: `socktest get` from a `python3 -m http.server` on the Pi, `socktest resolve example.com` through the router's DNS.

## Network programs (tasks 8.2, 8.14, 8.4, 8.13, done 2026-12-06)

All are programs in `/sys` on top of the socket API; no kernel part beyond three libc calls.
- `wifi` (`programs/wifi/`): status (the `ifconfig` stand-in), scan, `connect [SSID [PASS]]` (pick list from a scan, password prompt with echo off, waits up to 20 s), on, off, forget. `wifi.t`.
- `ping` (`programs/ping/`, logic in `ping_icmp.c`, host-tested): raw ICMP sockets, IPv4 and IPv6. lwIP fills the ICMPv6 checksum itself (no `IPV6_CHECKSUM`); `ping_parse` skips an IPv6 header if present. With a terminal on stdin it turns ISIG off and reads Ctrl-C itself to print the statistics. `ping.t`, `test_terminal.py`.
- `nc` (`programs/nc/`, args in `nc_args.c`) and `host`: our own. `nc` half-closes at stdin EOF (some servers, e.g. example.com behind Cloudflare, then close without answering: no `-N`-less mode yet). lwIP reports a refused connect as ECONNRESET in `SO_ERROR`: `nc` and the LuaSocket port map it to ECONNREFUSED themselves. `net.t`.
- LuaSocket 3.1.0 (`programs/luasocket/` = upstream `src/` unchanged, sha256 of the tarball `bf033aeb9e62bcaa8d007df68c119c966418e8c9ef7e4f2d7e96bddeca9cca6e`; `programs/luasocket-port/` = forced header and shims): `/sys/lualib/socket/core.so` (36 KB), `mime/core.so` (7 KB) and all upstream Lua modules in the standard layout. Its version string still says "LuaSocket 3.0.0". Port shims: `h_errno`, `gethostbyname` wrapper, `gethostbyaddr` (no reverse DNS: an IPv4 address is its own name, so `socket.dns.toip("1.2.3.4")` works and `tohostname` returns the text), `hstrerror`, zero-length `recv` as the connect result, IPv6 option numbers (setting most fails with ENOPROTOOPT), an empty `net/if.h`. New kernel exports: `gettimeofday`, `nanosleep` (killable), `gethostname` (`net_hostname()` in `net_wifi.c`). `/sys/tests/luasocket.lua` (58 checks), `luasocket.t`. By hand over Wi-Fi: `ping` of the router and the Pi, `host example.com`, `lua /sys/tests/luasocket.lua get http://example.com/`, `nc` against a `python3 -m http.server`.

## Open questions

- [x] API for programs (8.8): BSD sockets, a socket fd is a file kind (DECISIONS 2026-12-06); call list, headers and limits settled with the task (see "Sockets").
- [x] Wi-Fi control: `ace_wifi_*` calls (DECISIONS 2026-12-06).
- [x] Credentials: the Wi-Fi driver keeps one network in its own NVS and reconnects at boot (DECISIONS 2026-12-06).
