// Check box (task 9.2.4): two states, toggled by the user with the mouse or
// Space (UI_CHANGED); ui_check_set is silent.
#include "ui_internal.h"

#include <errno.h>

static int check_proc(ui_widget *w, int msg, void *arg);

static void box(ui_widget *w, int y, int inner, int mark, bool on)
{
    ui_draw_rect(w, 0, y, 13, 13, inner, true);
    ui_draw_bevel(w, 0, y, 13, 13, true);
    if (!on)
        return;
    // The tick: a short stroke down, a long one up, 3 pixels thick.
    for (int dy = 0; dy < 3; dy++) {
        ui_draw_line(w, 3, y + 5 + dy, 5, y + 7 + dy, mark);
        ui_draw_line(w, 5, y + 7 + dy, 9, y + 3 + dy, mark);
    }
}

static void activate(ui_widget *w)
{
    ui_toggle *t = ui_widget_data(w);
    t->on = !t->on;
    ui_widget_invalidate(w);
    ui_emit(w, UI_CHANGED, NULL);
}

static int check_proc(ui_widget *w, int msg, void *arg)
{
    static const ui_toggle_ops ops = { box, activate };
    return ui__toggle_proc(w, msg, arg, &ops);
}

ui_widget *ui_check_new(ui_widget *parent, int x, int y, int w, int h, const char *text)
{
    return ui__text_widget_new("ui_check_new", parent, check_proc, x, y, w, h, text,
                               sizeof(ui_toggle), UI_FOCUSABLE);
}

static bool is_check(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return false;
    if (w->proc != check_proc) {
        ui__fail(fn, EINVAL, "not a check box");
        return false;
    }
    return true;
}

int ui_check_set(ui_widget *w, bool on)
{
    if (!is_check(w, "ui_check_set"))
        return -1;
    ui_toggle *t = ui_widget_data(w);
    if (t->on != on) {
        t->on = on;
        ui_widget_invalidate(w);
    }
    return 0;
}

bool ui_check_get(ui_widget *w)
{
    return is_check(w, "ui_check_get") && ((ui_toggle *)ui_widget_data(w))->on;
}
