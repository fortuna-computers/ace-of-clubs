# time.h

Time and dates. The clock holds **UTC**: `time()` is Unix time. The zone is a fixed offset, `clock.utc_offset` (no daylight saving, no zone names); the kernel turns it into `TZ` and applies it when the setting changes, so `localtime`, `mktime` and `strftime` give local time and `gmtime` gives UTC. Programs need not call `tzset`. Unset means UTC.

## Functions

**Supported:** `time`, `clock_gettime`, `clock_settime`, `gettimeofday`, `localtime`, `localtime_r`, `gmtime`, `gmtime_r`, `mktime`, `strftime`, `difftime`, `clock`, `nanosleep`, `sleep`, `usleep`

**Not supported:** `ctime`, `asctime`, `strptime`, `tzset`, `timegm`, `clock_getres`, `timer_create`, `setitimer`, `alarm`

## Different from POSIX

- `clock_settime(CLOCK_REALTIME, ...)` takes UTC seconds and sets the system clock and the clock chip; it fails with `EINVAL` for years outside 2000 to 2099 (nothing changes) and `EIO` if only the system clock took the new time.
- `gettimeofday` ignores its time-zone argument.
- `clock()` gives the process's own CPU time; `CLOCKS_PER_SEC` is 1000. Threads that have ended are not counted.
- With the clock never set, `time()` counts from 1980-01-01 since boot.
- `nanosleep` stops early on Ctrl-C or `kill`; the remaining time is always 0.
- Sleeps (`nanosleep`, `sleep`, `usleep`, `thrd_sleep`) count in ticks of 10 ms: a sleep under 10 ms lasts 10 to 20 ms, a longer one up to 10 ms more than asked. The thread really sleeps, so other threads get the processor; for a shorter wait, loop on `clock_gettime(CLOCK_MONOTONIC)`, which keeps the processor busy.

## Example

See [the time example](../examples/ex-time.md).
