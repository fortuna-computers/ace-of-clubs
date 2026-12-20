#include "weather_chart_geom.h"

#include <math.h>

wxg_scale wxg_scale_feels(const wx_hour *h, int n)
{
    double lo = INFINITY, hi = -INFINITY;
    for (int i = 0; i < n; i++) {
        if (isnan(h[i].feels))
            continue;
        if (h[i].feels < lo)
            lo = h[i].feels;
        if (h[i].feels > hi)
            hi = h[i].feels;
    }
    wxg_scale s = { 0, 10 };
    if (lo > hi)
        return s;
    s.lo = floor(lo / 5) * 5;
    s.hi = ceil(hi / 5) * 5;
    if (s.hi - s.lo < 10)
        s.hi = s.lo + 10;
    return s;
}

double wxg_rain_top(const wx_hour *h, int n, wx_units u)
{
    double top = u == WX_IMPERIAL ? 0.2 : 5;
    for (int i = 0; i < n; i++) {
        double v = (isnan(h[i].rain) ? 0 : h[i].rain) + (isnan(h[i].snow) ? 0 : h[i].snow);
        if (v > top)
            top = v;
    }
    return top;
}

double wxg_wind_top(const wx_hour *h, int n, wx_units u)
{
    double top = u == WX_IMPERIAL ? 20 : 30;
    for (int i = 0; i < n; i++) {
        if (!isnan(h[i].wind) && h[i].wind > top)
            top = h[i].wind;
        if (!isnan(h[i].gusts) && h[i].gusts > top)
            top = h[i].gusts;
    }
    return top;
}

int wxg_x(int i, int n, int x0, int x1)
{
    if (n < 2)
        return x0;
    return x0 + (int)floor(((double)i * (x1 - x0) / (n - 1)) + 0.5);
}

int wxg_y(double v, double lo, double hi, int y_top, int y_bottom)
{
    if (hi <= lo || isnan(v))
        return y_bottom;
    double f = (v - lo) / (hi - lo);
    if (f < 0)
        f = 0;
    if (f > 1)
        f = 1;
    return y_bottom - (int)floor((f * (y_bottom - y_top)) + 0.5);
}

int wxg_marks(const wx_hour *h, int n, int utc_offset, wxg_mark *out, int max)
{
    int count = 0;
    for (int i = 0; i < n && count < max; i++) {
        long local = (long)h[i].t + utc_offset;
        if (((local % 3600) + 3600) % 3600 != 0)
            continue;
        int hour = (int)((((local / 3600) % 24) + 24) % 24);
        if (hour % 6 != 0)
            continue;
        out[count].i = i;
        out[count].hour = hour;
        out[count].midnight = hour == 0;
        count++;
    }
    return count;
}
