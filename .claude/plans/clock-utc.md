# Plan: the system clock holds UTC (16.51)

Why: the clock holds local time and mbedTLS reads `time()` as UTC, so a certificate issued less than |offset| hours ago is "not yet valid" (OPEN_QUESTIONS "Certificate dates vs local time (8.11)"; seen 2026-12-18 with samplelib.com). The same root cause makes every UTC consumer wrong (TLS, FTP `MDTM`/LIST times, git, `Date:` headers) and forced hacks: the Settings page shifts the clock when the offset changes, `clock.utc_offset` unset disables NTP, `test_tls.py` backdates its certificates.

## Proposed design (Andre decides: it changes `clock.h` and the meaning of `time()`)

- **`time()` is true UTC** (Unix time). The DS1307 holds **UTC** too.
- **The zone is a fixed offset**, `clock.utc_offset` (as today; no DST, no zone names). The kernel turns it into a POSIX `TZ` string (`UTC+3` for -03:00: the sign is inverted) at boot and whenever the setting changes. `localtime_r` then gives local time, `gmtime_r` UTC, `mktime` reads local: programs such as the bar clock, `ls -l`, `date`, `strftime` keep working unchanged.
- **Unset offset means UTC** (offset 0), shown as such. NTP then **works without the offset**: it no longer "does nothing until set". (Today's rule "never assumes UTC" existed only because the clock was local.)
- **Setting by hand** (`clock_ask`, `date`, Settings "Set clock", `clock_settime`): the user types **local** time; the code converts with the offset before storing. `clock_set(time_t)` takes **UTC seconds** (true Unix time).
- FAT file dates: FatFS stores local time; the VFS converts with the TZ, so they stay right once the kernel's `TZ` is set. Verify (step 1).

## Open design points (ask Andre before step 1)

1. Unset offset = UTC and NTP runs without it (recommended; removes the NO_OFFSET state: `NET_NTP_NO_OFFSET`, `ntp` message, Settings note).
2. The chip's old contents are local time: after the change it reads as UTC and the clock is off by the offset until the next NTP sync or `date`. Accept that one-time shift, or add a one-time migration (a marker in the chip's RAM or `/sd/etc`)? Recommended: accept, and say so in the commit.

## Steps

1. **Spike (S, board):** how does `TZ` reach programs? `proc_libc.c` wraps `setenv` per process, so a kernel `setenv("TZ", ...)` may not reach the libc that programs call. Try: set the kernel's real environment, run a program that prints `localtime_r`/`gmtime_r` and a `stat` mtime. If it does not reach programs, the alternative is putting `TZ` in each new process's environment (the loader's environment copy). Pick the one that keeps `time.md` honest. Also check `tzset` is needed (doc says unsupported: programs must not need it).
2. **Kernel (`kernel/clock/`)**: a pure `clock_tz_string(minutes, buf)` (host-tested, next to `clock_parse_utc_offset`); `clock_load()` stores UTC from the chip and applies the zone; `clock_ask` converts local to UTC; `clock_set` takes UTC; a way to reapply the zone when `clock.utc_offset` changes (config hook, or `clock_apply_zone()` called by the setters that write it: Settings, `config set`). Update `kernel/clock.h`, `kernel/net.h` NTP comments.
3. **NTP (`kernel/net/net_ntp.c`)**: drop the offset addition (apply UTC straight); remove the NO_OFFSET state or make "unset" mean 0; `net_ntp_status.utc_offset` stays (display).
4. **Programs**: `programs/wm/settings/page_datetime.c` (remove `shift_clock`: changing the offset no longer moves the clock; "Set clock" converts), `settings_text.c:194` (`last_sync` was local, now `localtime_r`), `programs/sh/ntp/ntp.c:49` (`gmtime_r` -> `localtime_r`; drop the "set it with" hint), `programs/sbase/date.c` (check `-u` and `TZ=UTC0`), `programs/sh/git/log.c:326` (`gmtime` of commit time: keep, the commit has its own zone), Lua `os.date`/`os.time` (check), `programs/sh/ftp/ftp_fmt.c` and `httpd_list.c` (use `localtime_r`: already right), FTP LIST times "taken as UTC" (OPEN_QUESTIONS:234) now line up.
5. **TLS**: `kernel/net/net_tls_err.c` ("system clock not set" check against the build date, UTC midnight: fine); `test/board/test_tls.py:47` make certificates valid from now (remove the two-days-back workaround) and add a board check that a certificate issued a minute ago verifies with the offset set to -12:00 (the worst case).
6. **Tests**: host `test_clock` (TZ string for -03:00, +05:30, +14:00, 0); `test/board/ntp.t` (no offset needed; with -03:00 the local time shows -3 h from UTC); a board check for `date`, file mtimes and the bar clock after changing the offset; battery fixtures that assume the clock is local.
7. **Docs**, same commit: `doc/developer/posix/time.md` (UTC clock, `TZ` from the offset, `localtime` differs from `gmtime`), `doc/internals/modules/kernel-clock.md`, `doc/user/network.md:35-39`, `doc/user/configuration.md:31`, `doc/user/troubleshooting.md:55-60` (the NTP-does-nothing and certificate paragraphs), `doc/user/apps/shell/ntp.md`, `doc/developer/ace/ace-ntp.md`, the Settings page doc; `.claude/modules/kernel/clock.md` (rewrite Implementation; new dated decision superseding "Local time" 2026-12-04, "NTP 2026-12-06"; move the superseded text to DECISIONS_ARCHIVE), delete the OPEN_QUESTIONS entry (line 65), COVERAGE.

## Out of scope

DST and zone names (`America/Sao_Paulo`), the chip's years limit (2000..2099), slewing, a step-backwards check.

## Risks

- Anything that stored local-time seconds (files' mtimes already on the SD card are FAT local time: fine; any `time()` value saved in config or logs: grep for `time(` in programs that persist it) shifts by the offset once.
- A forgotten `gmtime_r` that meant "local fields" (the code leans on them being equal today) now shows UTC: the step-4 list is from a grep; re-grep `gmtime` and `localtime` in the commit.
- Wrong sign in the POSIX TZ string is the classic bug: the host test must pin it.
