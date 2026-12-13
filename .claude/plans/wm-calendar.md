# Plan: calendar drop-down under the bar's clock (task 9.4b)

## Goal

Clicking the clock at the right of the WM's menu bar opens a **calendar
drop-down** in place of today's info drop-down: a month grid with today
marked, `<` `>` to step months, the full date and a live time line, and a
Today button. It is drawn and run by the WM itself (`programs/wm/`), like
the Alt+Tab switcher and the popup menus: no separate program, no protocol
change.

**Do this after 9.4a is committed** (9.4a, in development when this was
written, changes `wm_barparts.c`, `wm_status.c/h` and `wm.h` too).

## Decisions (Andre, 2026-12-08)

- The calendar *is* the clock's drop-down (not a "Calendar..." item that
  starts an app). It replaces the two disabled lines (date, time).
- Drawn by the WM in its own popup window (`bar_create_popup`), not a
  client program; the WM protocol doesn't change.
- Weeks start on **Sunday**, fixed in code (no config key).
- Extras: the full date and a live time line below the grid (updated every
  second while open), and a **Today** button (also the Home key) that goes
  back to the current month.
- Navigation: clickable `<` `>` for months only; **Left/Right** step a
  month while the calendar is open (so, unlike the other drop-downs, they
  don't move to the next bar title there). **No year steps** (no buttons,
  no keys); the 9.4b task text says so.
- Clock not set (`wm_clock_is_set` false): the drop-down shows only "The
  clock is not set" (as now): no grid, no time line, no Today.
- Mockup (sizes, spacing and the exact look are the developer's; colors
  from the theme's menu colors, today in the menu highlight colors):

```
+-----------------------------+
|  <      December 2026     > |
| Su Mo Tu We Th Fr Sa        |
|        1  2  3  4  5        |
|  6  7 [8] 9 10 11 12        |
| 13 14 15 16 17 18 19        |
| 20 21 22 23 24 25 26        |
| 27 28 29 30 31              |
|-----------------------------|
| Tuesday, 08 December 2026   |
| 14:32:07          [Today]   |
+-----------------------------+
```

  The grid always has room for 6 week rows (the popup's height doesn't
  change between months); days of other months are left blank.

## Behavior

- Opens the way every bar title opens (click, press-drag, F10 then arrows
  onto the clock): it always opens on the current month. Hovering to
  another title while it's open switches to that title's drop-down, as for
  menus; clicking the clock's title again, a press outside, Esc or F10
  closes it. Enter does nothing.
- Keys while open: Left/Right = previous/next month, Home = Today, Esc
  closes; others are swallowed (as in a drop-down). Arriving at the clock
  by keyboard (F10, Right from Wi-Fi), the way out is Esc (Left/Right now
  step months): accepted, record in OPEN_QUESTIONS.
- Mouse: `<` and `>` step one month; Today goes to the current month (it
  is drawn disabled when the current month is shown); clicking a day does
  nothing. The wheel does nothing (provisional).
- Years shown: 1900..2099 (provisional); `<` is disabled on January 1900,
  `>` on December 2099, and Left/Right stop there.
- Today's mark and the time line follow the clock: the bar's tick is due
  every second while the calendar is open (`bar_timeout`), redrawing the
  time line, and the whole grid when the day changed (midnight, NTP step).
  If the clock becomes unset/set while open, the next tick redraws it.
- The theme changing or kshell emptying the card closes it, as for the
  other drop-downs.

## Code

New, plain C (host-tested): `programs/wm/wm_calendar.h`, `wm_calendar.c`
- Month math, no `mktime` (no time zone or libc range surprises):
  `int wm_cal_days_in_month(int year, int month)` (Gregorian leap years),
  `int wm_cal_weekday(int year, int month, int day)` (0 = Sunday),
  `void wm_cal_step(int *year, int *month, int delta)` (clamped to the
  1900..2099 range; returns or reports whether it moved, the developer's
  choice).
- The grid: `void wm_cal_grid(int year, int month, int cells[6][7])`, day
  number or 0 for blank.
- Layout and hit test from the menu metrics (font width/height, row
  height): `wm_cal_layout(const wm_menu_metrics *mx, wm_cal_layout_t *out)`
  giving the popup's size and the rectangles of `<`, `>`, the title, the
  grid cells, the date and time lines and Today;
  `int wm_cal_hit(const wm_cal_layout_t *l, int x, int y)` → `WM_CAL_PREV`,
  `WM_CAL_NEXT`, `WM_CAL_TODAY`, `WM_CAL_NONE`.
- The title text: "December 2026" (English month names, as the existing
  `%B` lines; `strftime` on a filled `struct tm` is fine).
- Names and exact signatures are the developer's; the point is that the
  math, layout and hit test are pure and tested, and the card code stays
  thin.

New: `programs/wm/wm_calview.c` (name the developer's): the calendar drop-down
on the card: open at the clock title's drop-down position (right-aligned to
the screen like the current clock drop-down; reuse
`wm_menu_drop_layout`'s rectangle logic or the right-edge clamp), draw it
(`fc_*` commands as in `bar_draw_list`/`wm_switcher.c`), mouse and keys,
the 1 s tick, close. Declarations in `wm.h` in its own section, shaped like
`wm_popupmenu.c`'s (`calview_open/close/owns/exposed/mouse/key/tick/lost`).

Changed:
- `wm_menubar.c`: the clock part keeps its title in the joined bar menu (so
  the bar's layout, hover switching and F10 navigation work unchanged);
  when the open title is the clock's, show the calendar instead of the
  drop-down list, and route the events inside it and the keys to it
  (Left/Right/Home there, not to `wm_menu_key`). Closing the menus closes
  it. `bar_timeout` is ≤ 1000 ms while it is open.
- `wm_barparts.c`: `clock_menu()` still builds the clock part's menu (the
  bar needs a title with a child); its info lines are no longer shown when
  the calendar replaces them. Keep it minimal (one disabled placeholder
  item is fine) and say so in a comment.
- `kernel/Makefile` `test` target: build and run `test_wm_calendar`, like
  `test_wm_parts`.

Expected size: ~400-600 lines with tests. One task.

## Steps

1. `wm_calendar.[ch]` + `programs/wm/test/test_wm_calendar.c`, wired into
   `make test`.
2. `wm_calview.c` and the `wm.h` section; drawing and events.
3. `wm_menubar.c` / `wm_barparts.c` integration (clock title opens the
   calendar; tick; close paths: Esc, F10, press outside, title switch,
   theme change, kshell `lost`).
4. `make test`; flash and run `BOARD_TEST_ARGS="wm" make board-test` (the
   bar must still behave; the clock itself needs a mouse, checked by hand).
5. Docs (DEVELOP's doc exception): `gui.md` Code map lines for
   `wm_calendar.c/h`, `wm_calview.c` and the changed purpose of
   `wm_barparts.c`/`wm_status.c` if it changes; the clock
   paragraph of the window-manager page in `doc/`, if it exists (12.2).
6. Delete this plan in the same commit; the commit message carries
   `Decisions:` and `Open questions:`.

## Tests

Host (`test_wm_calendar.c`):
- `wm_cal_days_in_month`: every month of 2026; February 2024 (29), 2026
  (28), 2000 (29), 1900 (28), 2100 not needed (out of range).
- `wm_cal_weekday`: 2026-12-01 Tuesday (2), 2026-08-01 Saturday (6),
  2015-02-01 Sunday (0), 1900-01-01 Monday (1), 2099-12-31 Thursday (4).
- `wm_cal_grid`: December 2026 (starts in column 2, ends 31 in row 4
  column 4, rows 5-6 blank); February 2015 (exactly 4 rows: rows 4-5
  blank); August 2026 (6 rows: 30 and 31 in row 5); every day 1..n
  appears once, in order.
- `wm_cal_step`: Dec → Jan next year, Jan → Dec previous year, ±1 inside
  a year; clamped at January 1900 and December 2099 (no move).
- `wm_cal_layout`/`wm_cal_hit`: for fonts 0..4 (theme font sizes), the
  popup fits a 320-pixel-wide screen (the smallest the card has; check
  `wm_screen_now`'s possible widths) and holds the 25-character date line;
  a point in `<`, `>`, Today hits them; a grid cell and the edges hit
  NONE; the rectangles don't overlap.

Board: `wm.t` unchanged and passing (no mouse in the battery).

By hand (add to STATUS's "Ask Andre to try by hand" via /wrapup): click the
clock: grid, today marked, date/time line ticking; `<` `>` across a year
end; Today (disabled on the current month); Left/Right/Home/Esc; F10 → Right
to the clock and Esc out; hover from Wi-Fi to the clock and back; press
outside closes; `config set wm.font 4` + `wm reload` with it open (closes,
reopens at the new size); unset clock shows only the message.

## Open (provisional, record in OPEN_QUESTIONS)

- Years limited to 1900..2099.
- Left/Right step months inside the calendar, so keyboard users leave it
  only with Esc (not by moving to the next bar title).
- Clicking a day and the mouse wheel do nothing.
- Weeks start on Sunday with no setting.
