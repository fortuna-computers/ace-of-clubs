// The calendar drop-down's rules (task 9.4b): month math, the month grid,
// and the layout and hit test of the popup the clock opens. Plain C,
// host-tested (test/test_wm_calendar.c); wm_calview.c puts it on the card.
// No mktime: no time zone or libc range surprises (Gregorian, 1900-2099).
#pragma once

#include <stdbool.h>

#define WM_CAL_YEAR_MIN 1900       // provisional (OPEN_QUESTIONS)
#define WM_CAL_YEAR_MAX 2099
#define WM_CAL_DATE_CHARS 28       // "Wednesday, 30 September 2026", the longest date line

// 1-12 -> days; month outside 1-12: 0.
int wm_cal_days_in_month(int year, int month);
// 0 = Sunday .. 6 = Saturday.
int wm_cal_weekday(int year, int month, int day);
// Move *year/*month by delta months (-1 or +1, or more) inside the years
// shown. false (nothing moved) when it would leave them.
bool wm_cal_step(int *year, int *month, int delta);
// The month as 6 week rows of 7 (Sunday first): the day number, 0 for a
// blank cell.
void wm_cal_grid(int year, int month, int cells[6][7]);

typedef struct {
    int x, y, w, h;
} wm_cal_rect;

typedef struct {
    int w, h;                      // the popup without its shadow
    wm_cal_rect prev, next, today; // the buttons
    int title_y;                   // the "December 2026" line (centered in w)
    int head_y;                    // the weekday names' row
    int grid_x, grid_y, cell_w;    // cell (row, col) is at grid_x + col * cell_w, grid_y + row * row_h
    int row_h;
    int sep_y;                     // the line above the date
    int date_y, time_y;
    int pad;
} wm_cal_layout_t;

// From the font's cell and the row height (the menus' metrics). The popup
// is wide enough for the longest date line.
void wm_cal_layout(int font_w, int font_h, int row_h, wm_cal_layout_t *out);

typedef enum { WM_CAL_NONE, WM_CAL_PREV, WM_CAL_NEXT, WM_CAL_TODAY } wm_cal_hit_t;

// What is at (x, y), in the popup's own coordinates.
wm_cal_hit_t wm_cal_hit(const wm_cal_layout_t *l, int x, int y);
