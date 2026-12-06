// Clock: the system clock (libc's time(), gettimeofday(), file dates) and
// its link to the real-time clock chip (drivers/ds1307.h).
//
// The system clock starts at 1970 on every boot. At boot, clock_load()
// copies the chip's time into it; clock_ask() lets the user type the date
// and time, and sets both clocks. Local time, no time zone.
#pragma once

#include "drivers/tty.h"
#include "esp_err.h"

#include <time.h>

// Set the system clock from the real-time clock. Call at boot, after
// ds1307_init(). ESP_ERR_INVALID_STATE if the chip's clock was never set (or
// ds1307_init() failed); other errors if the chip could not be read.
esp_err_t clock_load(void);

// Ask for the date (YYYY-MM-DD), then the time (HH:MM or HH:MM:SS), on the
// TTY; invalid input is explained and asked again. Then set the system
// clock and the real-time clock. Everything the user needs to know is
// printed on the TTY; the TTY's mode is restored before returning.
// Returns ESP_OK when both clocks were set, ESP_ERR_NOT_FINISHED if the user
// typed an empty line (nothing changed), or the RTC's error if only the
// system clock could be set.
esp_err_t clock_ask(tty_t *tty);

// Set the system clock and the real-time clock to seconds since 1970 (local
// time, as everywhere here); for programs' clock_settime(). Returns ESP_OK;
// ESP_ERR_INVALID_ARG, with nothing changed, for a time outside the chip's
// years 2000..2099; or the RTC's error when only the system clock was set
// (logged on the debug console).
esp_err_t clock_set(time_t seconds);
