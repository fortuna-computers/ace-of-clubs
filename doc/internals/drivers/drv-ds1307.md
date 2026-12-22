# ds1307.h (driver)

Real-time clock driver: the DS1307 chip on I2C, which keeps the date and
time on its coin cell while the computer is off.

Mechanism only: the driver reads and writes the chip's calendar as a
struct tm. Copying it into the system clock (time()) is the clock
module's job (clock.h). The chip has no time zone; the system writes UTC to it.

Kernel-internal interface (not available to programs; programs use the calls in [Ace of Clubs headers](../../developer/ace/README.md) and the [POSIX headers](../../developer/posix/README.md)). Functions return `esp_err_t` (`ESP_OK` or an error) or `-errno`, as each description says.

## Functions

- [`ds1307_init`](#ds1307_init)
- [`ds1307_get`](#ds1307_get)
- [`ds1307_set`](#ds1307_set)

## Types and constants

The chip's I2C address. The kernel owns it: programs may read it and write its RAM, not
its time and control registers (<ace/i2c.h>), so the clock changes only through clock_set().

```c fragment
#define DS1307_I2C_ADDRESS 0x68
#define DS1307_SPEED_MAX 100000   // Hz: the chip has no fast mode
#define DS1307_RAM_FIRST 0x08     // 56 bytes of battery-backed RAM
#define DS1307_RAM_LAST  0x3F
```

| Register | Holds |
|---|---|
| 0x00-0x06 | the time and date, in BCD |
| 0x07 | control (the square-wave pin) |
| 0x08-0x3F | RAM, unused by the kernel |

The chip's register pointer wraps from 0x3F to 0x00.

## ds1307_init

### Synopsis

```c fragment
esp_err_t ds1307_init(void);
```

### Description

Check that the chip answers on the I2C bus (i2c_init() first). Call once
at boot. ESP_ERR_NOT_FOUND if no chip answers.

## ds1307_get

### Synopsis

```c fragment
esp_err_t ds1307_get(struct tm *t);
```

### Description

Read the chip's date and time into t (tm_year, tm_mon, tm_mday, tm_hour,
tm_min, tm_sec, tm_wday; tm_isdst = 0). ESP_ERR_INVALID_STATE if the clock
was never set: its oscillator is halted (a new chip, or the coin cell ran
out) or its registers hold no valid date. ESP_ERR_INVALID_STATE too if
ds1307_init() did not succeed.

## ds1307_set

### Synopsis

```c fragment
esp_err_t ds1307_set(const struct tm *t);
```

### Description

Write the date and time and start the clock. Only the date and time
fields are used; the weekday is computed. ESP_ERR_INVALID_ARG if the
date is not real or the year is outside 2000..2099 (the chip stores two
digits).
