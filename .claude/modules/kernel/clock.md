# Clock

Part of the kernel. See [design.md](../../design.md) for the overview.

The system clock is libc's (`time()`, `gettimeofday()`, `localtime()`); FatFs stamps files with it. It starts at 1970 on every boot. The clock module links it to the real-time clock chip (DS1307, see [drivers](drivers.md)), like Linux's `hwclock`: the chip is read once at boot, and everyone else uses `time()`.

## Interface (`kernel/clock.h`)

- `clock_load()`: chip → system clock. Called at boot after `ds1307_init()`. `ESP_ERR_INVALID_STATE` if the chip's clock was never set.
- `clock_ask(tty)`: asks `Date (YYYY-MM-DD): ` then `Time (HH:MM[:SS]): ` on the TTY, sets the system clock, then the chip. Prints every outcome itself; returns `ESP_OK`, `ESP_ERR_NOT_FINISHED` (empty line: nothing changed) or the chip's error (system clock set, chip not). Used by boot (`main.c`, only when the clock was never set) and kshell's `date` (always).

## Implementation (`kernel/clock/`)

- Local time, no time zone (TZ unset, so `mktime()` treats the time as UTC = local). The one place that knows the offset is NTP (below).
- `clock_ask()` switches the TTY to canonical mode with echo (the TTY edits the answers) and restores the caller's mode (kshell runs raw). Wrong input is explained (`2026-02-30: that month has no such day`) and asked again.
- `clock_parse.c` (date and time parsing and checks, years 2000–2099 as the chip stores two digits) is plain C, host-tested in `test/`.

## Boot

`main.c`: `ds1307_init()`; no chip → `Real-time clock not found` and boot goes on with no clock. Else `clock_load()`; never set → `The clock is not set.` and `clock_ask()`; read error → message, boot goes on.

## NTP (task 8.3, done 2026-12-06)

Decision: DECISIONS "NTP (8.3)". Code: `kernel/net/net_ntp.c` (`net_ntp_sync`, `net_ntp_status` in `net.h`), `kernel/proc/proc_ace_ntp.c`, `clock_parse_utc_offset` (host-tested).

- ESP-IDF's SNTP client (lwIP) starts from `net_init`; our strong `sntp_sync_time()` overrides the weak one: it adds `clock.utc_offset` to the UTC answer and calls `clock_set()` (system clock, then the chip), keeping the sub-second part. Always a step, never a slew. A sync each time Wi-Fi gets an address, then every `ntp.interval`.
- Settings (`/sys/etc/system.conf`): `clock.utc_offset` (`+HH:MM`/`-HH:MM`, -12:00 to +14:00; no daylight saving: edit it twice a year), `ntp.enabled` (yes), `ntp.server` (pool.ntp.org), `ntp.interval` (3600 s); read at boot and on every `ntp sync`. With no offset set NTP does nothing (never assumes UTC).
- Programs: `<ace/ntp.h>` (`ace_ntp_status`, `ace_ntp_sync`, which returns at once), `/sys/ntp` (`ntp`, `ntp sync`: rereads the settings, reports off / no offset before checking Wi-Fi, then waits for state SYNCED), Lua `ace.ntp_status`/`ntp_sync`. `last_error` is 127 bytes (`NET_NTP_ERROR_MAX`) so it can name a bad value; the state is WAITING again after each sync.
- sdkconfig.defaults: one SNTP server, startup delay at most 500 ms (delete `build/esp32s3/sdkconfig` once to regenerate it).
- Tests: `test_clock` (offset parsing), `test/board/ntp.t` (uses `lua -e 'ace.ntp_sync()'` to reread settings; with the bench online it sets the clock to -03:00 time). Not tried against a real NTP server yet.
- **Caveat: the clock is local time, not UTC.** Anything that wants UTC (TLS certificate dates: mbedTLS reads the system clock as UTC) is off by the offset. See OPEN_QUESTIONS.

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-04, Clock module.** `clock.h` (`kernel/clock/`): `clock_load()` (chip → system clock at boot) and `clock_ask(tty)` (ask date, then time; set both clocks), used by boot and kshell's `date`. Why: boot must not depend on kshell; the prompting is policy on top of the driver.
- **2026-12-04, Setting the clock.** Boot asks for the date and time only when the chip was never set; kshell's `date` always asks. Input `YYYY-MM-DD` then `HH:MM[:SS]` (24-hour), wrong input asked again; an empty line cancels (at boot the clock stays unset, so a boot never hangs). The chip holds local time, no time zones. Why: matches DOS; simplest until NTP or time zones exist.
- **2026-12-05, Clock and file dates.** With the clock unset, files get 1980-01-01 plus time since boot; if the DS1307 write fails, the system clock keeps the new time and the user is warned. Why: useful time for the session, failure stated clearly.
- **2026-12-05, Programs can set the clock.** `clock_settime(CLOCK_REALTIME)` → `clock_set()`: sets the DS1307 first (it refuses years outside 2000..2099 with nothing changed, `EINVAL`), then the system clock; `EIO` if only the system clock took it. sbase `date mmddHHMM[[CC]yy]` uses it. Why: kshell is frozen, so with `sh` at boot this is the userland way to set the time.
- **2026-12-06, NTP (8.3).** Local time stays everywhere (chip, system clock, files; TZ unset): NTP's UTC gets `clock.utc_offset` (`±HH:MM`) added and goes through `clock_set()`, so the DS1307 is corrected too. No offset set → NTP does nothing (never assumes UTC). Settings `ntp.enabled` (yes), `ntp.server` (pool.ntp.org), `ntp.interval` (3600 s), read at boot and on every `ntp sync`. Sync on every new IP, then every interval; always a step, never a slew. Programs: `<ace/ntp.h>` (`ace_ntp_status`, `ace_ntp_sync`, returns at once), `/sys/ntp` (`ntp`, `ntp sync`), Lua `ace.ntp_*`. Why: the smallest change that keeps the 2026-12-04 local-time decision; UTC + TZ may come later as its own task. Andre's choices (plan deleted when built; see the task's commit).
- **2026-12-06, NTP as built (8.3).** Departures from the plan, all small: `last_error` is 127 bytes (`NET_NTP_ERROR_MAX`) so it can name a bad value; `ntp sync` rereads the settings first and reports off / no offset before checking Wi-Fi (testable offline), then waits for state SYNCED (not for `last_sync` to change); the state is WAITING again after each sync. Our strong `sntp_sync_time()` overrides ESP-IDF's weak one. sdkconfig.defaults: one SNTP server, startup delay at most 500 ms. Tests use `lua -e 'ace.ntp_sync()'` to reread settings (sh has no `2>`).

## Open questions

- [ ] NTP: a step backwards (no check), no daylight saving, and the boot date prompt still appears when the chip was never set (before Wi-Fi is up).
- [ ] Time zones (TZ) and UTC in the chip, which would fix the certificate-date caveat.
