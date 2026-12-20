// weather_fmt: the small text formatters of the weather window (pure, host-tested). A NaN
// value shows as "–". Temperatures are rounded to whole degrees and never print "-0".
#pragma once
#include <stddef.h>
#include <time.h>

#include "weather_api.h"

// "21°" (the unit letter is left out: the header says it); NaN: "–".
void wx_fmt_temp(char *out, size_t n, double v);
// "15 km/h" or "15 mph"; NaN: "–".
void wx_fmt_speed(char *out, size_t n, double v, wx_units u);
// Pressure "1015 hPa" (inHg is not offered: the API's pressure_msl stays in hPa).
void wx_fmt_pressure(char *out, size_t n, double v);
// "60%"; NaN: "–".
void wx_fmt_percent(char *out, size_t n, double v);
// The Rain cell: "2.4" (mm, one decimal) or "0.10" (inch, two), with " +2 cm" / " +1 in" of
// snow appended when snow is above 0.05 (cm) / 0.02 (in); NaN rain: "–".
void wx_fmt_rain(char *out, size_t n, double rain, double snow, wx_units u);
// "14:05" at the place (t + utc_offset); t 0: "–".
void wx_fmt_clock(char *out, size_t n, time_t t, int utc_offset);
// "UTC-03:00", "UTC+05:30", "UTC+00:00".
void wx_fmt_offset(char *out, size_t n, int utc_offset);
// "Today" when t falls on the same local day as now, else "Tue 22".
void wx_fmt_day(char *out, size_t n, time_t t, time_t now, int utc_offset);
