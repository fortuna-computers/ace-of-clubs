# clock.h

Clock: the system clock (libc's time(), gettimeofday(), file dates) and
its link to the real-time clock chip (drivers/ds1307.h).

The system clock starts at 1970 on every boot. At boot, clock_load()
copies the chip's time into it; clock_ask() lets the user type the date
and time, and sets both clocks. The clock holds UTC; the zone (TZ) is the fixed offset of clock.utc_offset, set by
clock_apply_zone() once the card is mounted and whenever the setting changes.

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error) or `-errno`, as each description says.

## Functions

- [`clock_load`](#clock_load)
- [`clock_ask`](#clock_ask)
- [`clock_set`](#clock_set)

## clock_load

### Synopsis

```c fragment
esp_err_t clock_load(void);
```

### Description

Set the system clock from the real-time clock. Call at boot, after
ds1307_init(). ESP_ERR_INVALID_STATE if the chip's clock was never set (or
ds1307_init() failed); other errors if the chip could not be read.

## clock_ask

### Synopsis

```c fragment
esp_err_t clock_ask(tty_t *tty);
```

### Description

Ask for the date (YYYY-MM-DD), then the time (HH:MM or HH:MM:SS), on the
TTY; invalid input is explained and asked again. Then set the system
clock and the real-time clock. Everything the user needs to know is
printed on the TTY; the TTY's mode is restored before returning.
Returns ESP_OK when both clocks were set, ESP_ERR_NOT_FINISHED if the user
typed an empty line (nothing changed), or the RTC's error if only the
system clock could be set.

## clock_set

### Synopsis

```c fragment
esp_err_t clock_set(time_t seconds);
```

### Description

Set the system clock and the real-time clock to seconds since 1970 (UTC); for programs' clock_settime(). Returns ESP_OK;
ESP_ERR_INVALID_ARG, with nothing changed, for a time outside the chip's
years 2000..2099; or the RTC's error when only the system clock was set
(logged on the debug console).
