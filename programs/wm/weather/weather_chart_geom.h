// The chart's numbers (17.17d): scales, positions and the axis marks. Pure, so the host tests
// cover it; weather_chart.c only draws what this computes.
#pragma once

#include <stdbool.h>
#include <time.h>

#include "weather_api.h"

typedef struct { double lo, hi; } wxg_scale;

// Feels-like scale: the data's min and max (NaN ignored) rounded out to multiples of 5, at least
// 10 wide (12.3..27.8 gives 10..30; all equal 12 gives 10..20). No data: 0..10.
wxg_scale wxg_scale_feels(const wx_hour *h, int n);
// The top of the rain band (rain + snow stacked) and of the wind band (gusts and speed): the data's
// max, but at least the floor of the unit (5 mm or 0.2 in; 30 km/h or 20 mph). Bottom is 0.
double wxg_rain_top(const wx_hour *h, int n, wx_units u);
double wxg_wind_top(const wx_hour *h, int n, wx_units u);

// x of hour i of n between x0 and x1 (both ends included); n < 2 gives x0.
int wxg_x(int i, int n, int x0, int x1);
// y of a value on a scale, y_top for hi and y_bottom for lo, clamped between them.
int wxg_y(double v, double lo, double hi, int y_top, int y_bottom);

// An axis mark: the hour index and the local hour (0-23); midnight when hour is 0.
typedef struct { int i; int hour; bool midnight; } wxg_mark;
// Every hour of h that is a multiple of 6 on the place's clock (t + utc_offset). Returns the
// count, at most max.
int wxg_marks(const wx_hour *h, int n, int utc_offset, wxg_mark *out, int max);
