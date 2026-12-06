// DS1307 time registers <-> struct tm. Pure C (no ESP-IDF), tested on the
// host.
//
// Registers 0..6, all BCD: seconds (bit 7: CH, clock halt), minutes, hours
// (bit 6: 12-hour mode, then bit 5 is PM), weekday 1..7, day of the month,
// month, year 00..99 (2000..2099).
#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#define DS1307_REG_COUNT 7
#define DS1307_YEAR_MIN  2000
#define DS1307_YEAR_MAX  2099

// Fill t from the registers. False if the clock is halted (CH set) or a
// register holds a value that is not a valid date or time.
bool ds1307_regs_decode(const uint8_t regs[DS1307_REG_COUNT], struct tm *t);

// Fill the registers from t's date and time, in 24-hour mode with the clock
// running; the weekday is computed from the date. False (registers left
// alone) if the date is not real or out of DS1307_YEAR_MIN..DS1307_YEAR_MAX, or
// the time is out of range.
bool ds1307_regs_encode(const struct tm *t, uint8_t regs[DS1307_REG_COUNT]);
