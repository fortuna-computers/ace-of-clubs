# Weather (`/sys/wm/weather`, task 17.17)

The GUI program `weather` (`programs/wm/weather/`): current conditions, a 48-hour chart and a
7-day forecast for a list of places, through Open-Meteo (`api.open-meteo.com` and its geocoding
API, JSON through cJSON, no key). Behavior: `doc/user/apps/gui/weather.md` (written by 17.17b).
Plan: `weather.md` (17.17a-e).

## Code map

(Written by 17.17a and extended by each 17.17 subtask.)

- `programs/wm/weather/weather_api.[ch]` (17.17a): pure; URL builders (`wx_url_forecast`, `wx_url_geocode`), `wx_parse_forecast` (now, 48 hours, 7 days; null is NaN; rain = rain + showers), `wx_parse_geocode`, the WMO table (`wx_code_kind`/`wx_code_text`), `wx_compass`, `wx_local`. `weather_places.[ch]`: the `~/.weather-places` list (load drops bad lines on stderr, save through `.tmp`, add/remove/set_home). Host tests and real-answer fixtures in `programs/wm/weather/test/` (`fixtures/`).
- `weather.c` (17.17b): the window (place drop-down, now band as labels, `ui_list` 7-day list, status), one `http_fetcher` watched by `ui_watch_fd` (latest request wins; per-place cache by lat/lon, 10 min fresh, 30 min timer), menu, logs on stderr. `weather_fmt.[ch]`: pure text formatters (host test `test_weather_fmt`). Board test `test/board/weather.t`.
- `weather_settings.[ch]` (17.17c): the settings window (places list, geocoding search with its own `http_fetcher`, units radios); edits `app.places` through a pointer, saves at each change, and calls `weather_places_changed()` / `weather_units_changed()` defined in `weather.c`. `ui` has no raise call, so Settings... on an open window only focuses its field. Built with `ui z` libraries and `ACE_HTTP_ONLY ACE_CJSON`; stack 32 KB, main-thread peak not measured yet.
- `weather_art_data.[ch]` (generated from the art sheet, 9.15c; was `weather_icons_art`, drawn in code in 17.17e): the icons (ten kinds, 16 and 32 px, night variants for clear and partly) and the 16x24 seven-segment digits; `weather_icons.[ch]`: `art_fvb` into card slots and upload (again on `UI_LOST`), `wx_icon`, `wx_digit`. Host test `test_weather_icons` checks the images.
- `weather_chart.[ch]` (17.17d): the chart, a custom widget (`wx_chart_new`, `wx_chart_set` copies the hours) that only draws; `weather_chart_geom.[ch]`: its pure numbers (feels-like scale, rain and wind tops with unit floors, x and y of a point, 6-hour and midnight marks from the place's offset), host test `test_weather_chart_geom`. Colors are constants at the top of `weather_chart.c`.

## Decisions

- **2026-12-19, Weather program (17.17).** Andre's choices:
  - **Scope:** a "now" band, a 48-hour chart and a 7-day list, plus weather icons and a big
    number (the full version, not the minimal one).
  - **Feels-like first:** the apparent temperature is the big number in the now band, and the
    chart and the daily Min/Max use it. The air temperature is a small secondary line. Why:
    it is what Andre dresses for.
  - **Chart:** feels-like as a line, rain and snow as bars (different colors), and wind
    (speed, gusts) in a band of its own, over 48 hours.
  - **Several places:** one home plus travel destinations, added and removed in the program's
    settings window. They are switched from a drop-down in the toolbar, and the program opens
    on home.
  - **The list is a file:** `~/.weather-places`, one place per line
    (`name<TAB>lat<TAB>lon<TAB>timezone`), with **the first line as home**. "Set as home"
    moves a line to the top. Why: one file holds all the data, its order is the drop-down's
    order, and startup needs no geocoding. It follows the bookmark files'
    (`~/.ftp-bookmarks`) practice of a per-user list in `$HOME`.
  - **Units:** the setting `weather.units` (`metric` or `imperial`) in `system.conf`, also
    changed in the settings window (`ace_config_set`).
  - **Icons:** placeholders drawn in code by 17.17e (as `sdk/ui/ui_fileicons.c` does), which
    Andre redraws later. 9.15 (the UI art sheet) **depends on 17.17e** and moves them into
    the sheet as a `weather` group, with the big digits.
  - **Structure (as news 17.16):** everything inside the program, with no `sdk/` library.
    Fetching goes through `http_fetch` (17.15b); JSON goes through cJSON (17.15a).
  - **Times** are shown in the place's own time zone (the API's `utc_offset_seconds`), not
    the board's: Andre looks at destinations.
- **2026-12-21, The feels-like number is text in Terminus 10x20 (9.15d).** (Andre.) A small widget (`feels_proc`) draws it in `/sys/fonts/terminus-10x20.fvf`, the largest font the system has (built-in fonts stop at 7x14), twice 1 px apart for bold (as `ui_code` does); it falls back to font 0 if the font cannot load (logged by `ui_font_load`). A missing value's en dash shows as `-` (the font has no U+2013). The `wx_digit_*` images are gone from `sheet.txt`.
