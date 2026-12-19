# Weather (`/sys/wm/weather`, task 17.17)

The GUI program `weather` (`programs/wm/weather/`): current conditions, a 48-hour chart and a
7-day forecast for a list of places, through Open-Meteo (`api.open-meteo.com` and its geocoding
API, JSON through cJSON, no key). Behavior: `doc/user/apps/gui/weather.md` (written by 17.17b).
Plan: `weather.md` (17.17a-e).

## Code map

(Written by 17.17a and extended by each 17.17 subtask.)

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
