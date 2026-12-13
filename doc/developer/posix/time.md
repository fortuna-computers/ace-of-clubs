# time.h

Time and dates. Ace of Clubs keeps **local time**: there are no time zones (`TZ` is not used), so `localtime` and `gmtime` give the same fields.

## Functions

**Supported:** `time`, `clock_gettime`, `clock_settime`, `gettimeofday`, `localtime`, `localtime_r`, `gmtime`, `gmtime_r`, `mktime`, `strftime`, `difftime`, `clock`, `nanosleep`, `sleep`, `usleep`

**Not supported:** `ctime`, `asctime`, `strptime`, `tzset`, `timegm`, `clock_getres`, `timer_create`, `setitimer`, `alarm`

## Different from POSIX

- `clock_settime(CLOCK_REALTIME, ...)` sets the system clock and the clock chip; it fails with `EINVAL` for years outside 2000 to 2099 (nothing changes) and `EIO` if only the system clock took the new time.
- `gettimeofday` ignores its time-zone argument.
- `clock()` gives the process's own CPU time; `CLOCKS_PER_SEC` is 1000. Threads that have ended are not counted.
- With the clock never set, `time()` counts from 1980-01-01 since boot.
- `nanosleep` stops early on Ctrl-C or `kill`; the remaining time is always 0.

## Example

See [the time example](../examples/ex-time.md).
