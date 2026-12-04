// Real-time clock driver: the DS1307 chip on I2C, which keeps the date and
// time on its coin cell while the computer is off.
//
// Mechanism only: the driver reads and writes the chip's calendar as a
// struct tm. Copying it into the system clock (time()) is the clock
// module's job (clock.h). The chip has no time zone; it holds whatever time
// was written, which is local time (see DECISIONS.md, Real-time clock).
#pragma once

#include <time.h>

#include "esp_err.h"

// Set up the I2C bus (SDA GPIO 8, SCL GPIO 9) and check that the chip
// answers at address 0x68. Call once at boot. ESP_ERR_NOT_FOUND if no chip
// answers.
esp_err_t ds1307_init(void);

// Read the chip's date and time into t (tm_year, tm_mon, tm_mday, tm_hour,
// tm_min, tm_sec, tm_wday; tm_isdst = 0). ESP_ERR_INVALID_STATE if the clock
// was never set: its oscillator is halted (a new chip, or the coin cell ran
// out) or its registers hold no valid date. ESP_ERR_INVALID_STATE too if
// ds1307_init() did not succeed.
esp_err_t ds1307_get(struct tm *t);

// Write the date and time and start the clock. Only the date and time
// fields are used; the weekday is computed. ESP_ERR_INVALID_ARG if the
// date is not real or the year is outside 2000..2099 (the chip stores two
// digits).
esp_err_t ds1307_set(const struct tm *t);
