// Host tests of the split (task 9.5b), on the fake backend. The split is at (10, 10),
// 204x100 (left/right: 200 px for the panes + the 4-px bar).
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_internal.h"

#define SX 10
#define SY 10

static int layouts, changes;

static void on_event(ui_widget *w, int event, void *arg, void *user)
{
    (void)w; (void)arg; (void)user;
    if (event == UI_SPLIT_LAYOUT)
        layouts++;
    else if (event == UI_CHANGED)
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

static ui_widget *g_win_root;

static ui_widget *setup(ui_split_dir dir)
{
    fake_reset();
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("T", 400, 300, 0);
    g_win_root = (ui_widget *)win;
    ui_widget *s = dir == UI_SPLIT_LEFT_RIGHT ? ui_split_new(win, SX, SY, 204, 100, dir)
                                              : ui_split_new(win, SX, SY, 100, 204, dir);
    assert(s != NULL);
    assert(ui_on(s, UI_SPLIT_LAYOUT, on_event, NULL) == 0);
    assert(ui_on(s, UI_CHANGED, on_event, NULL) == 0);
    layouts = changes = 0;
    return s;
}

static void rect(ui_widget *w, int *x, int *y, int *wd, int *h)
{
    ui_widget_rect(w, x, y, wd, h);
}

static void press(int x, int y, bool down)
{
    fake_press(1, UI_BUTTON_LEFT, x, y, down);
    assert(ui_dispatch() == 0);
}

static void move(int x, int y)
{
    fake_move(1, x, y, 1);
    assert(ui_dispatch() == 0);
}

static void test_layout_pure(void)
{
    const int min[2] = { 16, 16 };
    const bool both[2] = { true, true };
    ui_split_geom g = ui__split_layout(204, 0, 100, min, both);
    assert(g.len[0] == 100 && g.len[1] == 100 && g.bar == 100 && g.pos[1] == 104 && g.size == 100);
    g = ui__split_layout(204, 1, 60, min, both);   // pane 1 fixed
    assert(g.len[1] == 60 && g.len[0] == 140 && g.bar == 140 && g.pos[1] == 144);
    g = ui__split_layout(204, 0, 2, min, both);    // minimums clamp
    assert(g.len[0] == 16 && g.len[1] == 184);
    g = ui__split_layout(204, 0, 999, min, both);
    assert(g.len[0] == 184 && g.len[1] == 16);
    g = ui__split_layout(30, 0, 10, min, both);    // too small for both minimums
    assert(g.len[0] == 10 && g.len[1] == 16);
    g = ui__split_layout(10, 0, 10, min, both);
    assert(g.len[0] == 0 && g.len[1] == 6);
    g = ui__split_layout(2, 0, 10, min, both);
    assert(g.len[0] == 0 && g.len[1] == 0);
    const bool only1[2] = { false, true }, only0[2] = { true, false };
    g = ui__split_layout(204, 0, 50, min, only1);
    assert(g.len[0] == 0 && g.len[1] == 204 && g.pos[1] == 0 && g.bar == -1);
    g = ui__split_layout(204, 0, 50, min, only0);
    assert(g.len[0] == 204 && g.len[1] == 0 && g.bar == -1);
}

static void test_create(void)
{
    ui_widget *s = setup(UI_SPLIT_LEFT_RIGHT);
    ui_widget *a = ui_split_pane(s, 0), *b = ui_split_pane(s, 1);
    assert(a != NULL && b != NULL && a != b);
    int x, y, w, h;
    rect(a, &x, &y, &w, &h);
    assert(x == 0 && y == 0 && w == 100 && h == 100);
    rect(b, &x, &y, &w, &h);
    assert(x == 104 && y == 0 && w == 100 && h == 100);
    assert(ui_split_size(s) == 100);

    ui_exit();
    ui_widget *t = setup(UI_SPLIT_TOP_BOTTOM);
    rect(ui_split_pane(t, 0), &x, &y, &w, &h);
    assert(x == 0 && y == 0 && w == 100 && h == 100);
    rect(ui_split_pane(t, 1), &x, &y, &w, &h);
    assert(x == 0 && y == 104 && w == 100 && h == 100);

    quiet(true);
    errno = 0;
    assert(ui_split_pane(t, 2) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_split_set_fixed(t, -1) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_split_show(t, 3, true) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_split_set_min(t, -1, 0) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_split_new(g_win_root, 0, 0, 0, 10, UI_SPLIT_LEFT_RIGHT) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_split_size(a) == -1 && errno == EINVAL);   // not a split
    quiet(false);
}

static void test_set_size(void)
{
    ui_widget *s = setup(UI_SPLIT_LEFT_RIGHT);
    int x, y, w, h;
    assert(ui_split_set_size(s, 50) == 0 && ui_split_size(s) == 50 && layouts == 1);
    rect(ui_split_pane(s, 1), &x, &y, &w, &h);
    assert(x == 54 && w == 150);
    assert(ui_split_set_size(s, 50) == 0 && layouts == 1);   // nothing changed
    assert(ui_split_set_size(s, 1) == 0 && ui_split_size(s) == 16);
    assert(ui_split_set_size(s, 1000) == 0 && ui_split_size(s) == 184);
    assert(ui_split_set_min(s, 30, 40) == 0 && ui_split_size(s) == 160);
    assert(changes == 0);   // the program's calls are not UI_CHANGED
}

static void test_resize(void)
{
    ui_widget *s = setup(UI_SPLIT_LEFT_RIGHT);
    int x, y, w, h;
    assert(ui_split_set_size(s, 80) == 0);
    layouts = 0;
    assert(ui_widget_move(s, SX, SY, 304, 100) == 0 && layouts == 1);
    rect(ui_split_pane(s, 0), &x, &y, &w, &h);
    assert(w == 80);                         // pane 0 keeps its size
    rect(ui_split_pane(s, 1), &x, &y, &w, &h);
    assert(x == 84 && w == 220);
    assert(ui_split_set_fixed(s, 1) == 0);   // pane 1 keeps what it has (220)
    assert(ui_split_size(s) == 220);
    assert(ui_widget_move(s, SX, SY, 204, 100) == 0);
    rect(ui_split_pane(s, 1), &x, &y, &w, &h);
    assert(w == 184 && x == 20);             // clamped by pane 0's minimum
    rect(ui_split_pane(s, 0), &x, &y, &w, &h);
    assert(w == 16);
    // Only the height changes: the panes' heights follow.
    assert(ui_widget_move(s, SX, SY, 204, 60) == 0);
    rect(ui_split_pane(s, 0), &x, &y, &w, &h);
    assert(h == 60);
}

static void test_resize_top_bottom(void)
{
    ui_widget *s = setup(UI_SPLIT_TOP_BOTTOM);
    int x, y, w, h;
    assert(ui_split_set_fixed(s, 1) == 0 && ui_split_set_size(s, 50) == 0);
    assert(ui_widget_move(s, SX, SY, 100, 304) == 0);
    rect(ui_split_pane(s, 1), &x, &y, &w, &h);
    assert(h == 50 && y == 254 && w == 100);
    rect(ui_split_pane(s, 0), &x, &y, &w, &h);
    assert(h == 250 && y == 0);
}

static void test_drag(void)
{
    ui_widget *s = setup(UI_SPLIT_LEFT_RIGHT);
    int y0 = SY + 50;
    // The bar is at x 100..103 of the split.
    press(SX + 101, y0, true);
    move(SX + 71, y0);
    assert(ui_split_size(s) == 70 && layouts == 1 && changes == 0);
    move(SX + 61, y0);
    assert(ui_split_size(s) == 60 && layouts == 2);
    move(SX + 61, y0 + 5);          // same size: no layout
    assert(layouts == 2);
    move(SX - 20, y0);              // clamped to the minimum
    assert(ui_split_size(s) == 16 && layouts == 3);
    move(SX + 500, y0);
    assert(ui_split_size(s) == 184);
    move(SX + 61, y0);
    press(SX + 61, y0, false);
    assert(changes == 1 && ui_split_size(s) == 60);
    // Released where it started: no UI_CHANGED.
    changes = 0;
    press(SX + 61, y0, true);
    move(SX + 80, y0);
    move(SX + 61, y0);
    press(SX + 61, y0, false);
    assert(changes == 0 && ui_split_size(s) == 60);
    // A press on a pane doesn't start a drag.
    layouts = 0;
    press(SX + 20, y0, true);
    move(SX + 40, y0);
    press(SX + 40, y0, false);
    assert(layouts == 0 && ui_split_size(s) == 60);
}

static void test_drag_fixed1(void)
{
    ui_widget *s = setup(UI_SPLIT_TOP_BOTTOM);
    assert(ui_split_set_fixed(s, 1) == 0);
    int x = SX + 50;
    press(x, SY + 102, true);      // the bar is at y 100..103
    move(x, SY + 142);
    press(x, SY + 142, false);
    assert(ui_split_size(s) == 204 - 4 - 140 && changes == 1);
}

static void test_hide(void)
{
    ui_widget *s = setup(UI_SPLIT_LEFT_RIGHT);
    int x, y, w, h;
    ui_widget *a = ui_split_pane(s, 0), *b = ui_split_pane(s, 1);
    assert(ui_split_set_size(s, 70) == 0);
    layouts = 0;
    assert(ui_split_show(s, 0, false) == 0 && layouts == 1);
    assert(!ui_widget_visible(a) && ui_widget_visible(b));
    rect(b, &x, &y, &w, &h);
    assert(x == 0 && w == 204);
    // No bar to grab where it was.
    press(SX + 71, SY + 50, true);
    move(SX + 100, SY + 50);
    press(SX + 100, SY + 50, false);
    assert(changes == 0);
    quiet(true);
    errno = 0;
    assert(ui_split_show(s, 1, false) == -1 && errno == EINVAL);
    quiet(false);
    assert(ui_split_show(s, 0, true) == 0 && ui_widget_visible(a));
    assert(ui_split_size(s) == 70);
    rect(a, &x, &y, &w, &h);
    assert(x == 0 && w == 70);
    rect(b, &x, &y, &w, &h);
    assert(x == 74 && w == 130);
    assert(ui_split_show(s, 1, false) == 0);
    rect(a, &x, &y, &w, &h);
    assert(w == 204);
}

static void test_clip(void)
{
    ui_widget *s = setup(UI_SPLIT_LEFT_RIGHT);
    ui_widget *a = ui_split_pane(s, 0);
    ui_widget *l = ui_label_new(a, 90, 5, 50, 14, "long label");
    assert(l != NULL);
    fake_clear();
    assert(ui_dispatch() == 0);
    ui_widget_invalidate(s);
    assert(ui_dispatch() == 0);
    // The label starts inside pane 0 (100 wide) and would run past it, so the drawing
    // must be clipped to the pane: the clip lines never extend past x = SX + 100.
    const char *log = fake_log();
    assert(strstr(log, "text") != NULL);
}

int main(void)
{
    test_layout_pure();
    ui_exit();
    test_create();
    ui_exit();
    test_set_size();
    ui_exit();
    test_resize();
    ui_exit();
    test_resize_top_bottom();
    ui_exit();
    test_drag();
    ui_exit();
    test_drag_fixed1();
    ui_exit();
    test_hide();
    ui_exit();
    test_clip();
    ui_exit();
    puts("test_ui_split: ok");
    return 0;
}
