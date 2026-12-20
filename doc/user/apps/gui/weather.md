# Weather

The weather for a list of places in a window: the current conditions with the feels-like
temperature first, a 48-hour chart and a 7-day list. The data comes from [Open-Meteo](https://open-meteo.com)
(free for non-commercial use, no key). The Start menu has it under Internet > Weather. The
icons and the big digits are drawn by the program itself (placeholders until the UI art sheet, task 9.15).

## Usage

```
weather
```

It takes no arguments: a bad one prints `usage: weather` and exits 2. Without the window manager
it prints `weather: can't reach the window manager: ...` and exits 1.

## The window

```
+-------------------------------------------------+
| [ Porto (home)        v ]            [ Refresh ]|
|  Feels like 21°                                 |
|  Air 23° · Partly cloudy                        |
|  Humidity 60% · Wind 15 km/h NE, gusts 30 · 1015 hPa |
|  Sunrise 07:42 · Sunset 17:18                   |
|  Local time 14:05 (UTC-03:00)                   |
|  [ 48-hour chart: feels-like, rain, wind ]      |
| Day     Weather        Min  Max  Rain  Rain % Wind |
| Today   Partly cloudy  17°  25°  1.5   40%   22 km/h |
+-------------------------------------------------+
| Updated 14:05 · 1 KB, 0.6 s                     |
+-------------------------------------------------+
```

- **Place drop-down:** the places in the order of the places file; the first is the home, shown
  as `Name (home)`. The program opens on home. Picking a place shows what it has from the last
  10 minutes, else fetches it (the old numbers stay on screen meanwhile).
- **Now band:** an icon of the sky (a moon at night for clear and partly cloudy) and the
  feels-like temperature in big digits (what the day feels like, the number to dress for),
  then the air temperature and the sky, humidity, wind (speed, compass point, gusts) and
  pressure, the sunrise and sunset of today, and the local time **at the place** (the API's
  UTC offset), not the board's.
- **48-hour chart:** three bands over one time axis, starting at the current hour at the
  left ("now"). The top band is the feels-like line (red) with its lowest and highest values
  labelled; the scale is rounded out to 5 degrees and a faint line marks 0 when the range
  crosses it. The middle band has the rain per hour as blue bars (snow stacked on top in white)
  and the chance of rain as a lighter blue line over 0-100%; its scale is at least 5 mm (0.2 in)
  and its top value is written at the right. The bottom band is the wind speed (solid green) and
  the gusts (dotted), from 0 to at least 30 km/h (20 mph), with the strongest gust labelled.
  The axis shows the **place's** local hour every 6 hours and a solid line at each local
  midnight with the weekday. A small sky icon sits above each 6-hour mark. A missing value leaves a gap in the line. The chart hides when
  the window is too short, so the list keeps its room.
- **7-day list:** day ("Today", "Tue 22") with the sky icon, sky, the lowest and highest feels-like, rain (and
  snow, `+2.0 cm`) of the day, the chance of rain and the highest wind.
- **Status line:** `Updated 14:05 · 1 KB, 0.6 s` (the board's local time), `Fetching NAME...`,
  or the error. After an error the last numbers stay and the line ends with `(stale)`.
- A fetch is repeated every 30 minutes for the shown place.

## Menus and keys

| Item | Key | Does |
|---|---|---|
| Weather > Refresh | F5 | fetches the shown place now (the Refresh button does the same) |
| Weather > Settings... | | opens the settings window (below) |
| Weather > Quit | Ctrl+Q | closes the window |
| Help > Weather Help | | this page |

## Places

`~/.weather-places` (in `$HOME`) holds one place per line, the first being home:

```
name<TAB>latitude<TAB>longitude<TAB>timezone
```

Latitude and longitude are in degrees with 4 decimals. A bad line (wrong number of fields, a
value out of range, an empty name) is skipped with a message on stderr; the file keeps at most 20
places. With no places the window says `No places yet: Weather > Settings...`; with no `HOME`
it says `No HOME: places cannot be saved`. The settings window edits the file.

## Settings

Weather > Settings... opens a window (one at a time) with three parts. With no saved places it
opens by itself, with the cursor in the search box.

- **Places:** the saved places, home first. **Remove** takes the selected one out (removing the
  home makes the next place home); **Set as home** moves it to the top. Each change is written
  to `~/.weather-places` at once, and the main window's drop-down follows (it keeps the shown
  place when it is still listed, else shows home). If the file can't be written the message
  says `Could not save ...` and the change stays in memory.
- **Add a place:** type a name and press Enter (or Search): up to 10 matches from Open-Meteo's
  geocoding (`Name, region, country`) are listed. **Add** (or a double-click) adds the selected
  one. The line under it says `Searching...`, `No place called X`, `Already in the list` or
  `20 places at most`, or the error.
- **Units:** Metric or Imperial, written to `weather.units`; the forecast is fetched again in
  the new units.

## Units

`weather.units` in [system.conf](../../configuration.md): `metric` (°C, km/h, mm, cm of snow)
or `imperial` (°F, mph, inch). It is read at each fetch.

```
config set weather.units imperial
```

## Test knobs

`WEATHER_API_URL` replaces `https://api.open-meteo.com` and `WEATHER_GEO_URL` replaces
`https://geocoding-api.open-meteo.com` (the board test points them at `nc -l`).
Each fetch writes `weather: GET /v1/forecast: 200, 9834 bytes, 612 ms` on stderr, and a failure
`weather: /v1/forecast: REASON`; a search logs `weather: GET /v1/search: ...` the same way.
