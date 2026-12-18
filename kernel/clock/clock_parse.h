// Parsing the date and time the user types. Pure C (no ESP-IDF), tested on
// the host.
#pragma once

#include <time.h>

// The years the real-time clock can hold (it stores two digits).
#define CLOCK_YEAR_MIN 2000
#define CLOCK_YEAR_MAX 2099

// Parse "YYYY-MM-DD" (month and day may have one digit; spaces around are
// allowed) into t's tm_year, tm_mon and tm_mday; other fields are left
// alone. Returns NULL on success, or a message saying what is wrong.
const char *clock_parse_date(const char *text, struct tm *t);

// Parse "HH:MM" or "HH:MM:SS" (24-hour; each field one or two digits;
// seconds 0 if left out) into tm_hour, tm_min and tm_sec. Returns NULL on
// success, or a message saying what is wrong.
const char *clock_parse_time(const char *text, struct tm *t);

// Parse a UTC offset "+HH:MM" or "-HH:MM" (sign and two digits each; no
// spaces) from -12:00 to +14:00 into minutes east of UTC. Returns NULL on
// success, or a message saying what is wrong (*minutes is then untouched).
const char *clock_parse_utc_offset(const char *text, int *minutes);

// The POSIX TZ string for a fixed offset of `minutes` east of UTC, written
// into buf (at least CLOCK_TZ_MAX bytes): "UTC0", "UTC+3" for -03:00 (POSIX
// counts west, so the sign is inverted), "UTC-5:30" for +05:30.
#define CLOCK_TZ_MAX 16
void clock_tz_string(int minutes, char *buf);

// Seconds since 1970 for t's fields read as UTC (the inverse of gmtime_r,
// for the years 1970..2099; tm_wday, tm_yday and tm_isdst are ignored).
time_t clock_timegm(const struct tm *t);
