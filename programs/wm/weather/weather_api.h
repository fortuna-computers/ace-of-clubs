// weather_api: Open-Meteo's URLs and answers (forecast, geocoding) and the WMO weather codes.
// Pure: no I/O. Answers are read with cJSON (sdk/cjson) into structs the caller frees.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#define WX_ERR_MAX 96
#define WX_NAME_MAX 96
#define WX_TZ_MAX 48

typedef enum { WX_CLEAR, WX_PARTLY, WX_CLOUDY, WX_FOG, WX_DRIZZLE, WX_RAIN, WX_FREEZING,
               WX_SNOW, WX_SHOWERS, WX_STORM, WX_KIND_COUNT } wx_kind;

// WMO code -> kind and English text ("Partly cloudy", "Heavy rain"). An unknown code is
// WX_CLOUDY and "Code N" (the text in a static buffer, for that case only).
wx_kind wx_code_kind(int code);
const char *wx_code_text(int code);

typedef enum { WX_METRIC, WX_IMPERIAL } wx_units;
// From "metric" / "imperial"; anything else (and NULL) is metric.
wx_units wx_units_parse(const char *s);

// malloc'd URLs; NULL with errno set (ENOMEM, or EINVAL for an empty argument). Latitude and
// longitude are printed with 4 decimals.
char *wx_url_forecast(const char *base, double lat, double lon, wx_units u);
char *wx_url_geocode(const char *base, const char *words);

// Values the API leaves null are NaN.
typedef struct { time_t t; double feels, air, humidity, wind, wind_dir, gusts, pressure;
                 int code; bool day; } wx_now;
typedef struct { time_t t; double feels, rain_prob, rain, snow, wind, gusts;
                 int code; bool day; } wx_hour;               // rain = rain + showers
typedef struct { time_t t, sunrise, sunset; double feels_min, feels_max, air_min, air_max,
                 precip, snow, rain_prob, wind_max; int code; } wx_day;
typedef struct { wx_now now; wx_hour *hours; int n_hours; wx_day *days; int n_days;
                 int utc_offset; } wx_forecast;               // seconds east of UTC

// 0, or -1 with err: "bad JSON at byte N", "API error: <reason>", "no <field> field",
// "hourly arrays differ in length". *out is zeroed on failure.
int wx_parse_forecast(const char *json, size_t len, wx_forecast *out, char *err, size_t n);
void wx_forecast_free(wx_forecast *f);

typedef struct { char name[WX_NAME_MAX]; double lat, lon; char tz[WX_TZ_MAX]; } wx_place;
// Up to max results; name = "Name, admin1, country" (empty parts, and an admin1 equal to the
// name, left out). No match is 0, not an error. Returns the count, or -1 with err.
int wx_parse_geocode(const char *json, size_t len, wx_place *out, int max, char *err, size_t n);

const char *wx_compass(double deg);                           // "N", "NE", ... 8 points
// Local time at the place: t + utc_offset through gmtime_r (no time zone database).
struct tm *wx_local(time_t t, int utc_offset, struct tm *out);
