# Example: the time

Get the current time and print it. The clock holds **UTC**; the time zone is the
fixed offset `clock.utc_offset`, which the kernel puts in `TZ`, so `localtime()`
gives local time and `gmtime()` UTC ([time.h](../posix/time.md)). If the clock was
never set, `time()` counts from 1970-01-01 since boot (file dates from 1980-01-01,
the first date FAT holds).

## Example

C:

```c
#include <stdio.h>
#include <time.h>

int main(void)
{
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);

    char text[32];
    strftime(text, sizeof text, "%Y-%m-%d %H:%M:%S", &tm);
    printf("%s\n", text);
    return 0;
}
```

Lua:

```lua
print(os.date("%Y-%m-%d %H:%M:%S", os.time()))
```

## Notes

- `time()`, `clock_gettime(CLOCK_REALTIME, ...)` and `gettimeofday()` all read
  the same system clock, which the kernel sets from the DS1307 at boot and NTP
  keeps right when Wi-Fi is on.
- To set the clock from a program, use `clock_settime(CLOCK_REALTIME, ...)`.
