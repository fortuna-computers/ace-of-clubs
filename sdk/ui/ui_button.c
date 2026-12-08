// Button (task 9.2.3): a Win95-like push button. The pressed look follows
// the mouse (captured on the press) or the Space key; UI_CLICKED fires on
// release over the button, on Space up, on Enter, or as the window's
// default or cancel widget.
#include "ui_internal.h"

#define HID_ENTER 0x28
#define HID_SPACE 0x2C
#define HID_KP_ENTER 0x58

typedef struct {
    bool mouse;      // pressed with the mouse, pointer still over the button
    bool captured;   // the left button is held, from this widget's press
    bool space;      // Space is down
} button;

static bool looks_pressed(const button *b)
{
    return b->mouse || b->space;
}

static void set_state(ui_widget *w, bool mouse, bool captured, bool space)
{
    button *b = ui_widget_data(w);
    bool was = looks_pressed(b);
    b->mouse = mouse;
    b->captured = captured;
    b->space = space;
    if (was != looks_pressed(b))
        ui_widget_invalidate(w);
}

static void click(ui_widget *w)
{
    ui_emit(w, UI_CLICKED, NULL);
}

static bool over(ui_widget *w, const ui_mouse *m)
{
    return m->x >= 0 && m->y >= 0 && m->x < w->w && m->y < w->h;
}

static void paint(ui_widget *w, const button *b)
{
    ui_widget *def = ui_window_default(ui__root(w));
    bool is_default = def == w;
    bool enabled = ui_widget_enabled(w);
    bool pressed = enabled && looks_pressed(b);
    ui_draw_rect(w, 0, 0, w->w, w->h, ui_color(UI_COLOR_FACE), true);
    int o = 0;
    if (is_default) {
        ui_draw_rect(w, 0, 0, w->w, w->h, ui_color(UI_COLOR_EDGE), false);
        o = 1;
    }
    ui_draw_bevel(w, o, o, w->w - 2 * o, w->h - 2 * o, pressed);
    int tw, lines = ui__text_extent(w, ui_widget_text(w), &tw);
    int shift = pressed ? 1 : 0;
    int ty = (w->h - lines * ui_font_height(w)) / 2 + shift;
    ui__draw_lines(w, ui_widget_text(w), shift, ty, w->w, UI_ALIGN_CENTER,
                   ui_color(enabled ? UI_COLOR_TEXT : UI_COLOR_TEXT_DISABLED));
    if (ui_widget_has_focus(w))
        ui_draw_focus(w, o + 3, o + 3, w->w - 2 * (o + 3), w->h - 2 * (o + 3));
}

static int button_proc(ui_widget *w, int msg, void *arg)
{
    button *b = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_FIT: {
        ui_size *s = arg;
        int tw, lines = ui__text_extent(w, ui_widget_text(w), &tw);
        s->w = tw + 24 < 64 ? 64 : tw + 24;
        s->h = (lines < 1 ? 1 : lines) * ui_font_height(w) + 8;
        return 1;
    }
    case UI_MSG_PAINT:
        paint(w, b);
        return 1;
    case UI_MSG_MOUSE_DOWN: {
        ui_mouse *m = arg;
        if (m->button != UI_BUTTON_LEFT)
            return 0;
        set_state(w, true, true, b->space);
        return 1;
    }
    case UI_MSG_MOUSE_MOVE:
        if (b->captured)
            set_state(w, over(w, arg), true, b->space);
        return 1;
    case UI_MSG_MOUSE_UP: {
        ui_mouse *m = arg;
        if (m->button != UI_BUTTON_LEFT || !b->captured)
            return 0;
        bool hit = b->mouse && m->inside && over(w, m);
        set_state(w, false, false, b->space);
        if (hit)
            click(w);
        return 1;
    }
    case UI_MSG_KEY_DOWN: {
        ui_key *k = arg;
        if (k->mods != 0)
            return 0;
        if (k->hid == HID_SPACE) {
            set_state(w, b->mouse, b->captured, true);
            return 1;
        }
        if (k->hid == HID_ENTER || k->hid == HID_KP_ENTER) {
            click(w);
            return 1;
        }
        return 0;
    }
    case UI_MSG_KEY_UP:
        if (((ui_key *)arg)->hid != HID_SPACE || !b->space)
            return 0;
        set_state(w, b->mouse, b->captured, false);
        click(w);
        return 1;
    case UI_MSG_DEFAULT_KEY:
        click(w);
        return 1;
    case UI_MSG_FOCUS_OUT:
        // A focus change in the middle of a Space press cancels it.
        set_state(w, b->mouse, b->captured, false);
        return 1;
    case UI_MSG_ENABLE:
        if (!*(bool *)arg)
            set_state(w, false, false, false);
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

ui_widget *ui_button_new(ui_widget *parent, int x, int y, int w, int h, const char *text)
{
    return ui__text_widget_new("ui_button_new", parent, button_proc, x, y, w, h, text,
                               sizeof(button), UI_FOCUSABLE);
}
