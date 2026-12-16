// Host tests for ui_widget_invalidate_rect and the scrollbar (sdk/ui, task
// 9.2.6) against the fake window manager. Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_internal.h"

static int changes;

static void on_changed(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)arg;
    (void)user;
    if (event == UI_CHANGED)
        changes++;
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

static void press(int x, int y, unsigned mods)
{
    fake_press_mods(1, UI_BUTTON_LEFT, x, y, true, mods);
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

static void tick(long ms)
{
    fake_advance(ms);
    assert(ui_dispatch() == 0);
}

// A window with a vertical scrollbar at (10, 10), 16 x 100: arrows 16 long,
// trough 68 (y 16..84 in the widget). Range 0..100, page 10: the thumb is
// 8 long (the minimum), free 60, value 50 sits at 16 + 60 * 50 / 90 = 49.
static ui_widget *setup(ui_window **win, bool vertical)
{
    fake_reset();
    assert(ui_init() == 0);
    *win = ui_window_new("S", 200, 150, 0);
    ui_widget *s = ui_scroll_new(*win, 10, 10, vertical ? 0 : 100, vertical ? 100 : 0, vertical);
    assert(s != NULL && ui_on(s, UI_CHANGED, on_changed, NULL) == 0);
    assert(ui_dispatch() == 0);
    changes = 0;
    return s;
}

static void test_invalidate_rect(void)
{
    fake_reset();
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("R", 200, 100, 0);
    ui_widget *a = ui_widget_new(win, ui_default_proc, 10, 10, 50, 40, 0);
    ui_widget *b = ui_widget_new(win, ui_default_proc, 100, 10, 50, 40, 0);
    assert(ui_dispatch() == 0);
    fake_clear();
    ui_widget_invalidate_rect(a, 5, 6, 20, 10);
    assert(ui_dispatch() == 0);
    assert(fake_count("clip 15,16 20x10") == 1);
    assert(fake_count("clip 100,") == 0);   // b untouched
    // Cut to the widget: only the part inside it.
    fake_clear();
    ui_widget_invalidate_rect(a, 40, 30, 100, 100);
    assert(ui_dispatch() == 0);
    assert(fake_count("clip 50,40 10x10") == 1);
    // Empty or outside: nothing.
    fake_clear();
    ui_widget_invalidate_rect(a, 5, 5, 0, 10);
    ui_widget_invalidate_rect(a, 60, 5, 10, 10);
    ui_widget_invalidate_rect(a, -20, -20, 10, 10);
    assert(ui_dispatch() == 0 && fake_batches() == 0);
    (void)b;
    ui_exit();
}

static void test_set(void)
{
    ui_window *win;
    ui_widget *s = setup(&win, true);
    assert(ui_scroll_value(s) == 0);
    assert(ui_scroll_set(s, 0, 100, 10, 200) == 0 && ui_scroll_value(s) == 90);
    assert(ui_scroll_set(s, 5, 105, 10, -4) == 0 && ui_scroll_value(s) == 5);
    assert(ui_scroll_set_value(s, 1000) == 0 && ui_scroll_value(s) == 95);
    assert(ui_scroll_set(s, 0, 5, 10, 3) == 0 && ui_scroll_value(s) == 0);   // page > range
    assert(ui_scroll_set(s, 0, 100, 10, 20) == 0);
    assert(changes == 0);   // the program's calls are silent
    quiet(true);
    errno = 0;
    assert(ui_scroll_set(s, 10, 5, 1, 0) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_scroll_set(s, 0, 5, -1, 0) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_scroll_set_step(s, 0) == -1 && errno == EINVAL);
    assert(ui_scroll_value(s) == 20);   // refused: nothing changed
    ui_widget *other = ui_widget_new(win, ui_default_proc, 0, 0, 10, 10, 0);
    errno = 0;
    assert(ui_scroll_set(other, 0, 1, 1, 0) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_scroll_new(win, 0, 0, 16, 0, true) == NULL && errno == EINVAL);
    quiet(false);
    ui_widget *h = ui_scroll_new(win, 0, 0, 80, 0, false);
    int w, hh;
    ui_widget_rect(h, NULL, NULL, &w, &hh);
    assert(w == 80 && hh == UI_SCROLL_SIZE);
    ui_exit();
}

static void test_arrows(void)
{
    ui_window *win;
    ui_widget *s = setup(&win, true);
    // Back arrow at the start: nothing to do, no event.
    press(15, 15, 0);
    release(15, 15);
    assert(ui_scroll_value(s) == 0 && changes == 0);
    // Forward arrow: one step, one UI_CHANGED.
    press(15, 105, 0);
    assert(ui_scroll_value(s) == 1 && changes == 1);
    release(15, 105);
    assert(ui_scroll_value(s) == 1 && changes == 1);
    assert(ui_scroll_set_step(s, 5) == 0);
    press(15, 105, 0);
    release(15, 105);
    assert(ui_scroll_value(s) == 6 && changes == 2);
    press(15, 15, 0);
    release(15, 15);
    assert(ui_scroll_value(s) == 1 && changes == 3);
    // At the end: no step, no event.
    assert(ui_scroll_set_value(s, 90) == 0);
    changes = 0;
    press(15, 105, 0);
    release(15, 105);
    assert(ui_scroll_value(s) == 90 && changes == 0);
    // A right-click does nothing.
    fake_press(1, UI_BUTTON_RIGHT, 15, 15, true);
    assert(ui_dispatch() == 0 && ui_scroll_value(s) == 90);
    fake_press(1, UI_BUTTON_RIGHT, 15, 15, false);
    assert(ui_dispatch() == 0);
    ui_exit();
}

static void test_arrow_repeat(void)
{
    ui_window *win;
    ui_widget *s = setup(&win, true);
    assert(ui_scroll_set_value(s, 50) == 0);
    press(15, 105, 0);
    assert(ui_scroll_value(s) == 51);
    tick(380);
    assert(ui_scroll_value(s) == 51);
    tick(40);
    assert(ui_scroll_value(s) == 52);
    tick(50);
    tick(50);
    assert(ui_scroll_value(s) == 54 && changes == 4);
    // The pointer leaves the arrow: no steps; back on it: they go on.
    move(15, 60);
    tick(50);
    tick(50);
    assert(ui_scroll_value(s) == 54);
    move(15, 105);
    tick(50);
    assert(ui_scroll_value(s) == 55);
    // The release stops it, and the timer is gone.
    release(15, 105);
    tick(500);
    assert(ui_scroll_value(s) == 55 && ui_next_timeout() == -1);
    // Released before the first delay: no repeat either.
    press(15, 105, 0);
    release(15, 105);
    tick(1000);
    assert(ui_scroll_value(s) == 56 && ui_next_timeout() == -1);
    // The end of the range: repeats do nothing more and don't emit.
    assert(ui_scroll_set_value(s, 88) == 0);
    changes = 0;
    press(15, 105, 0);
    tick(400);
    tick(50);
    tick(50);
    assert(ui_scroll_value(s) == 90 && changes == 2);
    release(15, 105);
    ui_exit();
}

// 16.28c: a value change repaints only the strip the thumb moves over, and the
// thumb is not painted over by the track.
static void test_thumb_repaint(void)
{
    ui_window *win;
    ui_widget *s = setup(&win, true);
    assert(ui_scroll_set(s, 0, 100, 10, 0) == 0 && ui_dispatch() == 0);
    fake_clear();
    assert(ui_scroll_set_value(s, 50) == 0 && ui_dispatch() == 0);
    assert(fake_count("clip ") == 1);                 // one area: old thumb to new thumb
    assert(fake_count("clip 10,26 16x") == 1);        // from the old thumb (y 16) to below the new one
    assert(fake_count("clip 10,10 16x100") == 0);     // not the whole bar
    ui_exit();
}

static void test_trough(void)
{
    ui_window *win;
    ui_widget *s = setup(&win, true);
    assert(ui_scroll_set_value(s, 50) == 0);   // thumb at widget y 49..57 (window 59..67)
    // Above the thumb: one page back.
    press(15, 50, 0);
    assert(ui_scroll_value(s) == 40 && changes == 1);
    // Repeats until the thumb reaches the pointer (widget y 40), then stops.
    tick(400);
    int v = ui_scroll_value(s);
    assert(v == 30);
    for (int i = 0; i < 20; i++)
        tick(50);
    v = ui_scroll_value(s);
    ui_widget_rect(s, NULL, NULL, NULL, NULL);
    int pos = 16 + 60 * v / 90;   // widget y of the thumb's start
    assert(pos <= 40 && 40 < pos + 8);
    assert(ui_next_timeout() == -1 || ui_next_timeout() >= 0);
    int at = v;
    tick(500);
    assert(ui_scroll_value(s) == at);
    release(15, 50);
    // Below the thumb: a page forward.
    assert(ui_scroll_set_value(s, 10) == 0);
    changes = 0;
    press(15, 90, 0);
    assert(ui_scroll_value(s) == 20 && changes == 1);
    release(15, 90);
    // A press on the thumb is not a page.
    assert(ui_scroll_set_value(s, 50) == 0);
    press(15, 10 + 49 + 2, 0);
    assert(ui_scroll_value(s) == 50);
    release(15, 10 + 49 + 2);
    ui_exit();
}

static void test_drag(void)
{
    ui_window *win;
    ui_widget *s = setup(&win, true);
    assert(ui_scroll_set_value(s, 50) == 0);   // thumb starts at widget y 49
    int grab_y = 10 + 49 + 3;                  // grabbed 3 px into the thumb
    press(15, grab_y, 0);
    assert(changes == 0);
    // Move the pointer by 9 px: the thumb moves 9 px: value + 13.5 (rounded).
    move(15, grab_y + 9);
    assert(ui_scroll_value(s) == 63 && changes == 1);
    // The same place again: no change, no event.
    move(15, grab_y + 9);
    assert(ui_scroll_value(s) == 63 && changes == 1);
    // Sideways drift is ignored.
    move(80, grab_y + 9);
    assert(ui_scroll_value(s) == 63 && changes == 1);
    // Past the ends: clamped.
    move(15, 400);
    assert(ui_scroll_value(s) == 90);
    move(15, -50);
    assert(ui_scroll_value(s) == 0);
    int n = changes;
    move(15, -60);
    assert(changes == n);
    // No timer during a drag; the release ends it.
    assert(ui_next_timeout() == -1);
    release(15, -60);
    move(15, 60);   // hover: nothing
    assert(ui_scroll_value(s) == 0);
    ui_exit();
}

// Count the thumb's fill: a rect 16 wide, `len` long, starting at y.
static int thumb_is(int y, int len)
{
    char pat[64];
    snprintf(pat, sizeof pat, "rect %d,%d 16x%d c", 10, 10 + y, len);
    return fake_count(pat);
}

static void test_nothing_to_scroll(void)
{
    ui_window *win;
    ui_widget *s = setup(&win, true);
    assert(ui_scroll_set(s, 0, 10, 10, 0) == 0);
    // No thumb: only the trough fill (BEVEL_LIGHT) and the two arrows' faces.
    fake_clear();
    ui_widget_invalidate(s);
    assert(ui_dispatch() == 0);
    assert(thumb_is(16, 8) == 0 && thumb_is(16, 68) == 1);
    press(15, 15, 0);
    release(15, 15);
    press(15, 105, 0);
    release(15, 105);
    press(15, 50, 0);
    release(15, 50);
    assert(changes == 0 && ui_scroll_value(s) == 0 && ui_next_timeout() == -1);
    wheel(15, 50, -1);
    assert(changes == 0);
    ui_exit();
}

static void test_thumb_size(void)
{
    ui_window *win;
    ui_widget *s = setup(&win, true);
    struct { int min, max, page, value, len, pos; } c[] = {
        { 0, 100, 10, 0, 8, 16 },             // 68 * 10 / 100 = 6 -> the minimum, 8
        { 0, 100, 50, 0, 34, 16 },            // 68 * 50 / 100
        { 0, 100, 50, 50, 34, 50 },           // at the end: the trough's 16 + 68 - 34
        { 0, 200, 100, 50, 34, 33 },          // value 50 of 100: half of the free 34
        { 0, 100, 0, 0, 8, 16 },              // page 0: the minimum
        { 0, 100, 99, 0, 67, 16 },            // 68 * 99 / 100
    };
    for (size_t i = 0; i < sizeof c / sizeof *c; i++) {
        assert(ui_scroll_set(s, c[i].min, c[i].max, c[i].page, c[i].value) == 0);
        fake_clear();
        ui_widget_invalidate(s);
        assert(ui_dispatch() == 0);
        assert(thumb_is(c[i].pos, c[i].len) == 1);
    }
    ui_exit();
}

static void test_horizontal(void)
{
    ui_window *win;
    ui_widget *s = setup(&win, false);   // at (10, 10), 100 x 16: trough x 16..84 of the widget
    assert(ui_scroll_set_value(s, 50) == 0);
    press(10 + 100 - 5, 15, 0);   // forward arrow
    assert(ui_scroll_value(s) == 51 && changes == 1);
    release(10 + 100 - 5, 15);
    press(10 + 5, 15, 0);   // back arrow
    release(10 + 5, 15);
    assert(ui_scroll_value(s) == 50);
    press(10 + 20, 15, 0);   // trough before the thumb (at 49..57)
    assert(ui_scroll_value(s) == 40);
    release(10 + 20, 15);
    int gx = 10 + 16 + 60 * 40 / 90 + 2;   // 2 px into the thumb
    press(gx, 15, 0);
    move(gx + 6, 15);
    assert(ui_scroll_value(s) == 48);   // 32 of 60 free px: 48 of 90
    release(gx + 6, 15);
    ui_exit();
}

static void test_wheel_disabled_destroy(void)
{
    ui_window *win;
    ui_widget *s = setup(&win, true);
    assert(ui_scroll_set_value(s, 50) == 0);
    wheel(15, 60, -1);   // wheel down: forward
    assert(ui_scroll_value(s) == 53 && changes == 1);
    wheel(15, 60, 1);
    wheel(15, 60, 1);
    assert(ui_scroll_value(s) == 47 && changes == 3);
    assert(ui_scroll_set_step(s, 2) == 0);
    wheel(15, 60, -1);
    assert(ui_scroll_value(s) == 53);
    // Disabled: no input.
    assert(ui_widget_enable(s, false) == 0);
    changes = 0;
    press(15, 105, 0);
    release(15, 105);
    wheel(15, 60, -1);
    assert(changes == 0 && ui_scroll_value(s) == 53);
    assert(ui_widget_enable(s, true) == 0);
    // Disabled while repeating: the timer goes.
    press(15, 105, 0);
    assert(ui_next_timeout() >= 0);
    assert(ui_widget_enable(s, false) == 0);
    assert(ui_next_timeout() == -1);
    release(15, 105);
    assert(ui_widget_enable(s, true) == 0);
    // Hidden while repeating: it stops at the next tick.
    press(15, 105, 0);
    assert(ui_widget_show(s, false) == 0);
    int v = ui_scroll_value(s);
    tick(400);
    tick(50);
    assert(ui_scroll_value(s) == v && ui_next_timeout() == -1);
    release(15, 105);
    assert(ui_widget_show(s, true) == 0);
    // Destroyed while repeating: the timer goes.
    press(15, 105, 0);
    assert(ui_next_timeout() >= 0);
    assert(ui_widget_destroy(s) == 0);
    assert(ui_dispatch() == 0);
    assert(ui_next_timeout() == -1);
    ui_exit();
}

int main(void)
{
    test_invalidate_rect();
    test_set();
    test_arrows();
    test_arrow_repeat();
    test_trough();
    test_thumb_repaint();
    test_drag();
    test_nothing_to_scroll();
    test_thumb_size();
    test_horizontal();
    test_wheel_disabled_destroy();
    printf("test_ui_scroll: all passed\n");
    return 0;
}
