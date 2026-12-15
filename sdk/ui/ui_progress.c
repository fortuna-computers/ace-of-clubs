// Progress bar (task 9.2.10): horizontal, a range and a value, a solid fill,
// an optional "42%" and an indeterminate (busy) mode. No mouse or keys.
#include "ui_internal.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>

#define BUSY_MS 50      // one step of the busy block
#define BUSY_STEP 4     // pixels per step
#define BUSY_MIN 8      // the block's least width

typedef struct {
    int min, max, value;
    bool text, busy;
    int timer;          // the busy timer's id, -1: none
    int pos, dir;       // the busy block's left edge in the inner area, and +-BUSY_STEP
} progress;

static int fill_width(const progress *p, int inner_w)
{
    int64_t span = (int64_t)p->max - p->min;
    return (int)((int64_t)inner_w * ((int64_t)p->value - p->min) / span);
}

static int busy_width(int inner_w)
{
    int bw = inner_w / 4 > BUSY_MIN ? inner_w / 4 : BUSY_MIN;
    return bw > inner_w ? inner_w : bw;
}

static void paint(ui_widget *w, progress *p)
{
    bool on = ui_widget_enabled(w);
    int ix = 2, iy = 2, iw = w->w - 4, ih = w->h - 4;
    ui_draw_bevel(w, 0, 0, w->w, w->h, true);
    if (iw <= 0 || ih <= 0)
        return;
    int field = ui_color(UI_COLOR_FIELD);
    int bar = ui_color(on ? UI_COLOR_HIGHLIGHT : UI_COLOR_TEXT_DISABLED);
    ui_draw_rect(w, ix, iy, iw, ih, field, true);
    if (p->busy) {
        int bw = busy_width(iw);
        int pos = p->pos > iw - bw ? iw - bw : p->pos;
        ui_draw_rect(w, ix + pos, iy, bw, ih, bar, true);
        return;
    }
    int fill = fill_width(p, iw);
    ui_draw_rect(w, ix, iy, fill, ih, bar, true);
    if (!p->text)
        return;
    char s[8];
    int pct = (int)(((int64_t)p->value - p->min) * 100 / ((int64_t)p->max - p->min));
    snprintf(s, sizeof s, "%d%%", pct);
    int tx = ix + (iw - ui_text_width(w, s)) / 2, ty = iy + (ih - ui_font_height(w)) / 2;
    // The glyphs on the boundary are split at the pixel: two clips.
    ui_draw_clip(w, ix, iy, fill, ih);
    ui_draw_text(w, tx, ty, s, ui_color(UI_COLOR_HIGHLIGHT_TEXT), -1);
    ui_draw_clip(w, ix + fill, iy, iw - fill, ih);
    ui_draw_text(w, tx, ty, s, ui_color(on ? UI_COLOR_FIELD_TEXT : UI_COLOR_TEXT_DISABLED), -1);
}

static void busy_tick(int id, void *user)
{
    (void)id;
    ui_widget *w = user;
    if (w->dying)
        return;   // the destroy cancels the timer
    progress *p = ui_widget_data(w);
    int room = (w->w - 4) - busy_width(w->w - 4);
    if (room < 0)
        room = 0;
    int pos = p->pos + p->dir;
    if (pos >= room) {
        pos = room;
        p->dir = -BUSY_STEP;
    } else if (pos <= 0) {
        pos = 0;
        p->dir = BUSY_STEP;
    }
    p->pos = pos;
    ui_widget_invalidate(w);
}

static void stop_timer(progress *p)
{
    if (p->timer >= 0)
        ui_timer_cancel(p->timer);
    p->timer = -1;
}

static int progress_proc(ui_widget *w, int msg, void *arg)
{
    progress *p = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_CREATE:
        *p = (progress){ .min = 0, .max = 100, .value = 0, .timer = -1, .dir = BUSY_STEP };
        return 1;
    case UI_MSG_DESTROY:
        stop_timer(p);
        return 1;
    case UI_MSG_PAINT:
        paint(w, p);
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

static progress *get(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return NULL;
    if (w->proc != progress_proc) {
        ui__fail(fn, EINVAL, "not a progress bar");
        return NULL;
    }
    return ui_widget_data(w);
}

static int clamp(const progress *p, int v)
{
    return v < p->min ? p->min : v > p->max ? p->max : v;
}

ui_widget *ui_progress_new(ui_widget *parent, int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0) {
        ui__fail("ui_progress_new", EINVAL, "size %dx%d: both are required", w, h);
        return NULL;
    }
    return ui_widget_new(parent, progress_proc, x, y, w, h, sizeof(progress));
}

int ui_progress_set_range(ui_widget *w, int min, int max)
{
    progress *p = get(w, "ui_progress_set_range");
    if (p == NULL)
        return -1;
    if (min >= max)
        return ui__fail("ui_progress_set_range", EINVAL, "range %d..%d: min must be below max",
                        min, max);
    p->min = min;
    p->max = max;
    p->value = clamp(p, p->value);
    ui_widget_invalidate(w);
    return 0;
}

int ui_progress_set(ui_widget *w, int value)
{
    progress *p = get(w, "ui_progress_set");
    if (p == NULL)
        return -1;
    value = clamp(p, value);
    if (value != p->value) {
        p->value = value;
        ui_widget_invalidate(w);
    }
    return 0;
}

int ui_progress_value(ui_widget *w)
{
    progress *p = get(w, "ui_progress_value");
    return p != NULL ? p->value : -1;
}

int ui_progress_set_text(ui_widget *w, bool on)
{
    progress *p = get(w, "ui_progress_set_text");
    if (p == NULL)
        return -1;
    p->text = on;
    ui_widget_invalidate(w);
    return 0;
}

int ui_progress_set_busy(ui_widget *w, bool on)
{
    progress *p = get(w, "ui_progress_set_busy");
    if (p == NULL)
        return -1;
    if (on == p->busy)
        return 0;
    if (on) {
        p->timer = ui_timer(BUSY_MS, true, busy_tick, w);
        if (p->timer < 0)
            return -1;
        p->pos = 0;
        p->dir = BUSY_STEP;
    } else {
        stop_timer(p);
    }
    p->busy = on;
    ui_widget_invalidate(w);
    return 0;
}
