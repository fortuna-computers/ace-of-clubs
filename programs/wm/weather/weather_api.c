#include "weather_api.h"

#include <cJSON.h>
#include <errno.h>
#include <stdarg.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- WMO codes: the table is data ----------------------------------------------------------------

static const struct { int code; wx_kind kind; const char *text; } wmo[] = {
    {0, WX_CLEAR, "Clear sky"},
    {1, WX_PARTLY, "Mostly clear"}, {2, WX_PARTLY, "Partly cloudy"}, {3, WX_CLOUDY, "Overcast"},
    {45, WX_FOG, "Fog"}, {48, WX_FOG, "Rime fog"},
    {51, WX_DRIZZLE, "Light drizzle"}, {53, WX_DRIZZLE, "Drizzle"}, {55, WX_DRIZZLE, "Heavy drizzle"},
    {56, WX_FREEZING, "Light freezing drizzle"}, {57, WX_FREEZING, "Freezing drizzle"},
    {61, WX_RAIN, "Light rain"}, {63, WX_RAIN, "Rain"}, {65, WX_RAIN, "Heavy rain"},
    {66, WX_FREEZING, "Light freezing rain"}, {67, WX_FREEZING, "Freezing rain"},
    {71, WX_SNOW, "Light snow"}, {73, WX_SNOW, "Snow"}, {75, WX_SNOW, "Heavy snow"},
    {77, WX_SNOW, "Snow grains"},
    {80, WX_SHOWERS, "Light showers"}, {81, WX_SHOWERS, "Showers"}, {82, WX_SHOWERS, "Violent showers"},
    {85, WX_SNOW, "Snow showers"}, {86, WX_SNOW, "Heavy snow showers"},
    {95, WX_STORM, "Thunderstorm"}, {96, WX_STORM, "Thunderstorm with hail"},
    {99, WX_STORM, "Thunderstorm with heavy hail"},
};

static int wmo_find(int code)
{
    for (size_t i = 0; i < sizeof wmo / sizeof wmo[0]; i++)
        if (wmo[i].code == code)
            return (int)i;
    return -1;
}

wx_kind wx_code_kind(int code)
{
    int i = wmo_find(code);
    return i < 0 ? WX_CLOUDY : wmo[i].kind;
}

const char *wx_code_text(int code)
{
    static char unknown[16];
    int i = wmo_find(code);
    if (i >= 0)
        return wmo[i].text;
    snprintf(unknown, sizeof unknown, "Code %d", code);
    return unknown;
}

wx_units wx_units_parse(const char *s)
{
    return s != NULL && strcmp(s, "imperial") == 0 ? WX_IMPERIAL : WX_METRIC;
}

// ---- URLs ---------------------------------------------------------------------------------------

static char *dup_printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

static char *dup_printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    if (n < 0) {
        errno = EINVAL;
        return NULL;
    }
    char *s = malloc((size_t)n + 1);
    if (s == NULL)
        return NULL;
    va_start(ap, fmt);
    vsnprintf(s, (size_t)n + 1, fmt, ap);
    va_end(ap);
    return s;
}

char *wx_url_forecast(const char *base, double lat, double lon, wx_units u)
{
    if (base == NULL || base[0] == '\0' || !(fabs(lat) <= 90) || !(fabs(lon) <= 180)) {
        errno = EINVAL;
        return NULL;
    }
    return dup_printf(
        "%s/v1/forecast?latitude=%.4f&longitude=%.4f&timezone=auto&timeformat=unixtime"
        "&forecast_days=7&forecast_hours=48"
        "&current=temperature_2m,apparent_temperature,relative_humidity_2m,is_day,weather_code,"
        "wind_speed_10m,wind_direction_10m,wind_gusts_10m,pressure_msl"
        "&hourly=apparent_temperature,precipitation_probability,rain,showers,snowfall,"
        "wind_speed_10m,wind_gusts_10m,weather_code,is_day"
        "&daily=weather_code,apparent_temperature_max,apparent_temperature_min,temperature_2m_max,"
        "temperature_2m_min,precipitation_sum,snowfall_sum,precipitation_probability_max,"
        "wind_speed_10m_max,sunrise,sunset%s",
        base, lat, lon,
        u == WX_IMPERIAL ? "&temperature_unit=fahrenheit&wind_speed_unit=mph&precipitation_unit=inch" : "");
}

char *wx_url_geocode(const char *base, const char *words)
{
    if (base == NULL || base[0] == '\0' || words == NULL || words[0] == '\0') {
        errno = EINVAL;
        return NULL;
    }
    size_t n = strlen(words);
    char *enc = malloc(n * 3 + 1);
    if (enc == NULL)
        return NULL;
    char *o = enc;
    for (const unsigned char *p = (const unsigned char *)words; *p != '\0'; p++) {
        if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') ||
            *p == '-' || *p == '_' || *p == '.' || *p == '~')
            *o++ = (char)*p;
        else
            o += sprintf(o, "%%%02X", *p);
    }
    *o = '\0';
    char *url = dup_printf("%s/v1/search?name=%s&count=10&language=en&format=json", base, enc);
    free(enc);
    return url;
}

// ---- Forecast -----------------------------------------------------------------------------------

static void set_err(char *err, size_t n, const char *fmt, ...)
{
    if (err == NULL || n == 0)
        return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(err, n, fmt, ap);
    va_end(ap);
}

// A number member, or NaN when it is missing or null.
static double num(const cJSON *obj, const char *name)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, name);
    return cJSON_IsNumber(v) ? v->valuedouble : NAN;
}

static double num_at(const cJSON *arr, int i)
{
    const cJSON *v = cJSON_GetArrayItem(arr, i);
    return cJSON_IsNumber(v) ? v->valuedouble : NAN;
}

static int int_of(double v, int dflt)
{
    return isnan(v) ? dflt : (int)v;
}

// A field array: *arr is the array named `name` in obj, or NULL and err when absent.
static int need_array(const cJSON *obj, const char *where, const char *name, const cJSON **arr,
                      char *err, size_t en)
{
    *arr = cJSON_GetObjectItemCaseSensitive(obj, name);
    if (!cJSON_IsArray(*arr)) {
        set_err(err, en, "no %s.%s field", where, name);
        return -1;
    }
    return 0;
}

void wx_forecast_free(wx_forecast *f)
{
    if (f == NULL)
        return;
    free(f->hours);
    free(f->days);
    memset(f, 0, sizeof *f);
}

static int read_hours(const cJSON *h, wx_forecast *out, char *err, size_t en)
{
    const cJSON *time, *feels, *prob, *rain, *show, *snow, *wind, *gust, *code, *day;
    if (need_array(h, "hourly", "time", &time, err, en) ||
        need_array(h, "hourly", "apparent_temperature", &feels, err, en) ||
        need_array(h, "hourly", "precipitation_probability", &prob, err, en) ||
        need_array(h, "hourly", "rain", &rain, err, en) ||
        need_array(h, "hourly", "showers", &show, err, en) ||
        need_array(h, "hourly", "snowfall", &snow, err, en) ||
        need_array(h, "hourly", "wind_speed_10m", &wind, err, en) ||
        need_array(h, "hourly", "wind_gusts_10m", &gust, err, en) ||
        need_array(h, "hourly", "weather_code", &code, err, en) ||
        need_array(h, "hourly", "is_day", &day, err, en))
        return -1;
    int n = cJSON_GetArraySize(time);
    const cJSON *all[] = {feels, prob, rain, show, snow, wind, gust, code, day};
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++)
        if (cJSON_GetArraySize(all[i]) != n) {
            set_err(err, en, "hourly arrays differ in length");
            return -1;
        }
    out->hours = calloc((size_t)n + 1, sizeof *out->hours);
    if (out->hours == NULL) {
        set_err(err, en, "out of memory");
        return -1;
    }
    out->n_hours = n;
    for (int i = 0; i < n; i++) {
        wx_hour *w = &out->hours[i];
        w->t = (time_t)num_at(time, i);
        w->feels = num_at(feels, i);
        w->rain_prob = num_at(prob, i);
        double r = num_at(rain, i), s = num_at(show, i);
        w->rain = isnan(r) ? s : (isnan(s) ? r : r + s);
        w->snow = num_at(snow, i);
        w->wind = num_at(wind, i);
        w->gusts = num_at(gust, i);
        w->code = int_of(num_at(code, i), 0);
        w->day = int_of(num_at(day, i), 1) != 0;
    }
    return 0;
}

static int read_days(const cJSON *d, wx_forecast *out, char *err, size_t en)
{
    const cJSON *time, *code, *fmax, *fmin, *amax, *amin, *prec, *snow, *prob, *wind, *rise, *set;
    if (need_array(d, "daily", "time", &time, err, en) ||
        need_array(d, "daily", "weather_code", &code, err, en) ||
        need_array(d, "daily", "apparent_temperature_max", &fmax, err, en) ||
        need_array(d, "daily", "apparent_temperature_min", &fmin, err, en) ||
        need_array(d, "daily", "temperature_2m_max", &amax, err, en) ||
        need_array(d, "daily", "temperature_2m_min", &amin, err, en) ||
        need_array(d, "daily", "precipitation_sum", &prec, err, en) ||
        need_array(d, "daily", "snowfall_sum", &snow, err, en) ||
        need_array(d, "daily", "precipitation_probability_max", &prob, err, en) ||
        need_array(d, "daily", "wind_speed_10m_max", &wind, err, en) ||
        need_array(d, "daily", "sunrise", &rise, err, en) ||
        need_array(d, "daily", "sunset", &set, err, en))
        return -1;
    int n = cJSON_GetArraySize(time);
    const cJSON *all[] = {code, fmax, fmin, amax, amin, prec, snow, prob, wind, rise, set};
    for (size_t i = 0; i < sizeof all / sizeof all[0]; i++)
        if (cJSON_GetArraySize(all[i]) != n) {
            set_err(err, en, "daily arrays differ in length");
            return -1;
        }
    out->days = calloc((size_t)n + 1, sizeof *out->days);
    if (out->days == NULL) {
        set_err(err, en, "out of memory");
        return -1;
    }
    out->n_days = n;
    for (int i = 0; i < n; i++) {
        wx_day *w = &out->days[i];
        w->t = (time_t)num_at(time, i);
        w->sunrise = (time_t)int_of(num_at(rise, i), 0);
        w->sunset = (time_t)int_of(num_at(set, i), 0);
        w->feels_max = num_at(fmax, i);
        w->feels_min = num_at(fmin, i);
        w->air_max = num_at(amax, i);
        w->air_min = num_at(amin, i);
        w->precip = num_at(prec, i);
        w->snow = num_at(snow, i);
        w->rain_prob = num_at(prob, i);
        w->wind_max = num_at(wind, i);
        w->code = int_of(num_at(code, i), 0);
    }
    return 0;
}

int wx_parse_forecast(const char *json, size_t len, wx_forecast *out, char *err, size_t n)
{
    memset(out, 0, sizeof *out);
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (root == NULL) {
        const char *at = cJSON_GetErrorPtr();
        set_err(err, n, "bad JSON at byte %ld", at != NULL ? (long)(at - json) : 0L);
        return -1;
    }
    int rc = -1;
    const cJSON *e = cJSON_GetObjectItemCaseSensitive(root, "error");
    if (cJSON_IsTrue(e)) {
        const cJSON *why = cJSON_GetObjectItemCaseSensitive(root, "reason");
        set_err(err, n, "API error: %s", cJSON_IsString(why) ? why->valuestring : "unknown");
        goto done;
    }
    const cJSON *cur = cJSON_GetObjectItemCaseSensitive(root, "current");
    const cJSON *hourly = cJSON_GetObjectItemCaseSensitive(root, "hourly");
    const cJSON *daily = cJSON_GetObjectItemCaseSensitive(root, "daily");
    if (!cJSON_IsObject(cur)) { set_err(err, n, "no current field"); goto done; }
    if (!cJSON_IsObject(hourly)) { set_err(err, n, "no hourly field"); goto done; }
    if (!cJSON_IsObject(daily)) { set_err(err, n, "no daily field"); goto done; }
    out->utc_offset = int_of(num(root, "utc_offset_seconds"), 0);
    out->now = (wx_now){
        .t = (time_t)int_of(num(cur, "time"), 0),
        .feels = num(cur, "apparent_temperature"), .air = num(cur, "temperature_2m"),
        .humidity = num(cur, "relative_humidity_2m"), .wind = num(cur, "wind_speed_10m"),
        .wind_dir = num(cur, "wind_direction_10m"), .gusts = num(cur, "wind_gusts_10m"),
        .pressure = num(cur, "pressure_msl"), .code = int_of(num(cur, "weather_code"), 0),
        .day = int_of(num(cur, "is_day"), 1) != 0,
    };
    if (read_hours(hourly, out, err, n) != 0 || read_days(daily, out, err, n) != 0)
        goto done;
    rc = 0;
done:
    cJSON_Delete(root);
    if (rc != 0)
        wx_forecast_free(out);
    return rc;
}

// ---- Geocoding ----------------------------------------------------------------------------------

static const char *str(const cJSON *obj, const char *name)
{
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(obj, name);
    return cJSON_IsString(v) && v->valuestring != NULL ? v->valuestring : "";
}

int wx_parse_geocode(const char *json, size_t len, wx_place *out, int max, char *err, size_t n)
{
    cJSON *root = cJSON_ParseWithLength(json, len);
    if (root == NULL) {
        const char *at = cJSON_GetErrorPtr();
        set_err(err, n, "bad JSON at byte %ld", at != NULL ? (long)(at - json) : 0L);
        return -1;
    }
    int count = 0;
    const cJSON *e = cJSON_GetObjectItemCaseSensitive(root, "error");
    if (cJSON_IsTrue(e)) {
        const cJSON *why = cJSON_GetObjectItemCaseSensitive(root, "reason");
        set_err(err, n, "API error: %s", cJSON_IsString(why) ? why->valuestring : "unknown");
        cJSON_Delete(root);
        return -1;
    }
    const cJSON *res = cJSON_GetObjectItemCaseSensitive(root, "results");
    const cJSON *r;
    cJSON_ArrayForEach(r, res) {
        if (count >= max)
            break;
        double lat = num(r, "latitude"), lon = num(r, "longitude");
        const char *name = str(r, "name"), *admin = str(r, "admin1"), *country = str(r, "country");
        if (name[0] == '\0' || isnan(lat) || isnan(lon))
            continue;
        wx_place *p = &out[count];
        memset(p, 0, sizeof *p);
        int o = snprintf(p->name, sizeof p->name, "%s", name);
        if (admin[0] != '\0' && strcmp(admin, name) != 0 && o < (int)sizeof p->name)
            o += snprintf(p->name + o, sizeof p->name - (size_t)o, ", %s", admin);
        if (country[0] != '\0' && o < (int)sizeof p->name)
            snprintf(p->name + o, sizeof p->name - (size_t)o, ", %s", country);
        p->lat = lat;
        p->lon = lon;
        snprintf(p->tz, sizeof p->tz, "%s", str(r, "timezone"));
        count++;
    }
    cJSON_Delete(root);
    return count;
}

// ---- Small helpers ------------------------------------------------------------------------------

const char *wx_compass(double deg)
{
    static const char *const pts[] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    if (isnan(deg))
        return "";
    double d = fmod(deg, 360.0);
    if (d < 0)
        d += 360.0;
    return pts[(int)((d + 22.5) / 45.0) % 8];
}

struct tm *wx_local(time_t t, int utc_offset, struct tm *out)
{
    time_t local = t + utc_offset;
    return gmtime_r(&local, out);
}
