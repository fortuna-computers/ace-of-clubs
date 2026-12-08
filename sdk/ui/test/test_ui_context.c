// Host tests for context menus (sdk/ui, task 9.2.9): ui_popup_menu and the
// WM's answers, UI_MSG_CONTEXT from a right press and from the keyboard,
// its bubbling, and the list box's right press. Against the fake window
// manager. Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_internal.h"

#define HID_F10 0x43
#define HID_MENU 0x65

// What the probes and callbacks saw, as "name:what x,y k;" entries.
static char seen[512];

static void note(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void note(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    size_t n = strlen(seen);
    vsnprintf(seen + n, sizeof seen - n, fmt, ap);
    va_end(ap);
}

static void seen_is(const char *want)
{
    if (strcmp(seen, want) != 0) {
        fprintf(stderr, "seen \"%s\", want \"%s\"\n", seen, want);
        assert(false);
    }
    seen[0] = '\0';
}

// A probe widget: notes MOUSE_DOWN and CONTEXT, focusable, handles nothing
// else (CONTEXT goes on to ui_default_proc).
static int probe_proc(ui_widget *w, int msg, void *arg)
{
    const char *name = ui_widget_text(w);
    if (msg == UI_MSG_MOUSE_DOWN) {
        ui_mouse *m = arg;
        note("%s:down%d %d,%d;", name, m->button, m->x, m->y);
        return 1;
    }
    if (msg == UI_MSG_CONTEXT) {
        ui_context *c = arg;
        note("%s:ctx %d,%d%s;", name, c->x, c->y, c->keyboard ? " k" : "");
    }
    return ui_default_proc(w, msg, arg);
}

static ui_widget *probe(ui_widget *parent, const char *name, int x, int y, int w, int h)
{
    ui_widget *p = ui_widget_new(parent, probe_proc, x, y, w, h, 0);
    assert(p != NULL && ui_widget_set_text(p, name) == 0);
    assert(ui_widget_set_flags(p, UI_FOCUSABLE) == 0);
    return p;
}

static void on_event(ui_widget *w, int event, void *arg, void *user)
{
    (void)user;
    const char *name = ui_widget_text(w);
    if (event == UI_MENU)
        note("%s:MENU %d;", name, *(int *)arg);
    else if (event == UI_MENU_CLOSED)
        note("%s:CLOSED;", name);
    else if (event == UI_CONTEXT) {
        ui_context *c = arg;
        note("%s:CONTEXT %d,%d%s;", name, c->x, c->y, c->keyboard ? " k" : "");
    } else if (event == UI_CHANGED)
        note("%s:CHANGED;", name);
}

static void quiet(bool on)
{
    static int saved = -1;
    fflush(stderr);
    if (on) {
        saved = dup(2);
        int null = open("/dev/null", O_WRONLY);
        assert(saved >= 0 && null >= 0);
        dup2(null, 2);
        close(null);
    } else {
        dup2(saved, 2);
        close(saved);
    }
}

static void done(int win, bool picked, int id)
{
    fake_push(&(wm_event){ .type = WM_EV_MENU_POPUP_DONE, .window = (uint16_t)win,
                           .popup_done = { (uint16_t)win, picked, (uint16_t)id } });
    assert(ui_dispatch() == 0);
}

static void refused(int win)
{
    fake_push(&(wm_event){ .type = WM_EV_ERROR, .window = 0,
                           .error = { EINVAL, WM_MENU_POPUP, (uint16_t)win } });
    quiet(true);
    assert(ui_dispatch() == 0);
    quiet(false);
}

static const wm_menu_item items[] = {
    { 0, 0, 7, 0, 0, "Cut" },
    { 0, WM_MENU_SEPARATOR, 0, 0, 0, "" },
    { 0, 0, 8, 0, 0, "Copy" },
};

// A window "W" (300 x 200) with a panel "P" at (20, 30) holding a probe
// "A" at (10, 5), 50 x 20; the window has the keyboard.
static ui_window *win;
static ui_widget *panel, *a;

static void setup(void)
{
    fake_reset();
    seen[0] = '\0';
    assert(ui_init() == 0);
    win = ui_window_new("W", 300, 200, 0);
    assert(win != NULL && ui_widget_set_text(win, "W") == 0);
    panel = probe(win, "P", 20, 30, 200, 100);
    a = probe(panel, "A", 10, 5, 50, 20);
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_dispatch() == 0);
    fake_clear();
}

static void test_popup_menu(void)
{
    setup();
    ui_on(a, UI_MENU, on_event, NULL);
    ui_on(a, UI_MENU_CLOSED, on_event, NULL);
    ui_on(win, UI_MENU, on_event, NULL);
    // The point goes to the WM in the window's client coordinates.
    assert(ui_popup_menu(a, 5, 6, items, 3) == 0);
    assert(fake_count("menu popup 1 35,41 3") == 1);
    done(1, true, 8);
    seen_is("A:MENU 8;A:CLOSED;");   // on the widget, not the window
    assert(ui_popup_menu(a, 0, 0, items, 3) == 0);
    done(1, false, 0);
    seen_is("A:CLOSED;");
    // The window's menu bar picks still come as the window's UI_MENU.
    fake_push(&(wm_event){ .type = WM_EV_MENU, .window = 1, .menu = { 1, 4 } });
    assert(ui_dispatch() == 0);
    seen_is("W:MENU 4;");

    // A second one before the first's DONE: the first's widget gets its
    // CLOSED from the DONE the WM sends for it, then the second's.
    ui_on(panel, UI_MENU, on_event, NULL);
    ui_on(panel, UI_MENU_CLOSED, on_event, NULL);
    assert(ui_popup_menu(a, 0, 0, items, 3) == 0);
    assert(ui_popup_menu(panel, 0, 0, items, 3) == 0);
    done(1, false, 0);
    seen_is("A:CLOSED;");
    done(1, true, 7);
    seen_is("P:MENU 7;P:CLOSED;");

    // A refusal drops the asking widget's entry: the next DONE is the next one's.
    assert(ui_popup_menu(a, 0, 0, items, 3) == 0);
    assert(ui_popup_menu(panel, 0, 0, items, 3) == 0);
    refused(1);
    done(1, true, 8);
    seen_is("P:MENU 8;P:CLOSED;");

    // The asking widget destroyed meanwhile: nothing, no crash.
    assert(ui_popup_menu(a, 0, 0, items, 3) == 0);
    assert(ui_widget_destroy(a) == 0);
    assert(ui_dispatch() == 0);
    quiet(true);
    done(1, true, 7);
    quiet(false);
    seen_is("");

    // Bad calls.
    quiet(true);
    errno = 0;
    assert(ui_popup_menu(panel, 0, 0, NULL, 0) == -1 && errno == EINVAL);
    assert(ui_popup_menu(panel, 0, 0, items, 0) == -1 && errno == EINVAL);
    assert(ui_popup_menu(NULL, 0, 0, items, 3) == -1 && errno == EINVAL);
    quiet(false);
    ui_exit();
}

static void test_right_press(void)
{
    setup();
    // MOUSE_DOWN, then CONTEXT bubbling from the widget under the pointer;
    // ui_default_proc emits UI_CONTEXT only where a callback is set.
    ui_on(win, UI_CONTEXT, on_event, NULL);
    fake_press(1, UI_BUTTON_RIGHT, 35, 40, true);
    assert(ui_dispatch() == 0);
    seen_is("A:down1 5,5;A:ctx 5,5;P:ctx 15,10;W:CONTEXT 35,40;");
    fake_press(1, UI_BUTTON_RIGHT, 35, 40, false);
    assert(ui_dispatch() == 0);
    seen_is("");
    // A callback on the panel stops it there.
    ui_on(panel, UI_CONTEXT, on_event, NULL);
    fake_press(1, UI_BUTTON_RIGHT, 35, 40, true);
    fake_press(1, UI_BUTTON_RIGHT, 35, 40, false);
    assert(ui_dispatch() == 0);
    seen_is("A:down1 5,5;A:ctx 5,5;P:ctx 15,10;P:CONTEXT 15,10;");
    // A left press: no CONTEXT.
    fake_press(1, UI_BUTTON_LEFT, 35, 40, true);
    fake_press(1, UI_BUTTON_LEFT, 35, 40, false);
    assert(ui_dispatch() == 0);
    seen_is("A:down0 5,5;");
    // A disabled widget: no MOUSE_DOWN, no CONTEXT; its first enabled parent.
    assert(ui_widget_enable(a, false) == 0);
    fake_press(1, UI_BUTTON_RIGHT, 35, 40, true);
    fake_press(1, UI_BUTTON_RIGHT, 35, 40, false);
    assert(ui_dispatch() == 0);
    seen_is("P:down1 15,10;P:ctx 15,10;P:CONTEXT 15,10;");
    ui_exit();
}

static void test_keys(void)
{
    setup();
    ui_on(win, UI_CONTEXT, on_event, NULL);
    assert(ui_widget_focus(a) == 0);
    // Shift+F10 and the Menu key: the focused widget, at its bottom-left.
    fake_key(1, HID_F10, 0, UI_MOD_SHIFT, true);
    fake_key(1, HID_F10, 0, UI_MOD_SHIFT, false);
    assert(ui_dispatch() == 0);
    seen_is("A:ctx 0,20 k;P:ctx 10,25 k;W:CONTEXT 30,55 k;");
    fake_key(1, HID_MENU, 0, 0, true);
    fake_key(1, HID_MENU, 0, 0, false);
    assert(ui_dispatch() == 0);
    seen_is("A:ctx 0,20 k;P:ctx 10,25 k;W:CONTEXT 30,55 k;");
    // F10 alone, Ctrl+Shift+F10: not the context key.
    fake_key(1, HID_F10, 0, 0, true);
    fake_key(1, HID_F10, 0, UI_MOD_SHIFT | UI_MOD_CTRL, true);
    assert(ui_dispatch() == 0);
    seen_is("");
    // A callback on the focused widget itself.
    ui_on(a, UI_CONTEXT, on_event, NULL);
    fake_key(1, HID_MENU, 0, 0, true);
    assert(ui_dispatch() == 0);
    seen_is("A:ctx 0,20 k;A:CONTEXT 0,20 k;");
    ui_exit();
}

// The list box (9.2.7): a right press selects an unselected row as a plain
// click would; on a selected row the selection stays. Keyboard: at the
// current row's bottom-left. The list is at (10, 10), rows 16 px from y 12.
static void test_list(void)
{
    fake_reset();
    seen[0] = '\0';
    assert(ui_init() == 0);
    ui_window *w = ui_window_new("L", 300, 250, 0);
    ui_widget *l = ui_list_new(w, 10, 10, 120, 4 + 16 * 5, UI_LIST_MULTI);
    assert(l != NULL && ui_widget_set_text(l, "L") == 0);
    for (int i = 0; i < 8; i++)
        assert(ui_list_add(l, "row", i) == i);
    ui_on(l, UI_CHANGED, on_event, NULL);
    ui_on(l, UI_CONTEXT, on_event, NULL);
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_dispatch() == 0);
    assert(ui_list_select(l, 1, true) == 0 && ui_list_select(l, 3, true) == 0);
    // On a selected row: the selection stays, the row is current.
    fake_press(1, UI_BUTTON_RIGHT, 40, 12 + 16 * 3 + 8, true);
    fake_press(1, UI_BUTTON_RIGHT, 40, 12 + 16 * 3 + 8, false);
    assert(ui_dispatch() == 0);
    seen_is("L:CONTEXT 30,58;");
    assert(ui_list_is_selected(l, 1) && ui_list_is_selected(l, 3) && ui_list_current(l) == 3);
    // On an unselected row: it alone is selected.
    fake_press(1, UI_BUTTON_RIGHT, 40, 12 + 16 * 2 + 8, true);
    fake_press(1, UI_BUTTON_RIGHT, 40, 12 + 16 * 2 + 8, false);
    assert(ui_dispatch() == 0);
    seen_is("L:CHANGED;L:CONTEXT 30,42;");
    assert(!ui_list_is_selected(l, 1) && ui_list_is_selected(l, 2) && !ui_list_is_selected(l, 3));
    // Keyboard: under the current row (row 2: y 2 + 3 * 16).
    fake_key(1, HID_MENU, 0, 0, true);
    assert(ui_dispatch() == 0);
    seen_is("L:CONTEXT 2,50 k;");
    // The current row scrolled away: the list's own bottom-left.
    fake_press(1, FC_BUTTON_WHEEL_DOWN, 40, 30, true);   // top 3 (the last page)
    assert(ui_dispatch() == 0);
    fake_key(1, HID_MENU, 0, 0, true);
    assert(ui_dispatch() == 0);
    seen_is("L:CONTEXT 0,84 k;");
    ui_exit();
}

int main(void)
{
    test_popup_menu();
    test_right_press();
    test_keys();
    test_list();
    printf("test_ui_context: all passed\n");
    return 0;
}
