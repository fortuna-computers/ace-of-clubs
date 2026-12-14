// Host unit tests for the calendar's rules (wm_calendar.c, task 9.4b).
// Run with `make test` in kernel/.
#include <assert.h>
#include <stdio.h>

#include "wm_calendar.h"

static void test_days(void)
{
    static const int d2026[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    for (int m = 1; m <= 12; m++)
        assert(wm_cal_days_in_month(2026, m) == d2026[m - 1]);
    assert(wm_cal_days_in_month(2024, 2) == 29);
    assert(wm_cal_days_in_month(2026, 2) == 28);
    assert(wm_cal_days_in_month(2000, 2) == 29);
    assert(wm_cal_days_in_month(1900, 2) == 28);
    assert(wm_cal_days_in_month(2026, 0) == 0);
    assert(wm_cal_days_in_month(2026, 13) == 0);
}

static void test_weekday(void)
{
    assert(wm_cal_weekday(2026, 12, 1) == 2);
    assert(wm_cal_weekday(2026, 8, 1) == 6);
    assert(wm_cal_weekday(2015, 2, 1) == 0);
    assert(wm_cal_weekday(1900, 1, 1) == 1);
    assert(wm_cal_weekday(2099, 12, 31) == 4);
    assert(wm_cal_weekday(2026, 12, 8) == 2);   // Tuesday
}

static void test_grid(void)
{
    int c[6][7];
    wm_cal_grid(2026, 12, c);
    assert(c[0][1] == 0 && c[0][2] == 1 && c[4][4] == 31 && c[4][5] == 0);
    for (int col = 0; col < 7; col++)
        assert(c[5][col] == 0);
    wm_cal_grid(2015, 2, c);   // 4 rows exactly
    assert(c[0][0] == 1 && c[3][6] == 28);
    for (int r = 4; r < 6; r++)
        for (int col = 0; col < 7; col++)
            assert(c[r][col] == 0);
    wm_cal_grid(2026, 8, c);   // 6 rows
    assert(c[5][0] == 30 && c[5][1] == 31);
    for (int y = 1900; y <= 2099; y += 37) {
        for (int m = 1; m <= 12; m++) {
            wm_cal_grid(y, m, c);
            int next = 1;
            for (int i = 0; i < 42; i++) {
                int v = c[i / 7][i % 7];
                if (v != 0)
                    assert(v == next++);
            }
            assert(next == wm_cal_days_in_month(y, m) + 1);
        }
    }
}

static void test_step(void)
{
    int y = 2026, m = 12;
    assert(wm_cal_step(&y, &m, 1) && y == 2027 && m == 1);
    assert(wm_cal_step(&y, &m, -1) && y == 2026 && m == 12);
    assert(wm_cal_step(&y, &m, -1) && y == 2026 && m == 11);
    y = 1900; m = 1;
    assert(!wm_cal_step(&y, &m, -1) && y == 1900 && m == 1);
    assert(wm_cal_step(&y, &m, 1) && m == 2);
    y = 2099; m = 12;
    assert(!wm_cal_step(&y, &m, 1) && y == 2099 && m == 12);
    assert(wm_cal_step(&y, &m, -1) && m == 11);
}

static bool overlap(wm_cal_rect a, wm_cal_rect b)
{
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

static void test_layout(void)
{
    static const int fonts[5][2] = { { 7, 14 }, { 8, 15 }, { 8, 16 }, { 8, 16 }, { 6, 9 } };
    for (int f = 0; f < 5; f++) {
        wm_cal_layout_t l;
        wm_cal_layout(fonts[f][0], fonts[f][1], fonts[f][1] + 2, &l);
        assert(l.w + 2 <= 320);
        assert(l.w >= WM_CAL_DATE_CHARS * fonts[f][0]);
        assert(!overlap(l.prev, l.next) && !overlap(l.prev, l.today) && !overlap(l.next, l.today));
        assert(l.today.y + l.today.h <= l.h && l.next.x + l.next.w <= l.w);
        assert(wm_cal_hit(&l, l.prev.x + 1, l.prev.y + 1) == WM_CAL_PREV);
        assert(wm_cal_hit(&l, l.next.x + 1, l.next.y + 1) == WM_CAL_NEXT);
        assert(wm_cal_hit(&l, l.today.x + 1, l.today.y + 1) == WM_CAL_TODAY);
        assert(wm_cal_hit(&l, l.grid_x + 2, l.grid_y + 2) == WM_CAL_NONE);
        assert(wm_cal_hit(&l, 0, 0) == WM_CAL_NONE);
        assert(wm_cal_hit(&l, l.w - 1, l.h - 1) == WM_CAL_NONE);
        assert(wm_cal_hit(&l, -1, -1) == WM_CAL_NONE);
        assert(l.grid_y + 6 * l.row_h < l.sep_y && l.sep_y < l.date_y && l.date_y < l.time_y);
    }
}

int main(void)
{
    test_days();
    test_weekday();
    test_grid();
    test_step();
    test_layout();
    puts("test_wm_calendar: ok");
    return 0;
}
