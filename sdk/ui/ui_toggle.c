// What the check box and the radio button share (task 9.2.4): the size,
// the look around the box (text, focus), and the press logic. The pressed
// look follows the mouse (captured on the press) or the Space key; the
// widget's `activate` runs on release over it or on Space up.
#include "ui_internal.h"

#define HID_SPACE 0x2C
#define BOX 13         // the box's side
#define TEXT_X 18      // where the text starts

static bool looks_pressed(const ui_toggle *t)
{
    return t->mouse || t->space;
}

static void set_state(ui_widget *w, bool mouse, bool captured, bool space)
{
    ui_toggle *t = ui_widget_data(w);
    bool was = looks_pressed(t);
    t->mouse = mouse;
    t->captured = captured;
    t->space = space;
    if (was != looks_pressed(t))
        ui_widget_invalidate(w);
}

static bool over(ui_widget *w, const ui_mouse *m)
{
    return m->x >= 0 && m->y >= 0 && m->x < w->w && m->y < w->h;
}

static void paint(ui_widget *w, const ui_toggle *t, const ui_toggle_ops *ops)
{
    bool enabled = ui_widget_enabled(w);
    int inner = ui_color(enabled && looks_pressed(t) ? UI_COLOR_FACE : UI_COLOR_FIELD);
    int mark = ui_color(enabled ? UI_COLOR_FIELD_TEXT : UI_COLOR_TEXT_DISABLED);
    ops->box(w, (w->h - BOX) / 2, inner, mark, t->on);
    const char *text = ui_widget_text(w);
    if (text[0] == '\0')
        return;
    int fh = ui_font_height(w), ty = (w->h - fh) / 2;
    ui_draw_text(w, TEXT_X, ty, text,
                 ui_color(enabled ? UI_COLOR_TEXT : UI_COLOR_TEXT_DISABLED), -1);
    if (ui_widget_has_focus(w))
        ui_draw_focus(w, TEXT_X - 1, ty - 1, ui_text_width(w, text) + 2, fh + 2);
}

int ui__toggle_proc(ui_widget *w, int msg, void *arg, const ui_toggle_ops *ops)
{
    ui_toggle *t = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_FIT: {
        ui_size *s = arg;
        int fh = ui_font_height(w);
        s->w = TEXT_X + ui_text_width(w, ui_widget_text(w)) + 2;
        s->h = (fh > BOX ? fh : BOX) + 4;
        return 1;
    }
    case UI_MSG_PAINT:
        paint(w, t, ops);
        return 1;
    case UI_MSG_MOUSE_DOWN:
        if (((ui_mouse *)arg)->button != UI_BUTTON_LEFT)
            return 0;
        set_state(w, true, true, t->space);
        return 1;
    case UI_MSG_MOUSE_MOVE:
        if (t->captured)
            set_state(w, over(w, arg), true, t->space);
        return 1;
    case UI_MSG_MOUSE_UP: {
        ui_mouse *m = arg;
        if (m->button != UI_BUTTON_LEFT || !t->captured)
            return 0;
        bool hit = t->mouse && m->inside && over(w, m);
        set_state(w, false, false, t->space);
        if (hit)
            ops->activate(w);
        return 1;
    }
    case UI_MSG_KEY_DOWN: {
        ui_key *k = arg;
        if (k->mods != 0 || k->hid != HID_SPACE)
            return 0;
        set_state(w, t->mouse, t->captured, true);
        return 1;
    }
    case UI_MSG_KEY_UP:
        if (((ui_key *)arg)->hid != HID_SPACE || !t->space)
            return 0;
        set_state(w, t->mouse, t->captured, false);
        ops->activate(w);
        return 1;
    case UI_MSG_FOCUS_OUT:
        // A focus change in the middle of a Space press cancels it.
        set_state(w, t->mouse, t->captured, false);
        return 1;
    case UI_MSG_ENABLE:
        if (!*(bool *)arg)
            set_state(w, false, false, false);
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}
