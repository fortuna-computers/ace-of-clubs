# Plan: Weather `weather` (17.17a-e)

Goal: the GUI program `/sys/wm/weather` (Start menu `[Internet]` > "Weather"): for a list of
places (home first), the current conditions with feels-like as the big number, a 48-hour chart
(feels-like, rain/snow, wind) and a 7-day list, from Open-Meteo. Decisions: modules/apps/weather.md
"Weather program (17.17)". This plan adds only what the code needs.

**Depends on 17.15a (cJSON, `sdk/cjson/`, recipe `ACE_CJSON`) and 17.15b (`sdk/http/http_fetch.h`,
in `ACE_HTTP`).** Check `TASKS.md` before starting 17.17a; if 17.15 named them differently,
follow 17.15. Read first: `sdk/http/http_fetch.h`, `doc/developer/json.md`, the news program
(`programs/wm/news/`, if 17.16 is developed: the closest model for the window, the API split and
the tests; else `programs/wm/gopherwin/`), `sdk/ui/ui.h` (custom widget example at the top,
`ui_draw_*` at :344, `ui_dropdown_new` :762, `ui_list_set_columns`/`ui_list_set_icon` :738,
`ui_timer` :89, `ui_input_box` :1010), `sdk/include/ace/config.h`, `sdk/ui/ui_fileicons.c` (code-drawn
FVB icons, the model for 17.17e), `programs/wm/ftpwin/ftp_marks.c:21` (a `$HOME` list file).

## The API (what the code talks to)

Before writing the fixtures, fetch real answers once from the PC and trim them into
`programs/wm/weather/test/fixtures/` (`forecast.json`, `geo.json`, `geo_none.json`,
`error.json`). Correct the shapes below if they differ (also whether hourly with `forecast_hours`
starts at the current hour).

- **Forecast:** base `https://api.open-meteo.com` (env `WEATHER_API_URL` replaces it, test only),
  `GET /v1/forecast?latitude=LAT&longitude=LON&timezone=auto&timeformat=unixtime&forecast_days=7&forecast_hours=48`
  `&current=temperature_2m,apparent_temperature,relative_humidity_2m,is_day,weather_code,wind_speed_10m,wind_direction_10m,wind_gusts_10m,pressure_msl`
  `&hourly=apparent_temperature,precipitation_probability,rain,showers,snowfall,wind_speed_10m,wind_gusts_10m,weather_code,is_day`
  `&daily=weather_code,apparent_temperature_max,apparent_temperature_min,temperature_2m_max,temperature_2m_min,precipitation_sum,snowfall_sum,precipitation_probability_max,wind_speed_10m_max,sunrise,sunset`
  plus, for `imperial`: `&temperature_unit=fahrenheit&wind_speed_unit=mph&precipitation_unit=inch`.
  Answer: `{"utc_offset_seconds":3600,"timezone":"Europe/Lisbon","current":{"time":..,"temperature_2m":..,...},
  "hourly":{"time":[..],"apparent_temperature":[..],...},"daily":{"time":[..],...}}`, each
  `hourly`/`daily` field an array of the same length; values may be `null` (keep as NaN).
  Error: HTTP 400 `{"error":true,"reason":"..."}`.
- **Geocoding:** base `https://geocoding-api.open-meteo.com` (env `WEATHER_GEO_URL`),
  `GET /v1/search?name=WORDS&count=10&language=en&format=json` (WORDS URL-encoded). Answer:
  `{"results":[{"name":"Porto","latitude":41.14961,"longitude":-8.61099,"country":"Portugal",
  "admin1":"Porto","timezone":"Europe/Lisbon"},...]}`; no match: no `results` field.

## 17.17a `weather_api` and `weather_places`, host tests. Effort M.

1. **`programs/wm/weather/weather_api.[ch]`** (pure, no I/O):
   ```c
   typedef enum { WX_CLEAR, WX_PARTLY, WX_CLOUDY, WX_FOG, WX_DRIZZLE, WX_RAIN, WX_FREEZING,
                  WX_SNOW, WX_SHOWERS, WX_STORM, WX_KIND_COUNT } wx_kind;
   // WMO code -> kind and English text ("Partly cloudy", "Heavy rain"); unknown code:
   // WX_CLOUDY and "Code N" (text in a static buffer for that case only).
   wx_kind wx_code_kind(int code); const char *wx_code_text(int code);
   typedef enum { WX_METRIC, WX_IMPERIAL } wx_units;   // from "metric"/"imperial"; else metric
   wx_units wx_units_parse(const char *s);
   // malloc'd URLs; NULL and errno (ENOMEM). lat/lon printed with 4 decimals.
   char *wx_url_forecast(const char *base, double lat, double lon, wx_units u);
   char *wx_url_geocode(const char *base, const char *words);
   typedef struct { time_t t; double feels, air, humidity, wind, wind_dir, gusts, pressure;
                    int code; bool day; } wx_now;
   typedef struct { time_t t; double feels, rain_prob, rain, snow, wind, gusts;
                    int code; bool day; } wx_hour;           // rain = rain + showers
   typedef struct { time_t t, sunrise, sunset; double feels_min, feels_max, air_min, air_max,
                    precip, snow, rain_prob, wind_max; int code; } wx_day;
   typedef struct { wx_now now; wx_hour *hours; int n_hours; wx_day *days; int n_days;
                    int utc_offset; } wx_forecast;          // seconds east of UTC
   // 0, or -1 with err: "bad JSON at byte N", "API error: <reason>", "no <field> field",
   // "hourly arrays differ in length".
   int wx_parse_forecast(const char *json, size_t len, wx_forecast *out, char *err, size_t n);
   void wx_forecast_free(wx_forecast *f);
   typedef struct { char name[96]; double lat, lon; char tz[48]; } wx_place;
   // Up to max results; name = "Name, admin1, country" (empty parts and an admin1 equal to
   // name left out). 0 results is not an error. Returns the count, or -1 with err.
   int wx_parse_geocode(const char *json, size_t len, wx_place *out, int max, char *err, size_t n);
   const char *wx_compass(double deg);                       // "N", "NE", ... 8 points
   // Local time at the place: t + utc_offset through gmtime_r (no TZ database).
   struct tm *wx_local(time_t t, int utc_offset, struct tm *out);
   ```
   The WMO table is data (an array of {code, kind, text}): 0 clear; 1-2 partly; 3 cloudy;
   45, 48 fog; 51-55 drizzle; 56-57, 66-67 freezing; 61-65 rain; 71-77 snow; 80-82 showers;
   85-86 snow showers (kind SNOW); 95-99 storm.
2. **`programs/wm/weather/weather_places.[ch]`**:
   ```c
   #define WX_PLACES_MAX 20
   typedef struct { wx_place v[WX_PLACES_MAX]; int n; } wx_places;   // v[0] is home
   int wx_places_load(wx_places *p, const char *path);  // missing file: n 0, returns 0
   int wx_places_save(const wx_places *p, const char *path);  // PATH.tmp then rename
   int wx_places_add(wx_places *p, const wx_place *pl);       // ENOSPC full; EEXIST same lat/lon
   int wx_places_remove(wx_places *p, int i);                 // EINVAL out of range
   int wx_places_set_home(wx_places *p, int i);               // moves i to 0, order kept
   char *wx_places_path(void);                                 // "$HOME/.weather-places"; NULL: no HOME
   ```
   Line format `name<TAB>lat<TAB>lon<TAB>tz\n`, lat/lon `%.4f`. On load, a bad line (wrong
   field count, lat outside -90..90, lon outside -180..180, empty name) is dropped with
   `weather: ~/.weather-places line N: <why>` on stderr; lines past 20 are dropped the same
   way. Names with a tab or newline are refused by `add` (EINVAL). "Same place" for EEXIST:
   lat and lon both within 0.0001.
3. **Build:** host tests in `test/host.mk` (as `test_gopher_icons`), linking cJSON's source.
4. **Code map** in `modules/apps/weather.md` (the files, the fixtures).

**Tests (17.17a).** `test_weather_api`: forecast URL holds lat/lon with 4 decimals (a negative
one), `forecast_hours=48`, and the imperial parameters only for imperial; geocode URL encodes
spaces, `&` and a UTF-8 name (`São Paulo`); parse the forecast fixture (now fields, 48 hours,
7 days, `utc_offset`, rain = rain + showers); a `null` in an hourly array is NaN; arrays of
different lengths give the error; the error fixture gives "API error: ..."; truncated JSON
gives "bad JSON"; geocode fixture (names built, admin1 equal to name dropped, `max` 3 cuts);
no-results fixture gives 0; `wx_code_kind`/`text` for 0, 3, 61, 95 and an unknown 42;
`wx_compass` for 0, 44, 46, 350, 360; `wx_local` with offset -10800 across midnight UTC.
`test_weather_places`: round trip of 3 places; home moves with `set_home` and the others keep
their order; add the 21st gives ENOSPC; a duplicate gives EEXIST; bad lines (3 fields, lat 91,
empty name) dropped and the good ones kept; missing file is an empty list; `save` leaves no
`.tmp`.

## 17.17b The window. Effort M.

1. **`programs/wm/weather/weather.c`**: window about 640x460, resizable. Menu bar: Weather
   (Refresh F5, Settings..., Quit). Toolbar: the place drop-down (`ui_dropdown`, items in the
   file's order, home shown as "Name (home)") and a Refresh button.
   - **Now band** (text only until 17.17e): "Feels like 21°" (font 2, the largest), under it
   "Air 23° · Partly cloudy", "Humidity 60% · Wind 15 km/h NE, gusts 30 · 1015 hPa",
   "Sunrise 07:42 · Sunset 17:18", and the place's local time "Local time 14:05 (UTC-03:00)".
   Units follow `weather.units`: °C/km/h/mm or °F/mph/in.
   - **Chart area:** an empty placeholder panel of 140 px height until 17.17d.
   - **7-day list:** `ui_list` with columns Day ("Today", "Tue 22"), Weather (text), Min, Max
   (feels-like), Rain (mm, plus snow "+2 cm" when any), Rain %, Wind (max).
   - **Status line:** "Updated 14:05 · 9 KB, 0.6 s" (the board's local time), or the error.
   On an error the last data stays and the status adds "(stale)".
2. **Fetching:** one `http_fetcher` (parallel 1, max 256 KB, `User-Agent: ace-weather/1`),
   watched with `ui_watch_fd`. A new forecast request clears the fetcher first (latest wins).
   Per place, the last forecast stays in memory with its fetch time; showing a place uses it if
   under 10 minutes old, else fetches (and shows the old one meanwhile). A 30-minute
   `ui_timer` refetches the shown place. F5 always fetches. A 400 answer is parsed for the
   API's reason.
3. **Places at start:** `wx_places_load`; opens on home (v[0]). No places: the window shows
   "No places yet: Weather > Settings..." and (17.17c) opens Settings. No HOME: status "No
   HOME: places cannot be saved" and the same empty state.
4. stderr log lines (for the board test): `weather: GET <path>: <status>, <bytes> bytes, <ms> ms`
   and `weather: <path>: <err>`.
5. `weather` takes no arguments (`usage: weather`, exit 2); no WM: exit 1, as gopherwin.
6. **Settings:** `[weather]` in `programs/etc/system.conf`: `# metric (°C, km/h, mm) or
   imperial (°F, mph, inch)` / `units = metric`.
7. **Build:** `rom.cmake`: `program_sources_weather` with `${ACE_UI} ${ACE_HTTP} ${ACE_CJSON}`;
   stack 32 KB to start (TLS on the fetcher's thread, not the main one: measure the main
   thread's peak with the watermark and note it in the comment and the Code map). Start menu:
   `Weather = /sys/wm/weather` under `[Internet]` (`programs/etc/start.menu:25`).
8. **Docs:** `doc/user/apps/gui/weather.md` (window, menus, keys, places file and its format,
   units, the test knobs `WEATHER_API_URL`/`WEATHER_GEO_URL`, Open-Meteo's terms: free for
   non-commercial use, no key), linked from `doc/README.md` and the GUI apps index;
   `weather.units` row in `doc/user/configuration.md`. Code map.

**Tests (17.17b).** Host `test_weather_fmt` for the small text formatters split out of
`weather.c` into `weather_fmt.[ch]` (pure): temperature rounding (-0.4 shows "0°", not "-0°"),
units suffixes, "Today"/weekday from `wx_local`, the Rain cell with and without snow, NaN shows
"–". Board `test/board/weather.t` (`% needs card`, modelled on `gopherwin.t`): usage (exit 2);
no WM (exit 1); with a `~/.weather-places` of one line and
`WEATHER_API_URL=http://127.0.0.1:5303`, `nc -l 5303` answering the forecast fixture: the
request line starts `GET /v1/forecast?latitude=` and holds `forecast_hours=48`; the log line
says `200`; a refused port leaves the window up with an error log line; `config get
weather.units` prints `metric`. Hand checks (COVERAGE "Weather"): the look, switching places,
a real forecast for home.

## 17.17c The settings window and geocoding. Effort M.

1. **`programs/wm/weather/weather_settings.[ch]`**: a non-modal window (`ui_window_new`, one
   at a time; Settings... again raises it) about 420x360:
   - **Places:** a `ui_list` of the saved places (home shown "(home)"), buttons Remove and Set
     as home (disabled with no selection; Remove of home makes the next one home).
   - **Add:** an input and a Search button (Enter searches); results in a second `ui_list`
     ("Name, admin1, country"); Add (or a double-click) adds the selected result. Status text
     under it: "Searching...", "No place called X", "Already in the list", "20 places at most",
     or the error.
   - **Units:** two radio buttons, Metric and Imperial, from and to `weather.units`
     (`ace_config_set`). A change refetches the shown place (the cache is dropped: its numbers
     are in the old units).
   - Every places change is saved at once (`wx_places_save`; a failure shows "Could not save
     ~/.weather-places: <strerror>" and keeps the change in memory). The main window's
     drop-down is rebuilt after each change (keeping the shown place when it still exists, else
     home), through one function `weather.c` exposes (`weather_places_changed()`).
2. Geocoding uses its **own** `http_fetcher` (parallel 1, 64 KB), so a forecast refresh never
   clears a search and the other way round. A new search clears it first.
3. First start with no places opens Settings with the focus in the search input.
4. **Docs:** the user page's Settings section. Code map.

**Tests (17.17c).** Host: covered by 17.17a's places tests (the window only calls them). Board
`weather.t`: no `~/.weather-places` and `WEATHER_GEO_URL=http://127.0.0.1:5304`, `nc -l 5304`
answering `geo.json`: the Settings window opens by itself and nothing is requested until a
search (no line from nc in 2 s). Hand checks: search "Porto" shows several matches, add two,
Set as home reorders the drop-down, Remove home, Units switch to imperial and back, the file's
contents after these.

## 17.17d The chart. Effort M.

1. **`programs/wm/weather/weather_chart.[ch]`**: a custom widget (the counter pattern at the
   top of `ui.h`): `ui_widget *wx_chart_new(ui_widget *parent, int x, int y, int w, int h);`
   `void wx_chart_set(ui_widget *c, const wx_hour *h, int n, int utc_offset, wx_units u);`
   (copies the data; n 0 clears). Three bands sharing the x axis, 48 hours across the width:
   - **Feels-like** (top, about half the height): a line, the scale from the data's min/max
     rounded out to 5°; labels of the min and max values at their points; a faint 0° line when
     the range crosses it.
   - **Rain/snow** (middle, about a quarter): bars per hour, rain (incl. showers) blue, snow
     white on top of it, scale 0..max(5 mm, data max); the probability as a thin line in a
     lighter blue over the same band (0-100%).
   - **Wind** (bottom, about a quarter): speed as a line, gusts as a dotted line, scale
     0..max(30 km/h, gusts max), the max labeled.
   - Axis: a tick every 6 hours with the hour ("06", "12", "18"), a vertical line at each
     local midnight with the weekday ("Wed") beside it, a "now" marker at the first hour.
   - Colors from the 16-color palette, constants at the top of the file; NaN points leave a gap.
2. The pure geometry (scale rounding, x of an hour, y of a value, tick and midnight positions)
   goes in `weather_chart_geom.[ch]` so it is host-testable; the widget only draws.
3. **Docs:** the chart on the user page. Code map.

**Tests (17.17d).** Host `test_weather_chart_geom`: scale rounding (feels 12.3..27.8 gives
10..30; all equal values give a 10° span), rain scale floor 5 mm, wind floor 30, x positions at
both ends for widths 300 and 640, midnights found from `utc_offset` -10800 and +19800, ticks
every 6 local hours. Hand check: the chart for a rainy and a windy place (screenshot in the
commit message's notes).

## 17.17e Icons and the big number. Effort M.

1. **`programs/wm/weather/weather_icons.[ch]`**: placeholders drawn in code into 4-bit FVB
   images and uploaded to card slots, as `sdk/ui/ui_fileicons.c` (color 0 transparent; at most
   14 other colors per image, so 9.15's importer takes them). `int wx_icons_upload(void);`
   `int wx_icon(wx_kind k, bool day, int size);` (size 16 or 32; -1 before upload);
   `int wx_digit(char c);` for `0`-`9`, `-`, `°` (about 16x24). Night variants only for CLEAR
   (moon) and PARTLY (moon and cloud). Simple shapes: sun disc with rays, cloud of three
   circles, drops as short slanted lines, flakes as small crosses, a bolt as a zigzag, fog as
   horizontal lines. Upload again on `UI_LOST`.
2. The now band: the 32 px icon and the feels-like in big digits replace the "Feels like 21°"
   text line (the word "Feels like" stays as a small label above the digits). The 7-day list's
   rows get the 16 px icon (`ui_list_set_icon`); the chart (17.17d) gets the 16 px icon above
   every 6-hour tick.
3. **Docs:** the user page's screenshot (`kernel/tools/screenshot.py -w`). Code map.

**Tests (17.17e).** Host `test_weather_icons` (as `test_gopher_icons`): each image has a valid
FVB header, its size, and at most 15 color indices; every kind has both sizes; `wx_digit` of an
unknown char is -1. Hand check: the icons and digits on screen, night icons after sunset.

## Open

- Gzip on the fetcher (17.5b): Open-Meteo answers about 10 KB; not worth anything special.
- A hover readout on the chart (value under the pointer): not planned.
