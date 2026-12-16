// The calendar drop-down on the card (wm.h; task 9.4b): the month grid under
// the bar's clock, drawn and run by the WM. wm_menubar.c creates its popup
// window (the open clock title's drop-down) and routes events here; the
// rules (month math, layout, hit test) are wm_calendar.c's.
#include "wm.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "wm_calendar.h"

static const char *const month_names[12] = { "January", "February", "March", "April", "May",
                                             "June", "July", "August", "September", "October",
                                             "November", "December" };

static int view_year, view_month;      // the month shown
static int today_key;                  // the day last drawn (y * 10000 + m * 100 + d), 0: unset
static bool clock_set;                 // as last drawn
static wm_cal_layout_t lay;

static void now_tm(struct tm *tm, bool *set)
{
    time_t t = time(NULL);
    localtime_r(&t, tm);
    *set = wm_clock_is_set(t);
}

static int key_of(const struct tm *tm)
{
    return (tm->tm_year + 1900) * 10000 + (tm->tm_mon + 1) * 100 + tm->tm_mday;
}

static void make_layout(const wm_menu_metrics *mx)
{
    wm_cal_layout(mx->font_w, mx->font_h, mx->row_h, &lay);
}

wm_rect calview_open(int title_x, const wm_menu_metrics *mx)
{
    struct tm tm;
    bool set;
    now_tm(&tm, &set);
    view_year = tm.tm_year + 1900;
    view_month = tm.tm_mon + 1;
    if (view_year < WM_CAL_YEAR_MIN)
        view_year = WM_CAL_YEAR_MIN;
    if (view_year > WM_CAL_YEAR_MAX)
        view_year = WM_CAL_YEAR_MAX;
    today_key = set ? key_of(&tm) : 0;
    clock_set = set;
    make_layout(mx);
    int w = lay.w + mx->shadow, h = lay.h + mx->shadow;
    int x = title_x + w > mx->screen_w ? mx->screen_w - w : title_x;
    return (wm_rect){ (int16_t)(x > 0 ? x : 0), (int16_t)mx->bar_h, (uint16_t)w, (uint16_t)h };
}

static void text_at(wm_cmd *c, int x, int y, uint8_t color, const char *s)
{
    WM_CMD(*c, fc_text, (int16_t)x, (int16_t)y, wm_theme_now.font, color, FC_TRANSPARENT, s,
           (uint16_t)strlen(s));
}

// s centered in the span x..x+w.
static void text_centered(wm_cmd *c, int x, int w, int y, uint8_t color, const char *s)
{
    int tw = wm_menu_chars(s) * wm_font_w(wm_theme_now.font);
    text_at(c, x + (w - tw) / 2, y, color, s);
}

static bool at_min(void)
{
    return view_year == WM_CAL_YEAR_MIN && view_month == 1;
}

static bool at_max(void)
{
    return view_year == WM_CAL_YEAR_MAX && view_month == 12;
}

static bool showing_today(const struct tm *tm)
{
    return view_year == tm->tm_year + 1900 && view_month == tm->tm_mon + 1;
}

static void button(wm_cmd *c, const wm_cal_rect *r, const char *label, bool enabled)
{
    const wm_theme *t = &wm_theme_now;
    WM_CMD(*c, fc_rect, (int16_t)r->x, (int16_t)r->y, (uint16_t)r->w, (uint16_t)r->h,
           enabled ? t->edge : t->menu_disabled, false);
    text_centered(c, r->x, r->w, r->y + 1, enabled ? t->menu_text : t->menu_disabled, label);
}

// The time line's text, cleared first (it sits left of the Today button).
static void draw_time(wm_cmd *c, const struct tm *tm)
{
    const wm_theme *t = &wm_theme_now;
    char now[16];
    strftime(now, sizeof now, "%H:%M:%S", tm);
    WM_CMD(*c, fc_rect, (int16_t)lay.pad, (int16_t)(lay.time_y - 1),
           (uint16_t)(lay.today.x - lay.pad), (uint16_t)lay.row_h, t->menu, true);
    text_at(c, lay.pad, lay.time_y, t->menu_text, now);
}

void calview_draw(uint16_t id)
{
    if (id == 0)
        return;
    const wm_theme *t = &wm_theme_now;
    wm_menu_metrics mx = bar_metrics();
    make_layout(&mx);
    struct tm tm;
    bool set;
    now_tm(&tm, &set);
    clock_set = set;
    today_key = set ? key_of(&tm) : 0;
    static wm_cmd c;   // off the stack (8 KB, shared with the kernel's calls)
    WM_CMD(c, fc_set_target, id, FC_PART_CLIENT);
    bar_draw_frame(&c, lay.w, lay.h);
    if (!set) {
        text_centered(&c, 0, lay.w, lay.title_y, t->menu_disabled, "The clock is not set");
        bar_present(&c, id);
        wm_cmd_flush(&c);
        return;
    }
    char title[32];
    snprintf(title, sizeof title, "%s %d", month_names[view_month - 1], view_year);
    button(&c, &lay.prev, "<", !at_min());
    button(&c, &lay.next, ">", !at_max());
    text_centered(&c, lay.prev.x + lay.prev.w, lay.next.x - lay.prev.x - lay.prev.w, lay.title_y,
                  t->menu_text, title);
    static const char *const days[7] = { "Su", "Mo", "Tu", "We", "Th", "Fr", "Sa" };
    for (int col = 0; col < 7; col++)
        text_centered(&c, lay.grid_x + col * lay.cell_w, lay.cell_w, lay.head_y,
                      t->menu_disabled, days[col]);
    int cells[6][7];
    wm_cal_grid(view_year, view_month, cells);
    bool this_month = showing_today(&tm);
    for (int row = 0; row < 6; row++) {
        for (int col = 0; col < 7; col++) {
            int day = cells[row][col];
            if (day == 0)
                continue;
            int x = lay.grid_x + col * lay.cell_w, y = lay.grid_y + row * lay.row_h;
            bool today = this_month && day == tm.tm_mday;
            if (today)
                WM_CMD(c, fc_rect, (int16_t)(x + 1), (int16_t)y, (uint16_t)(lay.cell_w - 2),
                       (uint16_t)lay.row_h, t->highlight, true);
            char d[8];
            snprintf(d, sizeof d, "%d", day);
            text_centered(&c, x, lay.cell_w, y + 1, today ? t->highlight_text : t->menu_text, d);
        }
        if (c.n > sizeof c.b - 400)
            wm_cmd_flush(&c);
    }
    WM_CMD(c, fc_line, (int16_t)lay.pad, (int16_t)lay.sep_y, (int16_t)(lay.w - lay.pad - 1),
           (int16_t)lay.sep_y, t->menu_disabled);
    char date[48];
    strftime(date, sizeof date, "%A, %d %B %Y", &tm);
    text_at(&c, lay.pad, lay.date_y, t->menu_text, date);
    draw_time(&c, &tm);
    button(&c, &lay.today, "Today", !this_month);
    bar_present(&c, id);
    wm_cmd_flush(&c);
}

// Go to the current month.
static bool go_today(void)
{
    struct tm tm;
    bool set;
    now_tm(&tm, &set);
    if (!set || showing_today(&tm))
        return false;
    view_year = tm.tm_year + 1900;
    view_month = tm.tm_mon + 1;
    return true;
}

bool calview_click(int x, int y)
{
    if (!clock_set)
        return false;
    switch (wm_cal_hit(&lay, x, y)) {
    case WM_CAL_PREV:
        return wm_cal_step(&view_year, &view_month, -1);
    case WM_CAL_NEXT:
        return wm_cal_step(&view_year, &view_month, 1);
    case WM_CAL_TODAY:
        return go_today();
    case WM_CAL_NONE:
        break;
    }
    return false;
}

bool calview_key(uint8_t hid)
{
    if (!clock_set)
        return false;
    switch (hid) {
    case WM_HID_LEFT:
        return wm_cal_step(&view_year, &view_month, -1);
    case WM_HID_RIGHT:
        return wm_cal_step(&view_year, &view_month, 1);
    case WM_HID_HOME:
        return go_today();
    }
    return false;
}

void calview_tick(uint16_t id)
{
    if (id == 0)
        return;
    struct tm tm;
    bool set;
    now_tm(&tm, &set);
    // A buffered popup shows only whole frames: the time line alone would
    // swap in a stale back buffer.
    if (set != clock_set || (set && key_of(&tm) != today_key)) {
        calview_draw(id);   // the clock was set or lost, or midnight passed
        return;
    }
    if (!set)
        return;
    static int drawn_sec = -1;
    if (bar_buffered(id)) {
        if (tm.tm_sec != drawn_sec) {
            drawn_sec = tm.tm_sec;
            calview_draw(id);
        }
        return;
    }
    static wm_cmd c;
    WM_CMD(c, fc_set_target, id, FC_PART_CLIENT);
    draw_time(&c, &tm);
    wm_cmd_flush(&c);
}
