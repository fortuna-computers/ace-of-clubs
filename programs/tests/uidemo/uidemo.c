// uidemo: the widget library (sdk/ui) for checks by hand with the real
// mouse and keyboard; each widget task adds its widget here. In 9.2.2 and
// 9.2.3, a window with a label, buttons (OK is the default one, Cancel the
// cancel one; they print to stdout), a disabled button and one that
// changes its text at each click. In 9.2.1: "counter" boxes (the custom widget of ui.h's example): click one, or
// focus it with Tab / Shift+Tab and press Space; one is disabled, one sits
// half outside a smaller panel to show clipping. Start it under the WM
// (`wm &`, then `/sys/tests/uidemo &`); the close box ends it.
#include <stdio.h>
#include <ui.h>

#define HID_SPACE 0x2C

typedef struct {
    int clicks;
} counter;

static int counter_proc(ui_widget *w, int msg, void *arg)
{
    counter *c = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_PAINT: {
        char s[16];
        int cw, ch;
        ui_widget_rect(w, NULL, NULL, &cw, &ch);
        snprintf(s, sizeof s, "%d", c->clicks);
        int text = ui_widget_enabled(w) ? UI_COLOR_TEXT : UI_COLOR_TEXT_DISABLED;
        ui_draw_bevel(w, 0, 0, cw, ch, false);
        ui_draw_text(w, 4, (ch - ui_font_height(w)) / 2, s, ui_color(text), -1);
        if (ui_widget_has_focus(w))
            ui_draw_focus(w, 2, 2, cw - 4, ch - 4);
        return 1;
    }
    case UI_MSG_MOUSE_UP:
        if (((ui_mouse *)arg)->inside) {
            c->clicks++;
            ui_widget_invalidate(w);
        }
        return 1;
    case UI_MSG_KEY_DOWN:
        if (((ui_key *)arg)->hid != HID_SPACE)
            return 0;
        c->clicks++;
        ui_widget_invalidate(w);
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

// A sunken panel: its children are clipped to it.
static int panel_proc(ui_widget *w, int msg, void *arg)
{
    if (msg != UI_MSG_PAINT)
        return ui_default_proc(w, msg, arg);
    int pw, ph;
    ui_widget_rect(w, NULL, NULL, &pw, &ph);
    ui_draw_rect(w, 0, 0, pw, ph, ui_color(UI_COLOR_FIELD), true);
    ui_draw_bevel(w, 0, 0, pw, ph, true);
    return 1;
}

static ui_widget *counter_new(ui_widget *parent, int x, int y)
{
    ui_widget *w = ui_widget_new(parent, counter_proc, x, y, 60, 24, sizeof(counter));
    if (w != NULL)
        ui_widget_set_flags(w, UI_FOCUSABLE);
    return w;
}

static void say(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    printf("uidemo: %s clicked\n", (const char *)user);
    fflush(stdout);
}

static void grow(ui_widget *w, int event, void *arg, void *user)
{
    static int n;
    char text[64];
    (void)event;
    (void)arg;
    (void)user;
    n++;
    snprintf(text, sizeof text, "Clicked %d time%s", n, n == 1 ? "" : "s");
    ui_widget_set_text(w, text);
}

static void buttons_window(void)
{
    ui_window *win = ui_window_new("Buttons", 300, 150, 0);
    if (win == NULL)
        return;
    ui_widget *label = ui_label_new(win, 10, 10, 280, 0, "A label of two lines,\ncentered");
    ui_label_set_align(label, UI_ALIGN_CENTER);
    ui_widget *ok = ui_button_new(win, 10, 55, 0, 0, "OK");
    ui_widget *cancel = ui_button_new(win, 90, 55, 0, 0, "Cancel");
    ui_widget *off = ui_button_new(win, 170, 55, 0, 0, "Disabled");
    ui_widget *auto_btn = ui_button_new(win, 10, 100, 0, 0, "Click me");
    ui_on(ok, UI_CLICKED, say, "OK");
    ui_on(cancel, UI_CLICKED, say, "Cancel");
    ui_on(auto_btn, UI_CLICKED, grow, NULL);
    ui_widget_enable(off, false);
    ui_window_set_default(win, ok);
    ui_window_set_cancel(win, cancel);
}

int main(void)
{
    if (ui_init() < 0) {
        perror("uidemo: ui_init");
        return 1;
    }
    ui_window *win = ui_window_new("Widgets", 300, 160, 0);
    if (win == NULL) {
        ui_exit();
        return 1;
    }
    counter_new(win, 10, 10);
    counter_new(win, 80, 10);
    ui_widget *off = counter_new(win, 150, 10);
    ui_widget_enable(off, false);
    ui_widget *panel = ui_widget_new(win, panel_proc, 10, 50, 120, 60, 0);
    counter_new(panel, 80, 20);   // half outside the panel: clipped
    counter_new(panel, 10, 10);
    buttons_window();
    int r = ui_run();
    if (r < 0)
        perror("uidemo");
    ui_exit();
    return r < 0;
}
