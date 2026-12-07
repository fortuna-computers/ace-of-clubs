# Networking

Part of the kernel. See [design.md](../../design.md) for the overview.

A kernel module for Wi-Fi networking, built on ESP-IDF's lwIP stack and its BSD sockets API.

Related: [drivers](drivers.md) (Wi-Fi).

Roadmap: milestone 8 in `.claude/TASKS.md` (order decided 2026-12-06, DECISIONS). Assumes config storage (7) is done; `poll()` (6.4) is, except for sockets.

Notes for the design:
- lwIP sockets are ESP-IDF VFS fds, so a socket file kind can wrap one much like `file_vfs.c` does. ESP-IDF's `select()` sees only VFS fds; our `poll()` (6.4, done) covers pipes, TTY and queues (each kind's `poll` op and a nudge on change, [open files](files.md)), and must take sockets too.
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

## Open questions

- [x] API for programs (8.8): BSD sockets, a socket fd is a file kind (DECISIONS 2026-12-06). Open at the task: exact call list, header source, socket limits.
- [x] Wi-Fi control: `ace_wifi_*` calls (DECISIONS 2026-12-06).
- [x] Credentials: the Wi-Fi driver keeps one network in its own NVS and reconnects at boot (DECISIONS 2026-12-06).
