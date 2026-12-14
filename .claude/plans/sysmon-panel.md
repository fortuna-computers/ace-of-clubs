# 9.18b System monitor, WM panel

## Goal
The WM draws a system monitor panel on the desktop (the root window), top right: CPU, RAM and PSRAM area charts, temperature, hostname, private IP, the public IP slot (filled by 9.18c), and an SD usage bar. The Settings app gets the two color keys. Needs 9.18a. Effort M.

## Decisions
See `modules/apps/gui.md` Decisions "System monitor (9.18) planned". What the code needs beyond it:

- **Keys** (`[wm]`, read with the theme, `programs/wm/wm_theme.c` table at line ~28, so `wm reload` / `THEME_RELOAD` applies them): `show_monitor` (yes/no, default yes), `monitor` (COLOR, the graphs, bar and text; default: a color that reads well on the default desktop, e.g. the bar text's default), `monitor_back` (COLOR or `none`, default `none`: the panel's rectangle is filled with the plain desktop color, without the pattern).
- **Font:** built-in slot 4 (tiny5, 6×9), fixed whatever `[wm] font` is.
- **Geometry** (constants in one place): panel 128 px wide, its right edge 8 px from the screen's right, its top 8 px below the menu bar. Inner margin 4 px.
  - Three chart blocks, each a label line (9 px) above a 120 × 24 px chart, 3 px gap: `CPU 23%`, `RAM 45% 176K free` (internal heap: used = total − free), `PSRAM 12% 7.0M free`.
  - Then text lines: `Temp 41.5 C` (`Temp -` when the call fails); the hostname (`wifi.hostname`, the same source the WM's Wi-Fi drop-down uses); `IP a.b.c.d` and `Public a.b.c.d` (`Public -` until 9.18c fills it) when connected, else one line `Disconnected`.
  - SD: a label `SD 1.2G / 15G` (used / size of `/sd` from `ace_fs_mounts`) above a bar 120 × 6 px (outline + used part filled). Without `/sd`: `No SD card`, no bar.
  - The panel's height follows from the lines and is fixed to the largest case (connected), so the rectangle never changes size.
- **Charts:** history of 120 samples per chart (percent 0-100), 1 px per sample, newest on the right; a column is filled from the bottom up to its value's height. CPU = Δbusy/Δtotal of both cores together, from `ace_cpu_times`.
- **Timing:** one sample per second on the WM's main loop timer, the way `bar_timeout()`/`bar_tick()` drive the clock (`programs/wm/wm.c:614-645`); SD every 30 s, and at start and on `wm reload`.
- **Drawing per tick:** for each chart, set the clip (0x9A) to the chart on the root, scroll it 1 px left (`fc_scroll`, `dx = 1`, background = the panel's fill), clear the clip, draw the new column. Redraw only the label lines whose text changed (fill the line's rectangle, then text). Anything the scroll reports as an Expose (covered parts) comes back through the root's Expose path.
- **Exposes:** the root's Expose handler (`programs/wm/wm_windows.c:216`, which calls `paint_desktop`) also repaints the panel's part of the rectangle from the stored state (history, texts), clipped to it. `paint_desktop` must not paint the pattern inside the panel's rectangle when the panel is shown.

## Steps
1. `programs/wm/wm_monitor_data.c` / `.h`, plain C, host-tested: history ring (push, read column i), percent math (load from two `ace_cpu_times` samples, heap percent), and the text formatters (`CPU 23%`, sizes as `176K`/`7.0M`/`1.2G`, `Temp 41.5 C`, the SD label), the panel layout (rectangles of each block from the screen width and bar height). No card calls.
2. `programs/wm/wm_monitor.c`: samples the calls each tick, draws (above), exposes, start/stop on `show_monitor`, re-layout and full repaint on `wm reload` and on a screen change. Hooks: the main loop timer, the root Expose path and `paint_desktop`'s exclusion.
3. Theme keys in `wm_theme.c` / `wm_theme.h`.
4. Settings: two rows in `programs/settings/settings_theme.c`'s key table (line ~8): `{ "wm", "monitor", "System monitor", ST_COLOR }`, `{ "wm", "monitor_back", "System monitor background", ST_COLOR_NONE }`. Check whether the theme presets in `/sys/etc/themes/*.conf` (`programs/etc/`) should set them. Set them where the preset's desktop color would make the default unreadable.
5. Tests (below).
6. Docs: `doc/user/apps/gui/wm.md` (what the panel shows, the update rates, that it's under the windows); `doc/user/configuration.md` "The theme" (the three keys); `doc/user/apps/gui/settings.md` if it lists the Appearance keys. Code map: `modules/apps/gui.md` gets `wm_monitor_data.c` and `wm_monitor.c`. A screenshot of the desktop for `wm.md` if the screenshot tool runs (`kernel/tools/screenshot.py`). Add "System monitor panel's look" to COVERAGE "Checks by hand".

## Tests
- Host (`programs/wm/test/test_wm_monitor.c`, added to the WM's host test build like `test_wm_calendar.c`):
  - History: pushing 125 samples keeps the last 120 in order; an empty history reads as 0.
  - CPU load: equal samples (Δtotal 0) → 0, not a division by zero; busy delta > total delta (clock skew) → 100; two cores summed.
  - Heap percent: total 0 → 0; free > total → 0.
  - Sizes: 0 → `0K`, 1023 → `0K` or `1K` (pick and test the rounding), 176 KB → `176K`, 7.0 MB → `7.0M`, 15 GB → `15G`, 1.2 GB → `1.2G`.
  - Temperature text: 415 → `41.5 C`, −15 → `-1.5 C`, failure → `Temp -`.
  - Layout: on 640 px and 424 px screens, the panel is inside the screen, below the bar, and the rectangles don't overlap.
- Board (`test/board/wm.t`): with the WM running, `wm reload` after `config set wm show_monitor no` and back to `yes` leaves the WM running (no crash). The screen's content isn't checked automatically: the look is a hand check.
- Host tests: `make test`. Board: `make board-test BOARD_TEST_ARGS="wm settings"`.

## Open
- Provisional (OPEN_QUESTIONS "System monitor sizes and rates"): panel size, 2-minute history, default colors.
