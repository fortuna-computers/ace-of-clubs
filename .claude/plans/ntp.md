# Plan: task 8.3, NTP

Planned 2026-12-06 with Andre. A fresh session develops it: read this file,
`.claude/modules/kernel/clock.md`, `.claude/modules/kernel/networking.md`
and the `ace_` ABI notes in `syscalls.md`; follow the steps; ask Andre
before departing from them. When done, delete this file in the same commit
(decisions and open questions go in the commit message, as usual) and mark
8.3 implemented in `TASKS.md`.

Needs 8.1 (Wi-Fi, done). Independent of 8.8 (sockets): `esp_sntp` talks to
lwIP directly.

## Goal

When Wi-Fi is connected, the kernel gets the time from an NTP server with
ESP-IDF's SNTP client, converts it from UTC to local time with a configured
offset, and sets the system clock **and the DS1307** through `clock_set()`.
The chip's drift (a few seconds a day) is corrected, so it keeps good time
when the board is offline later. Programs see the state through
`<ace/ntp.h>`; the `ntp` command shows it and asks for a sync.

## Decisions taken (Andre's choices, 2026-12-06)

1. **Local time everywhere stays (the DOS way).** The chip and the system
   clock keep holding local time, TZ stays unset (`mktime` treats local as
   UTC), file dates, `date`, `clock_settime` and kshell's `date` keep their
   meaning. NTP's UTC answer gets the offset added before `clock_set()`.
   Not chosen: UTC in the chip plus `TZ` (the Unix way): bigger change
   (chip conversion, every prompt, FatFs hook, TZ in every environment);
   may come later as its own task if DST or a true `gmtime` is ever needed.
2. **Offset setting `clock.utc_offset = ±HH:MM`** (e.g. `-03:00`, `+05:30`).
   Not a POSIX TZ string (its DST part would go unused, and its sign is
   inverted). Range -12:00..+14:00, minutes 00..59.
3. **Offset not set (or invalid): NTP does nothing.** State "no offset",
   a log line `set clock.utc_offset to use NTP` (or naming the bad value);
   never assume +00:00, which would move the clock silently by hours.
4. **Settings, defaults in the built-in `/sys/etc/system.conf`:**
   `ntp.enabled = yes`, `ntp.server = pool.ntp.org` (one server),
   `ntp.interval = 3600` (seconds; ESP-IDF's minimum is 15).
   `clock.utc_offset` is *not* in the built-in file (only a commented
   example), so a fresh board is in "no offset".
5. **When:** a sync each time Wi-Fi gets an IP address, then every
   `ntp.interval`. Every successful answer goes through `clock_set()`
   (system clock, then the chip).
6. **Settings are read at boot and again on every `ntp sync`**
   (`ace_ntp_sync`), so `config set clock.utc_offset -03:00` then
   `ntp sync` works without a reboot.
7. **Always step the clock** (set it in one go), never slew (`adjtime`).
   A backwards step is possible; recorded as an open question (below).
8. **Programs: `<ace/ntp.h>` + `/sys/ntp` + Lua**, same pattern as
   `<ace/wifi.h>`: `ace_ntp_status(&st)` and `ace_ntp_sync()` (returns at
   once; callers poll status). Lua `ace.ntp_status()`, `ace.ntp_sync()`.
   No `ntp on`/`off`: that is `config set ntp.enabled no`, then `ntp sync`
   or a reboot.

## Design (Claude's choices; ask if one turns out wrong)

### Kernel

- Code in `kernel/net/net_ntp.c`; interface added to `kernel/net.h`
  (DECISIONS 8.1 said NTP joins `net.h`):
  ```c
  typedef enum {
      NET_NTP_OFF,        // ntp.enabled = no
      NET_NTP_NO_OFFSET,  // clock.utc_offset unset or invalid (last_error says which)
      NET_NTP_WAITING,    // no answer yet since boot / since the last net_ntp_sync
      NET_NTP_SYNCED,     // at least one answer applied
  } net_ntp_state_t;

  typedef struct {
      net_ntp_state_t state;
      char server[NET_NTP_SERVER_MAX + 1];   // 63 bytes
      int utc_offset_min;                    // minutes east of UTC
      uint32_t interval_s;
      time_t last_sync;                      // local time; 0 = never
      int64_t last_step_ms;                  // NTP time - clock before the step
      char last_error[NET_ERROR_MAX + 1];    // "" or e.g. "clock chip not written"
  } net_ntp_status_t;

  esp_err_t net_ntp_sync(void);       // reread settings, (re)start the client
  esp_err_t net_ntp_status(net_ntp_status_t *st);
  ```
  `net_init()` reads the settings and starts the client (if enabled and the
  offset is valid); `IP_EVENT_STA_GOT_IP` calls `sntp_restart()` so every
  new link syncs at once.
- **Hook:** ESP-IDF's `sntp_sync_time(struct timeval *tv)` is a weak
  function (`components/lwip/apps/sntp/sntp.c`) that by default calls
  `settimeofday`. Define our own strong one in `net_ntp.c`: compute
  `local = tv + offset`, record `last_step_ms` (against `gettimeofday`),
  call `clock_set(local.tv_sec)`, then `settimeofday` with the microseconds
  (`clock_set` takes whole seconds; keep the sub-second part on the system
  clock), set `sntp_set_sync_status(SNTP_SYNC_STATUS_COMPLETED)`, update
  the status under a mutex, log `ntp: clock moved +4.213 s` (tag "net").
  It runs in lwIP's tcpip task: `clock_set` does one I2C write (~1 ms),
  acceptable. Verify the strong symbol wins at link time (a log line in it).
  If it doesn't, use `sntp_set_time_sync_notification_cb` and accept the
  default `settimeofday(UTC)` being immediately overwritten: ask first.
- `clock_set` errors: `ESP_ERR_INVALID_ARG` (year outside 2000..2099)
  → nothing set, `last_error = "time out of range"`; chip error →
  system clock set, `last_error = "clock chip not written"`; both logged.
- Use lwIP's `esp_sntp` API directly (`esp_sntp_setoperatingmode`,
  `esp_sntp_setservername`, `sntp_set_sync_interval`, `esp_sntp_init`,
  `esp_sntp_stop`), not `esp_netif_sntp` (which wants to own the start).
  Copy the server name into a static buffer: lwIP keeps the pointer.
  Check `CONFIG_LWIP_SNTP_*` in `sdkconfig.defaults` (max servers 1 is
  fine; the startup random delay, if on, should be off or small).
- **Offset parsing** is pure C in `kernel/clock/clock_parse.c`
  (`clock_parse_utc_offset(const char *, int *minutes)`), host-tested in
  `kernel/clock/test/` with the existing parse tests. `ntp.interval`:
  integer ≥ 15, else the default and a log line naming the bad value;
  `ntp.enabled`: as `wifi.enabled` is read.

### Programs

- `sdk/include/ace/ntp.h`: `ace_ntp_state_t` (`ACE_NTP_OFF`,
  `_NO_OFFSET`, `_WAITING`, `_SYNCED`), `ace_ntp_status_t` (SDK's own
  struct, same fields; `long long last_step_ms`, `long long last_sync`),
  `int ace_ntp_status(ace_ntp_status_t *)`, `int ace_ntp_sync(void)`.
  0 or -1 with errno: ENODEV (net not started), EINVAL (NULL). `ace_ntp_sync`
  succeeds even when nothing can happen: the status says why.
- Kernel side `kernel/proc/proc_ace_ntp.c` (pattern: `proc_ace_wifi.c`),
  symbols in `sdk/symbols.txt`, table in `syscalls.md`.
- `programs/ntp/`: `ntp` prints
  ```
  state:      synced
  server:     pool.ntp.org
  utc offset: -03:00
  interval:   3600 s
  last sync:  2026-12-06 19:20:01 (clock moved +4.213 s)
  ```
  (`last sync: never`; a `last error:` line only when not empty; for
  "no offset" a hint: `set it with: config set clock.utc_offset -03:00`).
  `ntp sync`: if Wi-Fi isn't connected (`ace_wifi_status`), says so and
  exits 1 at once; else `ace_ntp_sync()`, polls status every 200 ms up to
  10 s for `last_sync` to change; prints the `last sync` line and exits 0,
  or `ntp: no answer from SERVER` and exits 1; also exits 1 at once with
  the reason when the state is OFF or NO_OFFSET. Ctrl-C ends it (130).
  Anything else: usage, exit 2.
- Lua (`programs/lualib/ace.so/ace.c`): `ace.ntp_status()` → table
  (`state` as a string `"off"|"no_offset"|"waiting"|"synced"`, `server`,
  `utc_offset` minutes, `interval`, `last_sync`, `last_step_ms`,
  `last_error`); `ace.ntp_sync()` → true or `nil, msg, errno`.
- Built-in `/sys/etc/system.conf`: a `[clock]` section with a commented
  `# utc_offset = -03:00` and an explanation; an `[ntp]` section with the
  three keys and comments.

## Steps

1. Offset parser + host tests (`make test`).
2. `net_ntp.c`, `net.h` additions, settings, hook, `GOT_IP` restart;
   `sdkconfig.defaults` if needed. Build, boot, check the debug log in
   the "no offset" state.
3. `<ace/ntp.h>`, `proc_ace_ntp.c`, `symbols.txt`.
4. `programs/ntp/`, `system.conf` sections, Lua bindings.
5. Board tests (below), then the real-network check with Andre.
6. Docs in the same commit: `clock.md` (NTP section; close its two open
   questions: NTP done, TZ answered by decision 1), `networking.md` (NTP
   section), `syscalls.md` (table row), `COVERAGE.md` (`ntp.t`),
   `OPEN_QUESTIONS.md` (below), DECISIONS "NTP as built".

## Tests

- Host: `clock_parse_utc_offset`: `-03:00`, `+05:30`, `+00:00`, `-00:00`,
  `+14:00`, `-12:00`; refused: `""`, `3`, `-3`, `-03`, `03:00` (no sign),
  `-03:60`, `+15:00`, `-13:00`, `-03:00x`, ` -03:00` (spaces are already
  trimmed by config; check what it hands over).
- Board `test/board/ntp.t` (works without a reachable network, as the
  battery does today):
  - fresh state: `ntp` shows `no offset` and the hint;
  - `config set clock.utc_offset bogus`, `ntp sync` → exits 1 naming the
    bad value; `ntp` shows it in `last error`;
  - `config set clock.utc_offset -03:00`, `ntp` → `waiting` (or `synced`
    if the bench is online: match either), `utc offset: -03:00`;
  - `config set ntp.enabled no`, `ntp sync` → `off`, exit 1;
  - `ntp.interval` bad value → falls back to 3600;
  - `ntp foo` → usage, exit 2;
  - `lua -e` line printing `ace.ntp_status().state`;
  - cleanup: `config unset` of every key set.
- Manual with Andre, on a real network (needs Wi-Fi joined first, see
  STATUS): `config set clock.utc_offset -03:00`, `ntp sync` → synced,
  `date` right to the second; set a wrong time with `date`, `ntp sync`
  moves it back (step shown); reboot with Wi-Fi off: `date` still right
  (the chip was written); leave it a day and read the drift in `ntp`.

## Left open (record in OPEN_QUESTIONS when developed)

- **Backward steps.** A step can move the clock backwards (fast chip, or a
  wrong manual `date`). Anything comparing `gettimeofday` times (LuaSocket
  timeouts, `make`-like timestamp checks) sees it. Provisional: accept it;
  a monotonic clock for timeouts, or slewing small differences, if it
  ever bites.
- **No DST.** The offset is fixed; a DST zone needs it edited twice a year.
- **The boot date prompt** still asks when the chip was never set, even if
  NTP would set it seconds later; an empty line skips it. Leave as is.
