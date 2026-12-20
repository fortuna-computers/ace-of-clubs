#include "weather_chart.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "weather_chart_geom.h"
#include "weather_fmt.h"
#include "weather_icons.h"

// Palette indices (the card's 16 colors, doc/developer/formats.md).
#define C_FEELS 8       // red
#define C_RAIN 3        // blue
#define C_PROB 5        // azure
#define C_SNOW 15       // white
#define C_WIND 4        // green
#define MAX_MARKS 16

typedef struct {
    wx_hour *h;
    int n;
    int utc_offset;
    wx_units units;
} chart;

static const char *const DAYS[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };

// A line between two points, only when both values exist (NaN leaves a gap). dotted: every
// third pixel along x.
static void seg(ui_widget *w, int x1, int y1, int x2, int y2, int color, bool dotted, bool thick)
{
    if (!dotted) {
        ui_draw_line(w, x1, y1, x2, y2, color);
        if (thick)
            ui_draw_line(w, x1, y1 + 1, x2, y2 + 1, color);
        return;
    }
    int dx = x2 - x1;
    for (int x = x1; x <= x2; x += 3) {
        int y = dx == 0 ? y1 : y1 + (y2 - y1) * (x - x1) / dx;
        ui_draw_rect(w, x, y, 1, 1, color, true);
    }
}

typedef double (*getter)(const wx_hour *);
static double get_feels(const wx_hour *h) { return h->feels; }
static double get_wind(const wx_hour *h) { return h->wind; }
static double get_gusts(const wx_hour *h) { return h->gusts; }
static double get_prob(const wx_hour *h) { return h->rain_prob; }

static void draw_series(ui_widget *w, const chart *c, getter get, double lo, double hi, int x0, int x1,
                        int yt, int yb, int color, bool dotted, bool thick)
{
    for (int i = 0; i + 1 < c->n; i++) {
        double a = get(&c->h[i]), b = get(&c->h[i + 1]);
        if (isnan(a) || isnan(b))
            continue;
        seg(w, wxg_x(i, c->n, x0, x1), wxg_y(a, lo, hi, yt, yb), wxg_x(i + 1, c->n, x0, x1), wxg_y(b, lo, hi, yt, yb),
            color, dotted, thick);
    }
}

// The label of the extreme value of a series, centered over (above: or under) its point.
static void label_extreme(ui_widget *w, const chart *c, getter get, bool want_max, double lo, double hi,
                          int x0, int x1, int yt, int yb, int width, const char *unit)
{
    int best = -1;
    for (int i = 0; i < c->n; i++) {
        double v = get(&c->h[i]);
        if (isnan(v))
            continue;
        if (best < 0 || (want_max ? v > get(&c->h[best]) : v < get(&c->h[best])))
            best = i;
    }
    if (best < 0)
        return;
    char s[24];
    double v = get(&c->h[best]);
    if (unit[0] == '\xc2')
        wx_fmt_temp(s, sizeof s, v);
    else
        snprintf(s, sizeof s, "%.0f%s", v, unit);
    int fh = ui_font_height(w), tw = ui_text_width(w, s);
    int x = wxg_x(best, c->n, x0, x1) - tw / 2;
    int y = wxg_y(v, lo, hi, yt, yb) + (want_max ? -fh - 1 : 2);
    if (x < x0)
        x = x0;
    if (x + tw > x1)
        x = x1 - tw;
    if (y < yt - 1)
        y = yt - 1;
    if (y + fh > yb + 1)
        y = yb + 1 - fh;
    (void)width;
    ui_draw_text(w, x, y, s, ui_color(UI_COLOR_TEXT), -1);
}

static void dotted_v(ui_widget *w, int x, int y0, int y1, int color)
{
    for (int y = y0; y < y1; y += 3)
        ui_draw_rect(w, x, y, 1, 1, color, true);
}

static void paint(ui_widget *w, const chart *c)
{
    int width, height;
    ui_widget_rect(w, NULL, NULL, &width, &height);
    ui_draw_rect(w, 0, 0, width, height, ui_color(UI_COLOR_FIELD), true);
    ui_draw_bevel(w, 0, 0, width, height, true);
    if (c->n < 2) {
        ui_draw_text(w, 8, 6, "No hourly data", ui_color(UI_COLOR_TEXT_DISABLED), -1);
        return;
    }
    int fh = ui_font_height(w);
    int x0 = 6, x1 = width - 7;
    int axis_h = fh + 3;                                 // hour labels at the bottom
    int icon_h = height >= 150 && wx_icon(WX_CLEAR, true, 16) >= 0 ? 17 : 0;   // the icon row above the bands
    int avail = height - 4 - axis_h - icon_h;
    int gap = 3;
    int h_feels = (avail - 2 * gap) / 2;
    int h_rain = (avail - 2 * gap) / 4;
    int h_wind = avail - 2 * gap - h_feels - h_rain;
    int top = 2 + icon_h;
    int f_t = top + fh + 1, f_b = top + h_feels - fh - 1;    // room for the labels inside the band
    int r_t = top + h_feels + gap, r_b = r_t + h_rain - 1;
    int w_t = r_b + 1 + gap + fh + 1, w_b = w_t + h_wind - fh - 2;
    int plot_top = top, plot_bottom = w_b + 1;
    if (f_b <= f_t || r_b <= r_t || w_b <= w_t)
        return;                                          // too small to draw

    // Axis: faint lines at the 6-hour marks, a solid one at midnight with the weekday.
    wxg_mark marks[MAX_MARKS];
    int nm = wxg_marks(c->h, c->n, c->utc_offset, marks, MAX_MARKS);
    int dim = ui_color(UI_COLOR_EDGE);
    for (int k = 0; k < nm; k++) {
        int x = wxg_x(marks[k].i, c->n, x0, x1);
        if (marks[k].midnight)
            ui_draw_line(w, x, plot_top, x, plot_bottom, dim);
        else
            dotted_v(w, x, plot_top, plot_bottom, dim);
        char s[8];
        snprintf(s, sizeof s, "%02d", marks[k].hour);
        int tw = ui_text_width(w, s);
        ui_draw_text(w, x - tw / 2 < x0 ? x0 : x - tw / 2, height - axis_h + 1, s, ui_color(UI_COLOR_TEXT), -1);
        int slot = icon_h > 0 ? wx_icon(wx_code_kind(c->h[marks[k].i].code), c->h[marks[k].i].day, 16) : -1;
        if (slot >= 0) {
            int ix = x - 8 < 0 ? 0 : x + 8 > width ? width - 16 : x - 8;
            ui_draw_image(w, ix, 2, slot);
        }
        if (marks[k].midnight) {
            struct tm tm;
            wx_local(c->h[marks[k].i].t, c->utc_offset, &tm);
            ui_draw_text(w, x + 2, plot_top, DAYS[tm.tm_wday], ui_color(UI_COLOR_TEXT), -1);
        }
    }
    ui_draw_text(w, x0, plot_top, "now", ui_color(UI_COLOR_TEXT_DISABLED), -1);
    ui_draw_line(w, x0, plot_top, x0, plot_bottom, dim);

    // Feels-like.
    wxg_scale fs = wxg_scale_feels(c->h, c->n);
    if (fs.lo < 0 && fs.hi > 0) {
        int y0 = wxg_y(0, fs.lo, fs.hi, f_t, f_b);
        ui_draw_line(w, x0, y0, x1, y0, dim);
    }
    draw_series(w, c, get_feels, fs.lo, fs.hi, x0, x1, f_t, f_b, C_FEELS, false, true);
    label_extreme(w, c, get_feels, true, fs.lo, fs.hi, x0, x1, f_t, f_b, width, "\xc2\xb0");
    label_extreme(w, c, get_feels, false, fs.lo, fs.hi, x0, x1, f_t, f_b, width, "\xc2\xb0");

    // Rain and snow: bars, with the probability over them.
    double rt = wxg_rain_top(c->h, c->n, c->units);
    int bw = (x1 - x0) / c->n - 1;
    if (bw < 1)
        bw = 1;
    ui_draw_line(w, x0, r_b + 1, x1, r_b + 1, dim);
    for (int i = 0; i < c->n; i++) {
        double rain = isnan(c->h[i].rain) ? 0 : c->h[i].rain;
        double snow = isnan(c->h[i].snow) ? 0 : c->h[i].snow;
        int x = wxg_x(i, c->n, x0, x1) - bw / 2;
        int yr = wxg_y(rain, 0, rt, r_t, r_b + 1);
        if (rain > 0 && yr < r_b + 1)
            ui_draw_rect(w, x, yr, bw, r_b + 1 - yr, C_RAIN, true);
        int ys = wxg_y(rain + snow, 0, rt, r_t, r_b + 1);
        if (snow > 0 && ys < yr) {
            ui_draw_rect(w, x, ys, bw, yr - ys, C_SNOW, true);
            ui_draw_rect(w, x, ys, bw, yr - ys, C_PROB, false);
        }
    }
    draw_series(w, c, get_prob, 0, 100, x0, x1, r_t, r_b, C_PROB, false, false);
    {
        char s[24];
        snprintf(s, sizeof s, c->units == WX_IMPERIAL ? "%.1f in" : "%.0f mm", rt);
        ui_draw_text(w, x1 - ui_text_width(w, s), r_t - 1, s, ui_color(UI_COLOR_TEXT_DISABLED), -1);
    }

    // Wind.
    double wt = wxg_wind_top(c->h, c->n, c->units);
    ui_draw_line(w, x0, w_b + 1, x1, w_b + 1, dim);
    draw_series(w, c, get_gusts, 0, wt, x0, x1, w_t, w_b, C_WIND, true, false);
    draw_series(w, c, get_wind, 0, wt, x0, x1, w_t, w_b, C_WIND, false, false);
    label_extreme(w, c, get_gusts, true, 0, wt, x0, x1, w_t, w_b, width,
                  c->units == WX_IMPERIAL ? " mph" : " km/h");
}

static int chart_proc(ui_widget *w, int msg, void *arg)
{
    chart *c = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_PAINT:
        paint(w, c);
        return 1;
    case UI_MSG_DESTROY:
        free(c->h);
        c->h = NULL;
        break;
    }
    return ui_default_proc(w, msg, arg);
}

ui_widget *wx_chart_new(ui_widget *parent, int x, int y, int w, int h)
{
    return ui_widget_new(parent, chart_proc, x, y, w, h, sizeof(chart));
}

void wx_chart_set(ui_widget *w, const wx_hour *h, int n, int utc_offset, wx_units u)
{
    chart *c = ui_widget_data(w);
    free(c->h);
    c->h = NULL;
    c->n = 0;
    if (n > 0 && h != NULL) {
        c->h = malloc((size_t)n * sizeof *h);
        if (c->h == NULL) {
            fprintf(stderr, "weather: chart: out of memory\n");
        } else {
            memcpy(c->h, h, (size_t)n * sizeof *h);
            c->n = n;
        }
    }
    c->utc_offset = utc_offset;
    c->units = u;
    ui_widget_invalidate(w);
}
