# Clock

Part of the kernel. See [design.md](../../design.md) for the overview.

The system clock is libc's (`time()`, `gettimeofday()`, `localtime()`); FatFs stamps files with it. It starts at 1970 on every boot. The clock module links it to the real-time clock chip (DS1307, see [drivers](drivers.md)), like Linux's `hwclock`: the chip is read once at boot, and everyone else uses `time()`.

## Interface (`src/kernel/clock.h`)

- `clock_load()`: chip → system clock. Called at boot after `ds1307_init()`. `ESP_ERR_INVALID_STATE` if the chip's clock was never set.
- `clock_ask(tty)`: asks `Date (YYYY-MM-DD): ` then `Time (HH:MM[:SS]): ` on the TTY, sets the system clock, then the chip. Prints every outcome itself; returns `ESP_OK`, `ESP_ERR_NOT_FINISHED` (empty line: nothing changed) or the chip's error (system clock set, chip not). Used by boot (`main.c`, only when the clock was never set) and kshell's `date` (always).

## Implementation (`src/kernel/clock/`)

- Local time, no time zone (TZ unset, so `mktime()` treats the time as UTC = local).
- `clock_ask()` switches the TTY to canonical mode with echo (the TTY edits the answers) and restores the caller's mode (kshell runs raw). Wrong input is explained (`2026-02-30: that month has no such day`) and asked again.
- `clock_parse.c` (date and time parsing and checks, years 2000–2099 as the chip stores two digits) is plain C, host-tested in `test/`.

## Boot

`main.c`: `ds1307_init()`; no chip → `Real-time clock not found` and boot goes on with no clock. Else `clock_load()`; never set → `The clock is not set.` and `clock_ask()`; read error → message, boot goes on.

## Open questions

- [ ] NTP over Wi-Fi to correct the chip's drift (a few seconds a day).
- [ ] Time zones (TZ) if the chip ever holds UTC.
