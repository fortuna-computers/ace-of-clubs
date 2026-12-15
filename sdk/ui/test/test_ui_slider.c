// Host tests for the slider (sdk/ui, task 11.9a) against the fake window
// manager. Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_internal.h"

#define HID_PGUP 0x4B
#define HID_HOME 0x4A
#define HID_END 0x4D
#define HID_PGDN 0x4E
#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define HID_UP 0x52
#define HID_TAB 0x2B
#define HID_A 0x04

static int changes, last_value = -1, repeats;
static int bubbled;   // keys that reached the parent

static void on_changed(ui_widget *w, int event, void *arg, void *user)
{
    (void)arg;
    (void)user;
    if (event != UI_CHANGED)
        return;
    changes++;
    int v = ui_slider_value(w);
    if (v == last_value)
        repeats++;
    last_value = v;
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

static void press(int x, int y)
{
    fake_press(1, UI_BUTTON_LEFT, x, y, true);
    assert(ui_dispatch() == 0);
}

static void release(int x, int y)
{
    fake_press(1, UI_BUTTON_LEFT, x, y, false);
    assert(ui_dispatch() == 0);
}

static void move(int x, int y)
{
    fake_move(1, x, y, 1);
    assert(ui_dispatch() == 0);
}

static void wheel(int x, int y, int dir)
{
    fake_press(1, dir > 0 ? FC_BUTTON_WHEEL_UP : FC_BUTTON_WHEEL_DOWN, x, y, true);
    assert(ui_dispatch() == 0);
}

static void key(int hid)
{
    fake_key(1, hid, 0, 0, true);
    assert(ui_dispatch() == 0);
}

static int parent_proc(ui_widget *w, int msg, void *arg)
{
    if (msg == UI_MSG_KEY_DOWN) {
        bubbled++;
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

// A window with a slider at (10, 10), 100 x 16: the thumb is 10 wide, so its
// center runs over window x 15..105 (widget x 5..95).
static ui_widget *setup(ui_window **win)
{
    fake_reset();
    assert(ui_init() == 0);
    *win = ui_window_new("S", 200, 100, 0);
    ui_widget *s = ui_slider_new(*win, 10, 10, 100, 16);
    assert(s != NULL && ui_on(s, UI_CHANGED, on_changed, NULL) == 0);
    ui_widget_focus(s);
    assert(ui_dispatch() == 0);
    changes = repeats = 0;
    last_value = -1;
    return s;
}

static void test_api(void)
{
    ui_window *win;
    ui_widget *s = setup(&win);
    assert(ui_slider_value(s) == 0);
    assert(ui_slider_set(s, 50) == 0 && ui_slider_value(s) == 50);
    assert(ui_slider_set(s, 500) == 0 && ui_slider_value(s) == 100);
    assert(ui_slider_set(s, -5) == 0 && ui_slider_value(s) == 0);
    assert(changes == 0);   // silent
    assert(ui_slider_set_range(s, -50, 50) == 0 && ui_slider_value(s) == 0);
    assert(ui_slider_set(s, 40) == 0 && ui_slider_set_range(s, 0, 10) == 0);
    assert(ui_slider_value(s) == 10);   // clamped by the new range
    quiet(true);
    assert(ui_slider_set_range(s, 5, 5) == -1 && errno == EINVAL);
    assert(ui_slider_set_range(s, 9, 1) == -1 && errno == EINVAL);
    assert(ui_slider_set_step(s, 0) == -1 && errno == EINVAL);
    assert(ui_slider_new(win, 0, 0, 0, 10) == NULL && errno == EINVAL);
    assert(ui_slider_new(win, 0, 0, 10, 0) == NULL && errno == EINVAL);
    ui_widget *other = ui_button_new(win, 0, 0, 40, 20, "x");
    assert(ui_slider_set(other, 1) == -1 && errno == EINVAL);
    assert(ui_slider_set_range(other, 0, 5) == -1 && errno == EINVAL);
    assert(ui_slider_set_step(other, 1) == -1 && errno == EINVAL);
    assert(ui_slider_value(other) == -1 && errno == EINVAL);
    quiet(false);
    assert(ui_slider_value(s) == 10 && changes == 0);   // nothing changed
    ui_exit();
}

static void test_keys(void)
{
    ui_window *win;
    ui_widget *s = setup(&win);
    key(HID_LEFT);
    assert(changes == 0 && ui_slider_value(s) == 0);   // at the minimum
    key(HID_RIGHT);
    assert(changes == 1 && ui_slider_value(s) == 1);
    key(HID_END);
    assert(ui_slider_value(s) == 100 && changes == 2);
    key(HID_RIGHT);
    assert(changes == 2);   // at the maximum
    key(HID_PGDN);
    assert(ui_slider_value(s) == 90);
    key(HID_HOME);
    assert(ui_slider_value(s) == 0);
    key(HID_PGUP);
    assert(ui_slider_value(s) == 10);
    assert(ui_slider_set_step(s, 5) == 0 && ui_slider_set(s, 0) == 0);
    changes = 0;
    key(HID_RIGHT);
    assert(ui_slider_value(s) == 5 && changes == 1);
    assert(ui_slider_set_range(s, 0, 5) == 0 && ui_slider_set_step(s, 1) == 0);
    assert(ui_slider_set(s, 0) == 0);
    key(HID_PGUP);   // a tenth of 5 is below one step: one step
    assert(ui_slider_value(s) == 1);
    ui_exit();
}

static void test_mouse(void)
{
    ui_window *win;
    ui_widget *s = setup(&win);
    ui_widget *plain = ui_widget_new(win, ui_default_proc, 0, 50, 10, 10, 0);
    ui_widget_set_flags(plain, UI_FOCUSABLE);
    ui_widget_focus(plain);
    assert(ui_window_focused(win) == plain);
    press(105, 18);   // the far right of the track
    assert(ui_slider_value(s) == 100 && changes == 1 && ui_window_focused(win) == s);
    release(105, 18);
    press(15, 18);    // the far left
    assert(ui_slider_value(s) == 0 && changes == 2);
    release(15, 18);
    press(60, 18);    // the middle
    assert(ui_slider_value(s) == 50);
    release(60, 18);
    // A drag: several events, never two with the same value.
    changes = repeats = 0;
    press(15, 18);
    for (int x = 15; x <= 105; x += 3)
        move(x, 18);
    move(105, 18);
    release(105, 18);
    assert(changes > 10 && repeats == 0 && ui_slider_value(s) == 100);
    // After the release, moving does nothing.
    changes = 0;
    move(60, 18);
    assert(changes == 0);
    // A step of 10 rounds to the nearest one.
    assert(ui_slider_set_step(s, 10) == 0);
    press(52, 18);   // about 41 of 100
    assert(ui_slider_value(s) == 40);
    release(52, 18);
    // The wheel: up is more.
    assert(ui_slider_set(s, 50) == 0);
    changes = 0;
    wheel(60, 18, 1);
    assert(ui_slider_value(s) == 60);
    wheel(60, 18, -1);
    wheel(60, 18, -1);
    assert(ui_slider_value(s) == 40 && changes == 3);
    ui_exit();
}

static void test_bubble_and_disabled(void)
{
    fake_reset();
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("B", 200, 100, 0);
    ui_widget *box = ui_widget_new(win, parent_proc, 0, 0, 200, 60, 0);
    ui_widget *s = ui_slider_new(box, 10, 10, 100, 16);
    assert(s != NULL && ui_on(s, UI_CHANGED, on_changed, NULL) == 0);
    ui_widget_focus(s);
    assert(ui_dispatch() == 0);
    changes = repeats = 0;
    bubbled = 0;
    key(HID_A);
    key(HID_TAB);
    key(HID_UP);
    assert(bubbled == 3 && changes == 0);
    key(HID_RIGHT);
    assert(bubbled == 3 && changes == 1);
    // Disabled: mouse and keys ignored.
    assert(ui_widget_enable(s, false) == 0);
    changes = 0;
    press(65, 18);
    release(65, 18);
    wheel(65, 18, 1);
    key(HID_END);
    assert(changes == 0 && ui_slider_value(s) == 1);
    ui_exit();
}

int main(void)
{
    test_api();
    test_keys();
    test_mouse();
    test_bubble_and_disabled();
    printf("test_ui_slider: all passed\n");
    return 0;
}
