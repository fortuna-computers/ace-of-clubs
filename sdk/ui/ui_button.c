// Button (task 9.2.3): a Win95-like push button. The pressed look follows
// the mouse (captured on the press) or the Space key; UI_CLICKED fires on
// release over the button, on Space up, on Enter, or as the window's
// default or cancel widget.
#include "ui_internal.h"
#include "ui_hid.h"

typedef struct {
    ui__press press;
} button;

static void click(ui_widget *w)
{
    ui_emit(w, UI_CLICKED, NULL);
}

static void paint(ui_widget *w, const button *b)
{
    ui_widget *def = ui_window_default(ui__root(w));
    bool is_default = def == w;
    bool enabled = ui_widget_enabled(w);
    bool pressed = enabled && ui__press_looks_pressed(&b->press);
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
    case UI_MSG_KEY_DOWN: {
        ui_key *k = arg;
        if (k->mods == 0 && (k->hid == HID_ENTER || k->hid == HID_KP_ENTER)) {
            click(w);
            return 1;
        }
        break;
    }
    case UI_MSG_DEFAULT_KEY:
        click(w);
        return 1;
    }
    int r = ui__press_msg(w, &b->press, msg, arg, click);
    return r >= 0 ? r : ui_default_proc(w, msg, arg);
}

ui_widget *ui_button_new(ui_widget *parent, int x, int y, int w, int h, const char *text)
{
    return ui__text_widget_new("ui_button_new", parent, button_proc, x, y, w, h, text,
                               sizeof(button), UI_FOCUSABLE);
}
