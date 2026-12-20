#include <math.h>
#include <stdio.h>
#include <string.h>

#include "weather_chart_geom.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void hours(wx_hour *h, int n, time_t t0)
{
    memset(h, 0, n * sizeof *h);
    for (int i = 0; i < n; i++) {
        h[i].t = t0 + i * 3600;
        h[i].feels = 20;
        h[i].wind = h[i].gusts = 10;
    }
}

int main(void)
{
    wx_hour h[48];
    hours(h, 48, 1797724800);          // 2026-12-20 00:00 UTC
    h[3].feels = 12.3;
    h[9].feels = 27.8;
    wxg_scale s = wxg_scale_feels(h, 48);
    CHECK(s.lo == 10 && s.hi == 30);
    for (int i = 0; i < 48; i++)
        h[i].feels = 12;
    s = wxg_scale_feels(h, 48);
    CHECK(s.lo == 10 && s.hi == 20);           // all equal: a 10-degree span
    for (int i = 0; i < 48; i++)
        h[i].feels = 10;
    s = wxg_scale_feels(h, 48);
    CHECK(s.lo == 10 && s.hi == 20);
    for (int i = 0; i < 48; i++)
        h[i].feels = -3.2;
    s = wxg_scale_feels(h, 48);
    CHECK(s.lo == -5 && s.hi == 5);
    h[0].feels = NAN;
    s = wxg_scale_feels(h, 48);
    CHECK(s.lo == -5 && s.hi == 5);            // NaN ignored
    for (int i = 0; i < 48; i++)
        h[i].feels = NAN;
    s = wxg_scale_feels(h, 48);
    CHECK(s.lo == 0 && s.hi == 10);
    s = wxg_scale_feels(h, 0);
    CHECK(s.lo == 0 && s.hi == 10);

    hours(h, 48, 1797724800);
    for (int i = 0; i < 48; i++)
        h[i].rain = h[i].snow = 0;
    CHECK(wxg_rain_top(h, 48, WX_METRIC) == 5);
    CHECK(wxg_rain_top(h, 48, WX_IMPERIAL) == 0.2);
    h[5].rain = 4;
    h[5].snow = 3;                              // stacked: 7
    CHECK(wxg_rain_top(h, 48, WX_METRIC) == 7);
    h[6].rain = NAN;
    h[6].snow = 1;
    CHECK(wxg_rain_top(h, 48, WX_METRIC) == 7);
    CHECK(wxg_wind_top(h, 48, WX_METRIC) == 30);
    CHECK(wxg_wind_top(h, 48, WX_IMPERIAL) == 20);
    h[7].gusts = 55;
    h[8].wind = 31;
    CHECK(wxg_wind_top(h, 48, WX_METRIC) == 55);
    h[9].gusts = NAN;
    CHECK(wxg_wind_top(h, 48, WX_METRIC) == 55);

    CHECK(wxg_x(0, 48, 4, 295) == 4);
    CHECK(wxg_x(47, 48, 4, 295) == 295);
    CHECK(wxg_x(0, 48, 4, 635) == 4);
    CHECK(wxg_x(47, 48, 4, 635) == 635);
    CHECK(wxg_x(0, 1, 4, 635) == 4);
    CHECK(wxg_y(10, 10, 30, 0, 100) == 100);
    CHECK(wxg_y(30, 10, 30, 0, 100) == 0);
    CHECK(wxg_y(20, 10, 30, 0, 100) == 50);
    CHECK(wxg_y(99, 10, 30, 0, 100) == 0);      // clamped
    CHECK(wxg_y(NAN, 10, 30, 0, 100) == 100);

    // Marks: hours start at the place's local midnight (offset -3 h: 03:00 UTC)
    wxg_mark m[16];
    hours(h, 48, 1797724800 + 3 * 3600);
    int n = wxg_marks(h, 48, -10800, m, 16);
    CHECK(n == 8);                              // 00 06 12 18 twice
    CHECK(m[0].i == 0 && m[0].hour == 0 && m[0].midnight);
    CHECK(m[1].i == 6 && m[1].hour == 6 && !m[1].midnight);
    CHECK(m[4].i == 24 && m[4].midnight);
    CHECK(m[7].i == 42 && m[7].hour == 18);
    // Hours starting at 03:00 local: first mark is 06 (i = 3), midnight at i = 21
    hours(h, 48, 1797724800 + 3 * 3600 + 3 * 3600);
    n = wxg_marks(h, 48, -10800, m, 16);
    CHECK(m[0].i == 3 && m[0].hour == 6);
    CHECK(m[3].i == 21 && m[3].midnight);
    // +05:30: local hours are at UTC :30, so the data's t is local-aligned
    hours(h, 48, 1797724800 - 19800);           // local midnight
    n = wxg_marks(h, 48, 19800, m, 16);
    CHECK(n == 8 && m[0].i == 0 && m[0].midnight && m[4].i == 24);
    // Not aligned to the local hour: no marks
    hours(h, 48, 1797724800);
    n = wxg_marks(h, 48, 19800, m, 16);
    CHECK(n == 0);
    // max cuts
    hours(h, 48, 1797724800);
    n = wxg_marks(h, 48, 0, m, 3);
    CHECK(n == 3);

    if (fails == 0)
        printf("ok\n");
    return fails != 0;
}
