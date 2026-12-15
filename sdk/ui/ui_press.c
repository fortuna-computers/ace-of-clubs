// The press state machine of the button, the check box and the radio button
// (16.26d): the pressed look follows the mouse (captured on the press) or the Space
// key; activate runs on release over the widget or on Space up.
#include "ui_internal.h"
#include "ui_hid.h"

static bool looks_pressed(const ui__press *p)
{
    return p->mouse || p->space;
}

bool ui__press_looks_pressed(const ui__press *p)
{
    return looks_pressed(p);
}

static void set_state(ui_widget *w, ui__press *p, bool mouse, bool captured, bool space)
{
    bool was = looks_pressed(p);
    p->mouse = mouse;
    p->captured = captured;
    p->space = space;
    if (was != looks_pressed(p))
        ui_widget_invalidate(w);
}

static bool over(const ui_widget *w, const ui_mouse *m)
{
    return m->x >= 0 && m->y >= 0 && m->x < w->w && m->y < w->h;
}

int ui__press_msg(ui_widget *w, ui__press *p, int msg, void *arg, void (*activate)(ui_widget *))
{
    switch (msg) {
    case UI_MSG_MOUSE_DOWN:
        if (((ui_mouse *)arg)->button != UI_BUTTON_LEFT)
            return 0;
        set_state(w, p, true, true, p->space);
        return 1;
    case UI_MSG_MOUSE_MOVE:
        if (p->captured)
            set_state(w, p, over(w, arg), true, p->space);
        return 1;
    case UI_MSG_MOUSE_UP: {
        ui_mouse *m = arg;
        if (m->button != UI_BUTTON_LEFT || !p->captured)
            return 0;
        bool hit = p->mouse && m->inside && over(w, m);
        set_state(w, p, false, false, p->space);
        if (hit)
            activate(w);
        return 1;
    }
    case UI_MSG_KEY_DOWN: {
        ui_key *k = arg;
        if (k->mods != 0 || k->hid != HID_SPACE)
            return 0;
        set_state(w, p, p->mouse, p->captured, true);
        return 1;
    }
    case UI_MSG_KEY_UP:
        if (((ui_key *)arg)->hid != HID_SPACE || !p->space)
            return 0;
        set_state(w, p, p->mouse, p->captured, false);
        activate(w);
        return 1;
    case UI_MSG_FOCUS_OUT:
        // A focus change in the middle of a Space press cancels it.
        set_state(w, p, p->mouse, p->captured, false);
        return 1;
    case UI_MSG_ENABLE:
        if (!*(bool *)arg)
            set_state(w, p, false, false, false);
        return 1;
    }
    return -1;
}
