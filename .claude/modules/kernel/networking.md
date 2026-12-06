# Networking

Part of the kernel. See [design.md](../../design.md) for the overview.

A kernel module for Wi-Fi networking, built on ESP-IDF's lwIP stack and its BSD sockets API.

Related: [drivers](drivers.md) (Wi-Fi).

Roadmap: milestone 8 in `.claude/TASKS.md` (order decided 2026-12-06, DECISIONS). Assumes config storage (7) is done; `poll()` (6.4) is, except for sockets.

Notes for the design:
- lwIP sockets are ESP-IDF VFS fds, so a socket file kind can wrap one much like `file_vfs.c` does. ESP-IDF's `select()` sees only VFS fds; our `poll()` (6.4, done) covers pipes, TTY and queues (each kind's `poll` op and a nudge on change, [open files](files.md)), and must take sockets too.
- Wi-Fi + lwIP take roughly 50-100 KB of internal RAM (not PSRAM); measure when 8.1 lands.
- mbedTLS ships with ESP-IDF: TLS (8.11) needs no new dependency, but it costs memory.

## Plan for 8.1 (Wi-Fi), decided 2026-12-06

Decisions: DECISIONS "Wi-Fi in the kernel (8.1)" and "Wi-Fi settings move to config (8.1)". In progress.

Kernel, `kernel/net/` + `kernel/net.h`:
- `net_init()` from `main.c` after the file systems: `nvs_flash_init`, default event loop, `esp_netif` station, `esp_wifi_init` (driver storage FLASH), hostname from config `wifi.hostname` (default `ace-of-clubs`). If config `wifi.enabled` isn't `no` and the driver holds a network, start and connect. `net_init` runs after the SD card is mounted, so `/sd/etc/system.conf` counts. Boot never waits for the link.
- One event handler drives a small state machine (OFF, IDLE, CONNECTING, CONNECTED): `STA_DISCONNECTED` records the reason (`wrong password`, `network not found`, ...) and schedules a retry with an `esp_timer` (1, 2, 4… 60 s); an auth failure stops retries. `IP_EVENT_STA_GOT_IP` resets the backoff. State behind one mutex; `net_wifi_status()` copies it out.
- `ace_wifi_off`/`on` write `wifi.enabled`; with no card the radio still switches and the call returns -1 ENOENT (not saved).
- DNS servers come from DHCP (lwIP does it); nothing to add until `getaddrinfo` (8.8).
- Log state changes on the debug console (`ESP_LOGI` tag `net`).

Programs:
- `sdk/include/ace/wifi.h` (types `ace_wifi_state_t`, `ace_wifi_status_t`, `ace_wifi_ap_t`), wrappers in the kernel, names in `sdk/symbols.txt`.
- Lua `ace` module: `ace.wifi_connect`, `wifi_on`, `wifi_off`, `wifi_forget`, `wifi_scan`, `wifi_status` (same conventions as the rest of `ace`).
- Test program `/rom/tests/wifitest` (scan, status, on/off, bad-argument checks; connect only with an SSID given on the command line, so the battery doesn't need a password), and `test/board/wifi.t`.

Claude's low-level choices (say so if you disagree):
- Power save off (`WIFI_PS_NONE`): the ESP-IDF default (`MIN_MODEM`) adds 100+ ms to incoming packets, bad for telnet/ssh; the board isn't on battery.
- Country left at the driver's default (world-safe channels 1–11; 12–13 found through the AP's beacon).
- Measure internal RAM before/after; only if it's tight, try `CONFIG_SPIRAM_TRY_ALLOCATE_WIFI_LWIP` (buffers in PSRAM).

## Open questions

- [x] API for programs (8.8): BSD sockets, a socket fd is a file kind (DECISIONS 2026-12-06). Open at the task: exact call list, header source, socket limits.
- [x] Wi-Fi control: `ace_wifi_*` calls (DECISIONS 2026-12-06).
- [x] Credentials: the Wi-Fi driver keeps one network in its own NVS and reconnects at boot (DECISIONS 2026-12-06).
