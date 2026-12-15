// Slider (task 11.9a): a horizontal track and a thumb, set by the mouse (click,
// drag, wheel) or the keys. The user's changes emit UI_CHANGED; the program's
// calls (ui_slider_set...) are silent.
#include "ui_internal.h"

#include <errno.h>
#include <stdint.h>

#define HID_PGUP 0x4B
#define HID_HOME 0x4A
#define HID_END 0x4D
#define HID_PGDN 0x4E
#define HID_RIGHT 0x4F
#define HID_LEFT 0x50

#define THUMB_W 10
#define TRACK_H 4

typedef struct {
    int min, max, value, step;
    bool dragging;
} slider;

static int slider_proc(ui_widget *w, int msg, void *arg);

// ---- Value <-> position ----------------------------------------------------------

// The room the thumb's left edge moves in.
static int travel(const ui_widget *w)
{
    return w->w - THUMB_W > 0 ? w->w - THUMB_W : 0;
}

static int thumb_left(const ui_widget *w, const slider *s)
{
    int64_t span = (int64_t)s->max - s->min;
    return (int)((int64_t)travel(w) * ((int64_t)s->value - s->min) / span);
}

static int clamp(const slider *s, int v)
{
    return v < s->min ? s->min : v > s->max ? s->max : v;
}

// The value for a pointer at x: the thumb's center follows it, rounded to the
// nearest step from the minimum.
static int value_at(const ui_widget *w, const slider *s, int x)
{
    int room = travel(w);
    if (room == 0)
        return s->min;
    int64_t p = x - THUMB_W / 2;
    p = p < 0 ? 0 : p > room ? room : p;
    int64_t span = (int64_t)s->max - s->min;
    int64_t raw = (p * span + room / 2) / room;
    int64_t steps = (raw + s->step / 2) / s->step;
    int64_t v = s->min + steps * s->step;
    return v > s->max ? s->max : (int)v;
}

// The user moved the value: repaint and tell the program.
static void user_set(ui_widget *w, int v)
{
    slider *s = ui_widget_data(w);
    v = clamp(s, v);
    if (v == s->value)
        return;
    s->value = v;
    ui_widget_invalidate(w);
    ui_emit(w, UI_CHANGED, NULL);
}

// ---- Painting ---------------------------------------------------------------------

static void paint(ui_widget *w, const slider *s)
{
    bool on = ui_widget_enabled(w);
    ui_draw_rect(w, 0, 0, w->w, w->h, ui_color(UI_COLOR_FACE), true);
    int tx = THUMB_W / 2, ty = (w->h - TRACK_H) / 2;
    if (w->w > THUMB_W) {
        ui_draw_rect(w, tx, ty, w->w - THUMB_W, TRACK_H,
                     ui_color(on ? UI_COLOR_FIELD : UI_COLOR_FACE), true);
        ui_draw_bevel(w, tx, ty, w->w - THUMB_W, TRACK_H, true);
    }
    int x = thumb_left(w, s), h = w->h - 2;
    ui_draw_rect(w, x, 1, THUMB_W, h, ui_color(UI_COLOR_FACE), true);
    ui_draw_bevel(w, x, 1, THUMB_W, h, false);
    // The grip: a line across the middle of the thumb.
    ui_draw_line(w, x + 3, 1 + h / 2, x + THUMB_W - 4, 1 + h / 2,
                 ui_color(on ? UI_COLOR_TEXT : UI_COLOR_TEXT_DISABLED));
    if (on && ui_widget_has_focus(w))
        ui_draw_focus(w, 0, 0, w->w, w->h);
}

// ---- Input --------------------------------------------------------------------------

static int key_down(ui_widget *w, slider *s, const ui_key *k)
{
    if (k->mods & (UI_MOD_CTRL | UI_MOD_ALT))
        return 0;   // shortcuts are not ours
    int page = (s->max - s->min) / 10;
    if (page < s->step)
        page = s->step;
    switch (k->hid) {
    case HID_LEFT:  user_set(w, s->value - s->step); return 1;
    case HID_RIGHT: user_set(w, s->value + s->step); return 1;
    case HID_PGDN:  user_set(w, s->value - page); return 1;
    case HID_PGUP:  user_set(w, s->value + page); return 1;
    case HID_HOME:  user_set(w, s->min); return 1;
    case HID_END:   user_set(w, s->max); return 1;
    }
    return 0;
}

static int slider_proc(ui_widget *w, int msg, void *arg)
{
    slider *s = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_CREATE:
        *s = (slider){ .min = 0, .max = 100, .value = 0, .step = 1 };
        return 1;
    case UI_MSG_PAINT:
        paint(w, s);
        return 1;
    case UI_MSG_FOCUS_IN:
    case UI_MSG_FOCUS_OUT:
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_ENABLE:
        if (!*(bool *)arg)
            s->dragging = false;
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_MOUSE_DOWN:
        if (((ui_mouse *)arg)->button != UI_BUTTON_LEFT || !ui_widget_enabled(w))
            return 0;
        ui_widget_focus(w);
        s->dragging = true;
        user_set(w, value_at(w, s, ((ui_mouse *)arg)->x));
        return 1;
    case UI_MSG_MOUSE_MOVE:
        if (s->dragging && ui_widget_enabled(w))
            user_set(w, value_at(w, s, ((ui_mouse *)arg)->x));
        return 1;
    case UI_MSG_MOUSE_UP:
        if (((ui_mouse *)arg)->button != UI_BUTTON_LEFT)
            return 0;
        s->dragging = false;
        return 1;
    case UI_MSG_WHEEL:
        if (ui_widget_enabled(w))
            user_set(w, s->value + ((ui_mouse *)arg)->wheel * s->step);
        return 1;
    case UI_MSG_KEY_DOWN:
        if (ui_widget_enabled(w) && key_down(w, s, arg))
            return 1;
        break;
    }
    return ui_default_proc(w, msg, arg);
}

// ---- The program's calls ------------------------------------------------------------

static slider *get(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return NULL;
    if (w->proc != slider_proc) {
        ui__fail(fn, EINVAL, "not a slider");
        return NULL;
    }
    return ui_widget_data(w);
}

ui_widget *ui_slider_new(ui_widget *parent, int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0) {
        ui__fail("ui_slider_new", EINVAL, "size %dx%d: both are required", w, h);
        return NULL;
    }
    ui_widget *n = ui_widget_new(parent, slider_proc, x, y, w, h, sizeof(slider));
    if (n != NULL)
        ui_widget_set_flags(n, UI_FOCUSABLE);
    return n;
}

int ui_slider_set_range(ui_widget *w, int min, int max)
{
    slider *s = get(w, "ui_slider_set_range");
    if (s == NULL)
        return -1;
    if (min >= max)
        return ui__fail("ui_slider_set_range", EINVAL, "range %d..%d: min must be below max",
                        min, max);
    s->min = min;
    s->max = max;
    s->value = clamp(s, s->value);
    ui_widget_invalidate(w);
    return 0;
}

int ui_slider_set(ui_widget *w, int value)
{
    slider *s = get(w, "ui_slider_set");
    if (s == NULL)
        return -1;
    value = clamp(s, value);
    if (value != s->value) {
        s->value = value;
        ui_widget_invalidate(w);
    }
    return 0;
}

int ui_slider_value(ui_widget *w)
{
    slider *s = get(w, "ui_slider_value");
    return s != NULL ? s->value : -1;
}

int ui_slider_set_step(ui_widget *w, int step)
{
    slider *s = get(w, "ui_slider_set_step");
    if (s == NULL)
        return -1;
    if (step < 1)
        return ui__fail("ui_slider_set_step", EINVAL, "step %d", step);
    s->step = step;
    return 0;
}
