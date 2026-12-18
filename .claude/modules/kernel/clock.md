# Clock

Part of the kernel. See [design.md](../../design.md) for the overview.

Links libc's system clock to the DS1307, like Linux's `hwclock`: the chip is read once at boot, and everyone else uses `time()`. The header is in `doc/internals/modules/kernel-clock.md`; boot in `doc/internals/boot.md`; NTP for users and programs in `doc/user/apps/shell/ntp.md`, `doc/developer/ace/ace-ntp.md`, `doc/user/configuration.md`.

## Implementation (`kernel/clock/`)

- UTC (16.51): `time()` and the chip hold UTC. The zone is `TZ`, a fixed POSIX offset string from `clock.utc_offset` (`clock_tz_string`, host-tested; sign inverted), set in the kernel's own environment by `clock_apply_zone()` (after the SD mount in `app_main`, and from `config_set`/`config_unset` of that key). newlib's `localtime_r`/`mktime` read it there; programs need no `tzset`. `clock_ask` and `clock_settime` callers pass local time through `mktime`; `clock_set` takes UTC seconds.
- `clock_ask()` switches the TTY to canonical mode with echo (the TTY edits the answers) and restores the caller's mode (kshell runs raw). Wrong input is explained (`2026-02-30: that month has no such day`) and asked again.
- `clock_parse.c` (date and time parsing and checks, years 2000–2099 as the chip stores two digits) is plain C, host-tested in `test/`.

## NTP (task 8.3, done 2026-12-06)

Decision: DECISIONS "NTP (8.3)". Code: `kernel/net/net_ntp.c` (`net_ntp_sync`, `net_ntp_status` in `net.h`), `kernel/proc/proc_ace_ntp.c`, `clock_parse_utc_offset` (host-tested).

- ESP-IDF's SNTP client (lwIP) starts from `net_init`; our strong `sntp_sync_time()` overrides the weak one: it calls `clock_set()` with the UTC answer (system clock, then the chip), keeping the sub-second part. Always a step, never a slew. A sync each time Wi-Fi gets an address, then every `ntp.interval`.
- `last_error` is 127 bytes (`NET_NTP_ERROR_MAX`) so it can name a bad value; the state is WAITING again after each sync. Settings and programs: see `doc/`.
- sdkconfig.defaults: one SNTP server, startup delay at most 500 ms (delete `build/esp32s3/sdkconfig` once to regenerate it).
- Tests: `test_clock` (offset parsing), `test/board/ntp.t` (uses `lua -e 'ace.ntp_sync()'` to reread settings; checks `os.date` against `!` with the offsets -03:00 and +05:30; `test_tls.py` verifies a fresh certificate at -12:00). Not tried against a real NTP server yet.

## Decisions

Moved from DECISIONS.md (2026-12-13); new entries for this module go here.

- **2026-12-04, Clock module.** `clock.h` (`kernel/clock/`): `clock_load()` (chip → system clock at boot) and `clock_ask(tty)` (ask date, then time; set both clocks), used by boot and kshell's `date`. Why: boot must not depend on kshell; the prompting is policy on top of the driver.
- **2026-12-05, Clock and file dates.** With the clock unset, files get 1980-01-01 plus time since boot; if the DS1307 write fails, the system clock keeps the new time and the user is warned. Why: useful time for the session, failure stated clearly.
- **2026-12-05, Programs can set the clock.** `clock_settime(CLOCK_REALTIME)` → `clock_set()`: sets the DS1307 first (it refuses years outside 2000..2099 with nothing changed, `EINVAL`), then the system clock; `EIO` if only the system clock took it. sbase `date mmddHHMM[[CC]yy]` uses it. Why: kshell is frozen, so with `sh` at boot this is the userland way to set the time.
- **2026-12-06, NTP as built (8.3).** Departures from the plan, all small: `last_error` is 127 bytes (`NET_NTP_ERROR_MAX`) so it can name a bad value; `ntp sync` rereads the settings first and reports off / no offset before checking Wi-Fi (testable offline), then waits for state SYNCED (not for `last_sync` to change); the state is WAITING again after each sync. Our strong `sntp_sync_time()` overrides ESP-IDF's weak one. sdkconfig.defaults: one SNTP server, startup delay at most 500 ms. Tests use `lua -e 'ace.ntp_sync()'` to reread settings (sh has no `2>`).

- **2026-12-18, The clock holds UTC (16.51).** Supersedes "Setting the clock" (chip local) and "NTP (8.3)" (local everywhere) in `DECISIONS_ARCHIVE.md`. `time()` and the DS1307 hold UTC; the zone is a fixed offset `clock.utc_offset` turned into `TZ`; unset means UTC and NTP works without it (the NO_OFFSET state is never reported; the enum value stays so numbers do not move); what the user types (`date`, Settings "Set clock", boot prompt) is local and converted. Changing the offset no longer moves the clock (Settings' `shift_clock` is gone). Why: mbedTLS and every UTC consumer (TLS dates, FTP, git) read `time()` as UTC; the local-time clock made fresh certificates "not yet valid". Accepted: a chip set before this reads as UTC, so the clock is off by the offset once, until NTP or `date`. Andre approved 2026-12-18.

## Open questions

- [ ] NTP: a step backwards (no check), no daylight saving, and the boot date prompt still appears when the chip was never set (before Wi-Fi is up).
- [ ] Time zones (TZ) and UTC in the chip, which would fix the certificate-date caveat.
