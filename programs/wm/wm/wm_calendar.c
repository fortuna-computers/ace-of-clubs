// The calendar's month math, grid and layout (wm_calendar.h; task 9.4b).
#include "wm_calendar.h"

#include <stddef.h>

static bool leap(int year)
{
    return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

int wm_cal_days_in_month(int year, int month)
{
    static const int days[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (month < 1 || month > 12)
        return 0;
    return month == 2 && leap(year) ? 29 : days[month - 1];
}

int wm_cal_weekday(int year, int month, int day)
{
    // Sakamoto's method (0 = Sunday).
    static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    int y = month < 3 ? year - 1 : year;
    return (y + y / 4 - y / 100 + y / 400 + t[month - 1] + day) % 7;
}

bool wm_cal_step(int *year, int *month, int delta)
{
    int n = *year * 12 + (*month - 1) + delta;
    int y = n / 12, m = n % 12 + 1;
    if (y < WM_CAL_YEAR_MIN || y > WM_CAL_YEAR_MAX)
        return false;
    *year = y;
    *month = m;
    return true;
}

void wm_cal_grid(int year, int month, int cells[6][7])
{
    int first = wm_cal_weekday(year, month, 1);
    int days = wm_cal_days_in_month(year, month);
    for (int i = 0; i < 42; i++) {
        int day = i - first + 1;
        cells[i / 7][i % 7] = day >= 1 && day <= days ? day : 0;
    }
}

void wm_cal_layout(int font_w, int font_h, int row_h, wm_cal_layout_t *out)
{
    int pad = 4;
    int w = WM_CAL_DATE_CHARS * font_w + 2 * pad;
    int cell_w = (w - 2 * pad) / 7;
    int btn_w = 3 * font_w + 2;
    int y = pad;
    *out = (wm_cal_layout_t){ .w = w, .pad = pad, .row_h = row_h, .cell_w = cell_w };
    out->title_y = y + 1;
    out->prev = (wm_cal_rect){ pad, y, btn_w, row_h };
    out->next = (wm_cal_rect){ w - pad - btn_w, y, btn_w, row_h };
    y += row_h + 2;
    out->head_y = y + 1;
    y += row_h;
    out->grid_x = pad + (w - 2 * pad - 7 * cell_w) / 2;
    out->grid_y = y;
    y += 6 * row_h + 3;
    out->sep_y = y;
    y += 4;
    out->date_y = y + 1;
    y += row_h;
    out->time_y = y + 1;
    int today_w = 7 * font_w + 4;
    out->today = (wm_cal_rect){ w - pad - today_w, y, today_w, row_h };
    y += row_h + pad;
    out->h = y;
    (void)font_h;
}

static bool in(const wm_cal_rect *r, int x, int y)
{
    return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
}

wm_cal_hit_t wm_cal_hit(const wm_cal_layout_t *l, int x, int y)
{
    if (in(&l->prev, x, y))
        return WM_CAL_PREV;
    if (in(&l->next, x, y))
        return WM_CAL_NEXT;
    if (in(&l->today, x, y))
        return WM_CAL_TODAY;
    return WM_CAL_NONE;
}
