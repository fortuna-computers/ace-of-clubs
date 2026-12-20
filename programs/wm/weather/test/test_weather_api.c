// Host test of weather_api: URLs, the forecast and geocoding readers (fixtures are real
// Open-Meteo answers, trimmed), the WMO table and the small helpers.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "weather_api.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

// A fixture next to this file: __FILE__ is the path the compiler was given.
static char *fixture(const char *name, size_t *len)
{
    char path[512];
    snprintf(path, sizeof path, "%s", __FILE__);
    char *slash = strrchr(path, '/');
    snprintf(slash != NULL ? slash + 1 : path, sizeof path - (size_t)(slash != NULL ? slash + 1 - path : 0),
             "fixtures/%s", name);
    FILE *f = fopen(path, "rb");
    if (f == NULL) {
        printf("FAIL: can't open %s\n", path);
        fails++;
        return NULL;
    }
    char *buf = malloc(1 << 20);
    *len = fread(buf, 1, (1 << 20) - 1, f);
    buf[*len] = '\0';
    fclose(f);
    return buf;
}

static void test_urls(void)
{
    char *u = wx_url_forecast("https://x.test", -23.5505, -46.6333, WX_METRIC);
    CHECK(u != NULL && strncmp(u, "https://x.test/v1/forecast?latitude=-23.5505&longitude=-46.6333&", 63) == 0);
    CHECK(strstr(u, "forecast_hours=48") != NULL && strstr(u, "forecast_days=7") != NULL);
    CHECK(strstr(u, "fahrenheit") == NULL && strstr(u, "mph") == NULL);
    free(u);
    u = wx_url_forecast("https://x.test", 41.14961, 8.5, WX_IMPERIAL);
    CHECK(strstr(u, "latitude=41.1496&longitude=8.5000") != NULL);
    CHECK(strstr(u, "&temperature_unit=fahrenheit&wind_speed_unit=mph&precipitation_unit=inch") != NULL);
    free(u);
    CHECK(wx_url_forecast("https://x.test", 91, 0, WX_METRIC) == NULL);
    u = wx_url_geocode("https://g.test", "São Paulo & co");
    CHECK(u != NULL && strcmp(u, "https://g.test/v1/search?name=S%C3%A3o%20Paulo%20%26%20co&count=10&language=en&format=json") == 0);
    free(u);
    CHECK(wx_url_geocode("https://g.test", "") == NULL);
}

static void test_forecast(void)
{
    size_t len;
    char err[WX_ERR_MAX];
    char *j = fixture("forecast.json", &len);
    wx_forecast f;
    CHECK(j != NULL && wx_parse_forecast(j, len, &f, err, sizeof err) == 0);
    CHECK(f.n_hours == 48 && f.n_days == 7);
    CHECK(f.now.t == 1797739200 && f.now.code == 3 && !f.now.day);
    CHECK(fabs(f.now.feels - 7.5) < 1e-9 && fabs(f.now.air - 11.2) < 1e-9);
    CHECK(fabs(f.now.pressure - 1017.5) < 1e-9 && fabs(f.now.wind_dir - 321) < 1e-9);
    CHECK(f.utc_offset == 0);
    CHECK(f.hours[0].t == 1797739200 && f.hours[1].t == 1797742800);
    CHECK(f.days[0].sunrise == 1797753350 && f.days[0].t == 1797724800);
    wx_forecast_free(&f);
    CHECK(f.hours == NULL && f.n_hours == 0);

    // rain + showers, null as NaN, and the offset
    const char *small =
        "{\"utc_offset_seconds\":-10800,\"current\":{\"time\":100,\"apparent_temperature\":null},"
        "\"hourly\":{\"time\":[1,2],\"apparent_temperature\":[1.5,null],\"precipitation_probability\":[10,20],"
        "\"rain\":[1.0,0.5],\"showers\":[0.25,null],\"snowfall\":[0,0],\"wind_speed_10m\":[1,2],"
        "\"wind_gusts_10m\":[3,4],\"weather_code\":[61,0],\"is_day\":[1,0]},"
        "\"daily\":{\"time\":[0],\"weather_code\":[0],\"apparent_temperature_max\":[1],"
        "\"apparent_temperature_min\":[0],\"temperature_2m_max\":[1],\"temperature_2m_min\":[0],"
        "\"precipitation_sum\":[0],\"snowfall_sum\":[0],\"precipitation_probability_max\":[0],"
        "\"wind_speed_10m_max\":[0],\"sunrise\":[5],\"sunset\":[9]}}";
    CHECK(wx_parse_forecast(small, strlen(small), &f, err, sizeof err) == 0);
    CHECK(f.utc_offset == -10800 && isnan(f.now.feels));
    CHECK(fabs(f.hours[0].rain - 1.25) < 1e-9 && fabs(f.hours[1].rain - 0.5) < 1e-9);
    CHECK(isnan(f.hours[1].feels) && !f.hours[1].day && f.hours[0].code == 61);
    wx_forecast_free(&f);

    // arrays of different lengths: one gust missing
    const char *gust = "\"wind_gusts_10m\":[3,4]";
    char *bad = malloc(strlen(small) + 1);
    strcpy(bad, small);
    char *g = strstr(bad, gust);
    CHECK(g != NULL);
    memcpy(g, "\"wind_gusts_10m\":[3]  ", strlen(gust));     // spaces keep the length
    CHECK(wx_parse_forecast(bad, strlen(bad), &f, err, sizeof err) == -1);
    CHECK(strcmp(err, "hourly arrays differ in length") == 0);
    free(bad);

    free(j);
    j = fixture("error.json", &len);
    CHECK(wx_parse_forecast(j, len, &f, err, sizeof err) == -1);
    CHECK(strncmp(err, "API error: Latitude must be", 27) == 0);
    free(j);
    j = fixture("forecast.json", &len);
    CHECK(wx_parse_forecast(j, len / 2, &f, err, sizeof err) == -1);
    CHECK(strncmp(err, "bad JSON", 8) == 0);
    CHECK(wx_parse_forecast("{\"current\":{}}", 14, &f, err, sizeof err) == -1);
    CHECK(strcmp(err, "no hourly field") == 0);
    free(j);
}

static void test_geocode(void)
{
    size_t len;
    char err[WX_ERR_MAX];
    wx_place pl[10];
    char *j = fixture("geo.json", &len);
    int n = wx_parse_geocode(j, len, pl, 10, err, sizeof err);
    CHECK(n >= 2);
    CHECK(strcmp(pl[0].name, "Porto, Porto District, Portugal") == 0);
    CHECK(fabs(pl[0].lat - 41.1485) < 1e-6 && strcmp(pl[0].tz, "Europe/Lisbon") == 0);
    CHECK(wx_parse_geocode(j, len, pl, 3, err, sizeof err) == 3);
    free(j);
    const char *same = "{\"results\":[{\"name\":\"Paris\",\"latitude\":1,\"longitude\":2,\"admin1\":\"Paris\","
                       "\"country\":\"France\"},{\"name\":\"Nowhere\",\"latitude\":3,\"longitude\":4}]}";
    CHECK(wx_parse_geocode(same, strlen(same), pl, 10, err, sizeof err) == 2);
    CHECK(strcmp(pl[0].name, "Paris, France") == 0 && strcmp(pl[1].name, "Nowhere") == 0);
    j = fixture("geo_none.json", &len);
    CHECK(wx_parse_geocode(j, len, pl, 10, err, sizeof err) == 0);
    free(j);
    CHECK(wx_parse_geocode("{oops", 5, pl, 10, err, sizeof err) == -1);
}

static void test_helpers(void)
{
    CHECK(wx_code_kind(0) == WX_CLEAR && wx_code_kind(3) == WX_CLOUDY);
    CHECK(wx_code_kind(61) == WX_RAIN && wx_code_kind(95) == WX_STORM);
    CHECK(wx_code_kind(86) == WX_SNOW && wx_code_kind(66) == WX_FREEZING);
    CHECK(strcmp(wx_code_text(2), "Partly cloudy") == 0 && strcmp(wx_code_text(65), "Heavy rain") == 0);
    CHECK(wx_code_kind(42) == WX_CLOUDY && strcmp(wx_code_text(42), "Code 42") == 0);
    CHECK(wx_units_parse("imperial") == WX_IMPERIAL && wx_units_parse("metric") == WX_METRIC);
    CHECK(wx_units_parse("x") == WX_METRIC && wx_units_parse(NULL) == WX_METRIC);
    CHECK(strcmp(wx_compass(0), "N") == 0 && strcmp(wx_compass(44), "NE") == 0);
    CHECK(strcmp(wx_compass(46), "NE") == 0 && strcmp(wx_compass(350), "N") == 0);
    CHECK(strcmp(wx_compass(360), "N") == 0);
    struct tm tm;
    wx_local(1797724800 + 60, -10800, &tm);    // 00:01 UTC is 21:01 the day before at -03:00
    CHECK(tm.tm_hour == 21 && tm.tm_min == 1);
    wx_local(86400 * 100 + 60, -10800, &tm);   // 00:01 UTC, day 100 -> 21:01 on day 99
    struct tm prev;
    wx_local(86400 * 99, 0, &prev);
    CHECK(tm.tm_hour == 21 && tm.tm_mday == prev.tm_mday);
}

int main(void)
{
    test_urls();
    test_forecast();
    test_geocode();
    test_helpers();
    if (fails == 0)
        printf("test_weather_api: all passed\n");
    return fails != 0;
}
