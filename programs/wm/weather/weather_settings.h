// weather_settings: the settings window of `weather` (task 17.17c): the saved places (remove,
// set as home), a geocoding search to add one, and the units. One window at a time. It edits
// the places the main window owns and tells it through the two functions weather.c defines.
#pragma once
#include <stdbool.h>

#include "weather_places.h"

// Open the window (or, when open, focus its search field). places is edited in place and saved
// to path at each change (path NULL: kept in memory only, with a message). focus_search puts the
// cursor in the search field (first start, no places).
void wx_settings_open(wx_places *places, const char *path, bool focus_search);
// Close it and free its fetcher (the program is quitting). A no-op when not open.
void wx_settings_close(void);

// Defined by weather.c: the places changed (rebuild the drop-down, keep the shown place if it
// is still listed, else home); the units changed (drop the cached forecasts, refetch).
void weather_places_changed(void);
void weather_units_changed(void);
