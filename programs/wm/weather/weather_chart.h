// The 48-hour chart (17.17d): a custom widget with three bands over one time axis: feels-like
// (line), rain and snow (bars, probability line) and wind (speed line, dotted gusts).
#pragma once

#include "ui.h"
#include "weather_api.h"

ui_widget *wx_chart_new(ui_widget *parent, int x, int y, int w, int h);
// Copies the hours; n 0 clears the chart. utc_offset is the place's, for the axis.
void wx_chart_set(ui_widget *c, const wx_hour *h, int n, int utc_offset, wx_units u);
