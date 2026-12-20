#include "weather_fmt.h"

#include <math.h>
#include <stdio.h>

#define DASH "\xe2\x80\x93"     // U+2013

static long rounded(double v)
{
    // Halves away from zero; an integer has no negative zero ("-0°" never shows). The kernel
    // does not export lround.
    return (long)(v < 0 ? v - 0.5 : v + 0.5);
}

void wx_fmt_temp(char *out, size_t n, double v)
{
    if (isnan(v))
        snprintf(out, n, DASH);
    else
        snprintf(out, n, "%ld\xc2\xb0", rounded(v));
}

void wx_fmt_speed(char *out, size_t n, double v, wx_units u)
{
    if (isnan(v))
        snprintf(out, n, DASH);
    else
        snprintf(out, n, "%ld %s", rounded(v), u == WX_IMPERIAL ? "mph" : "km/h");
}

void wx_fmt_pressure(char *out, size_t n, double v)
{
    if (isnan(v))
        snprintf(out, n, DASH);
    else
        snprintf(out, n, "%ld hPa", rounded(v));
}

void wx_fmt_percent(char *out, size_t n, double v)
{
    if (isnan(v))
        snprintf(out, n, DASH);
    else
        snprintf(out, n, "%ld%%", rounded(v));
}

void wx_fmt_rain(char *out, size_t n, double rain, double snow, wx_units u)
{
    if (isnan(rain)) {
        snprintf(out, n, DASH);
        return;
    }
    bool imp = u == WX_IMPERIAL;
    int len = snprintf(out, n, imp ? "%.2f" : "%.1f", rain);
    double min_snow = imp ? 0.02 : 0.05;
    if (!isnan(snow) && snow > min_snow && len > 0 && (size_t)len < n)
        snprintf(out + len, n - (size_t)len, imp ? " +%.1f in" : " +%.1f cm", snow);
}

void wx_fmt_clock(char *out, size_t n, time_t t, int utc_offset)
{
    if (t == 0) {
        snprintf(out, n, DASH);
        return;
    }
    struct tm tm;
    wx_local(t, utc_offset, &tm);
    snprintf(out, n, "%02d:%02d", tm.tm_hour, tm.tm_min);
}

void wx_fmt_offset(char *out, size_t n, int utc_offset)
{
    int a = utc_offset < 0 ? -utc_offset : utc_offset;
    snprintf(out, n, "UTC%c%02d:%02d", utc_offset < 0 ? '-' : '+', a / 3600, a % 3600 / 60);
}

void wx_fmt_day(char *out, size_t n, time_t t, time_t now, int utc_offset)
{
    static const char *const names[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
    struct tm a, b;
    wx_local(t, utc_offset, &a);
    wx_local(now, utc_offset, &b);
    if (a.tm_year == b.tm_year && a.tm_yday == b.tm_yday)
        snprintf(out, n, "Today");
    else
        snprintf(out, n, "%s %d", names[a.tm_wday % 7], a.tm_mday);
}
