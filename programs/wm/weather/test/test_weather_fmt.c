#include <math.h>
#include <stdio.h>
#include <string.h>

#include "weather_fmt.h"

static int fails;
#define EQ(got, want) do { if (strcmp((got), (want)) != 0) { \
    printf("FAIL line %d: got \"%s\", want \"%s\"\n", __LINE__, (got), (want)); fails++; } } while (0)

int main(void)
{
    char b[64];
    wx_fmt_temp(b, sizeof b, 20.6); EQ(b, "21\xc2\xb0");
    wx_fmt_temp(b, sizeof b, -0.4); EQ(b, "0\xc2\xb0");           // not "-0"
    wx_fmt_temp(b, sizeof b, -7.5); EQ(b, "-8\xc2\xb0");
    wx_fmt_temp(b, sizeof b, NAN); EQ(b, "\xe2\x80\x93");
    wx_fmt_speed(b, sizeof b, 14.6, WX_METRIC); EQ(b, "15 km/h");
    wx_fmt_speed(b, sizeof b, 9.2, WX_IMPERIAL); EQ(b, "9 mph");
    wx_fmt_speed(b, sizeof b, NAN, WX_METRIC); EQ(b, "\xe2\x80\x93");
    wx_fmt_pressure(b, sizeof b, 1017.5); EQ(b, "1018 hPa");
    wx_fmt_percent(b, sizeof b, 60); EQ(b, "60%");
    wx_fmt_percent(b, sizeof b, NAN); EQ(b, "\xe2\x80\x93");
    wx_fmt_rain(b, sizeof b, 2.44, 0, WX_METRIC); EQ(b, "2.4");
    wx_fmt_rain(b, sizeof b, 0, 0.02, WX_METRIC); EQ(b, "0.0");   // trace snow is left out
    wx_fmt_rain(b, sizeof b, 1.0, 2.0, WX_METRIC); EQ(b, "1.0 +2.0 cm");
    wx_fmt_rain(b, sizeof b, 0.104, 0.5, WX_IMPERIAL); EQ(b, "0.10 +0.5 in");
    wx_fmt_rain(b, sizeof b, 1.0, NAN, WX_METRIC); EQ(b, "1.0");
    wx_fmt_rain(b, sizeof b, NAN, 1.0, WX_METRIC); EQ(b, "\xe2\x80\x93");
    // 1797739200 = 2026-12-20 04:00 UTC
    wx_fmt_clock(b, sizeof b, 1797739200, 0); EQ(b, "04:00");
    wx_fmt_clock(b, sizeof b, 1797739200, -10800); EQ(b, "01:00");
    wx_fmt_clock(b, sizeof b, 0, 0); EQ(b, "\xe2\x80\x93");
    wx_fmt_offset(b, sizeof b, -10800); EQ(b, "UTC-03:00");
    wx_fmt_offset(b, sizeof b, 19800); EQ(b, "UTC+05:30");
    wx_fmt_offset(b, sizeof b, 0); EQ(b, "UTC+00:00");
    // 2026-12-20 04:00 UTC is a Sunday
    wx_fmt_day(b, sizeof b, 1797739200, 1797739200, 0); EQ(b, "Today");
    wx_fmt_day(b, sizeof b, 1797739200 + 86400, 1797739200, 0); EQ(b, "Mon 21");
    wx_fmt_day(b, sizeof b, 1797739200 - 5 * 3600, 1797739200, 0); EQ(b, "Sat 19");    // 23:00 the day before
    wx_fmt_day(b, sizeof b, 1797739200 - 5 * 3600, 1797739200, -10800); EQ(b, "Sat 19");   // 20:00 Sat vs 01:00 Sun
    wx_fmt_day(b, sizeof b, 1797739200 + 3600, 1797739200, -10800); EQ(b, "Today");       // 02:00 and 01:00 Sun
    if (fails == 0)
        printf("test_weather_fmt: ok\n");
    return fails != 0;
}
