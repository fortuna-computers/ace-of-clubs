// What the check box and the radio button share (task 9.2.4): the size,
// the look around the box (text, focus), and the press logic. The pressed
// look follows the mouse (captured on the press) or the Space key; the
// widget's `activate` runs on release over it or on Space up.
#include "ui_internal.h"

#define BOX 13         // the box's side
#define TEXT_X 18      // where the text starts

static void paint(ui_widget *w, const ui_toggle *t, const ui_toggle_ops *ops)
{
    bool enabled = ui_widget_enabled(w);
    int inner = ui_color(enabled && ui__press_looks_pressed(&t->press) ? UI_COLOR_FACE : UI_COLOR_FIELD);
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
    case UI_MSG_FOCUS_OUT:
        // Transparent: the focus ring is dots on the parent's paint, and
        // only the parent can take them off (16.32).
        ui__invalidate_behind(w);
        break;
    }
    int r = ui__press_msg(w, &t->press, msg, arg, ops->activate);
    return r >= 0 ? r : ui_default_proc(w, msg, arg);
}
