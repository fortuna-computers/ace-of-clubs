// weather_places: the saved places, one per line in ~/.weather-places; the first is home.
#pragma once
#include "weather_api.h"

#define WX_PLACES_MAX 20

typedef struct { wx_place v[WX_PLACES_MAX]; int n; } wx_places;     // v[0] is home

// Line format: name<TAB>lat<TAB>lon<TAB>tz. A missing file is an empty list (0). A bad line is
// dropped with a message on stderr naming its number and why.
int wx_places_load(wx_places *p, const char *path);
// Writes PATH.tmp then renames it. 0, or -1 with errno.
int wx_places_save(const wx_places *p, const char *path);
// -1 with ENOSPC when full, EEXIST for the same lat/lon (within 0.0001), EINVAL for an empty
// name or one holding a tab or newline.
int wx_places_add(wx_places *p, const wx_place *pl);
int wx_places_remove(wx_places *p, int i);                 // EINVAL out of range
int wx_places_set_home(wx_places *p, int i);               // moves i to 0, the order kept
char *wx_places_path(void);                                // "$HOME/.weather-places"; NULL: no HOME
