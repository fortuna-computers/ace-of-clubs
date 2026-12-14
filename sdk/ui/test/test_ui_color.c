// Host tests for the color drop-down and the swatch (ui_color.c, task 9.3c1)
// against the fake window manager. Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_internal.h"

#define HID_DOWN 0x51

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

static void key(int win, int hid, unsigned mods)
{
    fake_key(win, hid, 0, mods, true);
    assert(ui_dispatch() == 0);
}

static ui_widget *setup(ui_window **win, bool allow_none)
{
    fake_reset();
    assert(ui_init() == 0);
    *win = ui_window_new("C", 300, 200, 0);
    fake_geometry(1, 50, 40, 300, 200);
    ui_widget *d = ui_color_dropdown_new(*win, 10, 10, 0, allow_none);
    assert(d != NULL && ui_on(d, UI_CHANGED, on_changed, NULL) == 0);
    assert(ui_dispatch() == 0);
    changes = 0;
    return d;
}

static void test_items(void)
{
    ui_window *win;
    ui_widget *d = setup(&win, false);
    assert(ui_list_count(d) == 16);
    assert(strcmp(ui_list_text(d, 0), "0 Black") == 0 && ui_list_data(d, 0) == 0);
    assert(strcmp(ui_list_text(d, 8), "8 Red") == 0 && ui_list_data(d, 8) == 8);
    assert(strcmp(ui_list_text(d, 15), "15 White") == 0 && ui_list_data(d, 15) == 15);
    assert(ui_color_dropdown_color(d) == -2);
    ui_exit();

    d = setup(&win, true);
    assert(ui_list_count(d) == 17);
    assert(strcmp(ui_list_text(d, 0), "none") == 0 && ui_list_data(d, 0) == -1);
    assert(strcmp(ui_list_text(d, 1), "0 Black") == 0 && ui_list_data(d, 16) == 15);
    ui_exit();
}

static void test_select(void)
{
    ui_window *win;
    ui_widget *d = setup(&win, true);
    for (int c = -2; c <= 15; c++) {
        assert(ui_color_dropdown_select(d, c) == 0);
        assert(ui_color_dropdown_color(d) == c);
    }
    assert(changes == 0);   // the program's calls are silent
    quiet(true);
    errno = 0;
    assert(ui_color_dropdown_select(d, 16) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_color_dropdown_select(d, -3) == -1 && errno == EINVAL);
    quiet(false);
    assert(ui_color_dropdown_color(d) == 15);   // unchanged by the failures
    ui_exit();

    d = setup(&win, false);
    quiet(true);
    errno = 0;
    assert(ui_color_dropdown_select(d, -1) == -1 && errno == EINVAL);
    quiet(false);
    assert(ui_color_dropdown_select(d, 3) == 0 && ui_color_dropdown_color(d) == 3);
    ui_exit();
}

static void test_kinds(void)
{
    ui_window *win;
    ui_widget *d = setup(&win, false);
    ui_widget *plain = ui_dropdown_new(win, 10, 50, 0, 0);
    ui_widget *sw = ui_swatch_new(win, 10, 90, 40, 22);
    assert(plain != NULL && sw != NULL);
    ui_list_add(plain, "x", 3);
    quiet(true);
    errno = 0;
    assert(ui_color_dropdown_color(plain) == -2 && errno == EINVAL);
    errno = 0;
    assert(ui_color_dropdown_select(plain, 3) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_color_dropdown_color(sw) == -2 && errno == EINVAL);
    errno = 0;
    assert(ui_swatch_set(d, 3) == -1 && errno == EINVAL);
    quiet(false);
    ui_exit();
}

static void test_swatch(void)
{
    ui_window *win;
    ui_widget *d = setup(&win, false);
    (void)d;
    ui_widget *sw = ui_swatch_new(win, 10, 50, 40, 22);
    assert(sw != NULL);
    for (int c = -2; c <= 15; c++)
        assert(ui_swatch_set(sw, c) == 0);
    quiet(true);
    errno = 0;
    assert(ui_swatch_set(sw, 16) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_swatch_set(sw, -3) == -1 && errno == EINVAL);
    quiet(false);
    assert(ui_dispatch() == 0);   // painting a swatch of every kind doesn't fail
    ui_exit();
}

// UI_CHANGED on a user pick only.
static void test_user_pick(void)
{
    ui_window *win;
    ui_widget *d = setup(&win, true);
    assert(ui_widget_focus(d) == 0);
    key(1, HID_DOWN, 0);   // none selected: Down picks the first item, "none"
    assert(changes == 1 && ui_color_dropdown_color(d) == -1);
    key(1, HID_DOWN, 0);
    assert(changes == 2 && ui_color_dropdown_color(d) == 0);
    ui_color_dropdown_select(d, 9);
    assert(changes == 2);
    ui_exit();
}

int main(void)
{
    test_items();
    test_select();
    test_kinds();
    test_swatch();
    test_user_pick();
    printf("test_ui_color: all passed\n");
    return 0;
}
