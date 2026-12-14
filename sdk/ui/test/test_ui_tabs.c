// Host tests of the tab strip (task 9.5a), on the fake backend. The strip is at
// (10, 10), 200 wide; font 0 has 7 px cells and 14 px glyphs, so a short tab is
// 6 cells = 42 px wide and the strip is 20 px high.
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
#define TAB_W 42

static int changes, closes, closed_index;
static ui_widget *g_strip;
static bool remove_in_changed;

static void on_event(ui_widget *w, int event, void *arg, void *user)
{
    (void)user;
    if (event == UI_CHANGED) {
        changes++;
        if (remove_in_changed) {   // a callback that empties the strip
            while (ui_tabs_count(w) > 0)
                ui_tabs_remove(w, 0);
        }
    } else if (event == UI_TAB_CLOSE) {
        closes++;
        closed_index = *(int *)arg;
    }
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

static ui_widget *setup(int n)
{
    fake_reset();
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("T", 300, 250, 0);
    ui_widget *t = ui_tabs_new(win, SX, SY, 200);
    assert(t != NULL && ui_on(t, UI_CHANGED, on_event, NULL) == 0);
    assert(ui_on(t, UI_TAB_CLOSE, on_event, NULL) == 0);
    for (int i = 0; i < n; i++) {
        char s[16];
        snprintf(s, sizeof s, "t%d", i);
        assert(ui_tabs_add(t, s, i * 10) == i);
    }
    changes = closes = 0;
    remove_in_changed = false;
    g_strip = t;
    return t;
}

static void press(int button, int x, int y)
{
    fake_press(1, button, x, y, true);
    assert(ui_dispatch() == 0);
    fake_press(1, button, x, y, false);
    assert(ui_dispatch() == 0);
}

static void click_tab(int px)   // px: x inside the strip
{
    press(UI_BUTTON_LEFT, SX + px, SY + 10);
}

static void test_width(void)
{
    assert(ui__tabs_width(7, 1, false, false) == 6 * 7);
    assert(ui__tabs_width(7, 10, false, false) == 12 + 70);
    assert(ui__tabs_width(7, 10, true, false) == 12 + 70 + 10);
    assert(ui__tabs_width(7, 10, false, true) == 12 + 70 + 13);
    assert(ui__tabs_width(7, 100, true, true) == 24 * 7);
    assert(ui_tabs_height(0) == 14 + 6 && ui_tabs_height(2) > 0);
    quiet(true);
    errno = 0;
    assert(ui_tabs_height(9) == -1 && errno == EINVAL);
    quiet(false);
}

static void test_api(void)
{
    ui_widget *t = setup(0);
    int w, h;
    ui_widget_rect(t, NULL, NULL, &w, &h);
    assert(w == 200 && h == 20);
    assert(ui_tabs_count(t) == 0 && ui_tabs_selected(t) == -1);
    assert(ui_tabs_add(t, "b", 2) == 0 && ui_tabs_selected(t) == 0);   // silent
    assert(ui_tabs_insert(t, 0, "a", 1) == 0);
    assert(ui_tabs_selected(t) == 1);                    // still on "b"
    assert(ui_tabs_insert(t, 2, "c", 3) == 2 && ui_tabs_selected(t) == 1);
    assert(ui_tabs_insert(t, 3, "d", 4) == 3);
    assert(strcmp(ui_tabs_text(t, 0), "a") == 0 && ui_tabs_data(t, 2) == 3);
    assert(ui_tabs_find(t, 4) == 3 && ui_tabs_find(t, 99) == -1);
    char buf[8] = "xyz";
    assert(ui_tabs_add(t, buf, 5) == 4);
    buf[0] = 'Q';
    assert(strcmp(ui_tabs_text(t, 4), "xyz") == 0);       // its own copy
    assert(ui_tabs_set_text(t, 4, "caf\xC3\xA9") == 0 && strcmp(ui_tabs_text(t, 4), "caf\xC3\xA9") == 0);
    assert(ui_tabs_set_modified(t, 0, true) == 0 && ui_tabs_set_closable(t, 0, true) == 0);
    assert(ui_tabs_select(t, 3) == 0 && ui_tabs_selected(t) == 3);
    assert(changes == 0);                                 // the program's calls are silent
    quiet(true);
    errno = 0;
    assert(ui_tabs_text(t, 5) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_tabs_data(t, -1) == 0 && errno == EINVAL);
    errno = 0;
    assert(ui_tabs_insert(t, 6, "x", 0) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_tabs_add(t, "\xC3", 0) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_tabs_add(t, NULL, 0) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_tabs_select(t, 5) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_tabs_remove(t, 5) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_tabs_set_text(t, 9, "x") == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_tabs_set_modified(t, 9, true) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_tabs_set_closable(t, -1, true) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_tabs_count(t->parent) == -1 && errno == EINVAL);
    quiet(false);
    assert(ui_tabs_count(t) == 5);
    // w 0: the parent's width.
    ui_widget *f = ui_tabs_new(t->parent, 0, 100, 0);
    ui_widget_rect(f, NULL, NULL, &w, NULL);
    assert(w == 300);
    ui_exit();
}

static void test_remove(void)
{
    ui_widget *t = setup(4);
    assert(ui_tabs_select(t, 1) == 0);
    assert(ui_tabs_remove(t, 1) == 0 && ui_tabs_selected(t) == 1);   // the next one
    assert(strcmp(ui_tabs_text(t, 1), "t2") == 0);
    assert(ui_tabs_remove(t, 0) == 0 && ui_tabs_selected(t) == 0);   // before it: follows
    assert(strcmp(ui_tabs_text(t, 0), "t2") == 0);
    assert(ui_tabs_select(t, 1) == 0 && ui_tabs_remove(t, 1) == 0);  // the last one: the previous
    assert(ui_tabs_selected(t) == 0 && ui_tabs_count(t) == 1);
    assert(ui_tabs_remove(t, 0) == 0 && ui_tabs_selected(t) == -1 && ui_tabs_count(t) == 0);
    assert(changes == 0);
    ui_exit();
}

static void test_click(void)
{
    ui_widget *t = setup(3);
    click_tab(TAB_W + 5);                                // tab 1
    assert(ui_tabs_selected(t) == 1 && changes == 1);
    click_tab(TAB_W + 5);                                // again: nothing
    assert(changes == 1);
    click_tab(2);
    assert(ui_tabs_selected(t) == 0 && changes == 2);
    click_tab(3 * TAB_W + 5);                            // past the last tab
    assert(ui_tabs_selected(t) == 0 && changes == 2);
    // Middle click closes only closable tabs.
    press(UI_BUTTON_MIDDLE, SX + 5, SY + 10);
    assert(closes == 0);
    assert(ui_tabs_set_closable(t, 0, true) == 0);
    press(UI_BUTTON_MIDDLE, SX + 5, SY + 10);
    assert(closes == 1 && closed_index == 0 && ui_tabs_count(t) == 3 && changes == 2);
    // The x box: a click closes without selecting.
    assert(ui_tabs_set_closable(t, 1, true) == 0);
    int xbox = TAB_W + TAB_W - 6 - 4;
    click_tab(xbox);
    assert(closes == 2 && closed_index == 1 && ui_tabs_selected(t) == 0 && changes == 2);
    click_tab(TAB_W + 5);                                // the text part selects
    assert(closes == 2 && ui_tabs_selected(t) == 1 && changes == 3);
    // A right click does nothing.
    press(UI_BUTTON_RIGHT, SX + 5, SY + 10);
    assert(ui_tabs_selected(t) == 1 && changes == 3);
    ui_exit();
}

static void test_widths(void)
{
    ui_widget *t = setup(0);
    assert(ui_tabs_add(t, "a", 0) == 0);                                   // short: 6 cells
    assert(ui_tabs_add(t, "a long tab name that is cut", 1) == 1);         // 27 chars: 24 cells
    assert(ui_tabs_add(t, "z", 2) == 2);
    // Tab 1 is 168 wide, from 42 to 210: the strip (200) overflows, area 176; tab 2 is hidden.
    click_tab(42 + 5);
    assert(ui_tabs_selected(t) == 1 && changes == 1);
    fake_clear();
    ui_widget_invalidate(t);
    assert(ui_dispatch() == 0 && fake_count("...") == 0);                  // cut by clipping
    ui_exit();
    // The dot adds its width.
    ui_widget *u = setup(0);
    assert(ui_tabs_add(u, "abcdefgh", 0) == 0 && ui_tabs_add(u, "q", 1) == 1);   // 8 cells: 68 px
    assert(ui_tabs_set_modified(u, 0, true) == 0);                         // 78 px
    click_tab(70);
    assert(ui_tabs_selected(u) == 0 && changes == 0);                      // still tab 0
    click_tab(79);
    assert(ui_tabs_selected(u) == 1 && changes == 1);
    ui_exit();
}

static void test_overflow(void)
{
    ui_widget *t = setup(12);                            // 504 px in 200: arrows, area 176
    int ax_l = 200 - 24 + 5, ax_r = 200 - 12 + 5;
    assert(ui_tabs_selected(t) == 0);
    press(UI_BUTTON_LEFT, SX + ax_l, SY + 10);           // disabled: nothing
    click_tab(ax_r);                                     // right arrow: first = 1
    click_tab(5);                                        // now tab 1 is at the left
    assert(ui_tabs_selected(t) == 1 && changes == 1);
    // The wheel scrolls one tab.
    fake_press(1, FC_BUTTON_WHEEL_DOWN, SX + 20, SY + 10, true);
    assert(ui_dispatch() == 0);
    click_tab(5);
    assert(ui_tabs_selected(t) == 2);
    fake_press(1, FC_BUTTON_WHEEL_UP, SX + 20, SY + 10, true);
    assert(ui_dispatch() == 0);
    click_tab(5);
    assert(ui_tabs_selected(t) == 1);
    // Selecting a far tab scrolls it into view: tab 11 is the last, fully shown.
    assert(ui_tabs_select(t, 11) == 0);
    click_tab(176 - 5);                                  // the last tab's right end
    assert(ui_tabs_selected(t) == 11 && changes == 3);
    // The right arrow is spent now: another press changes nothing.
    int before = ui_tabs_selected(t);
    click_tab(ax_r);
    click_tab(176 - 5);
    assert(ui_tabs_selected(t) == before);
    // Selecting tab 0 scrolls back to the start.
    assert(ui_tabs_select(t, 0) == 0);
    click_tab(TAB_W + 5);
    assert(ui_tabs_selected(t) == 1);
    // Fewer tabs: no overflow, no arrows (a click at 190 is on a tab or nothing, never an arrow).
    for (int i = 0; i < 8; i++)
        assert(ui_tabs_remove(t, 0) == 0);               // 4 tabs, 168 px
    assert(ui_tabs_count(t) == 4);
    click_tab(3 * TAB_W + 5);
    assert(ui_tabs_selected(t) == 3);
    // Widening the strip hides the arrows.
    ui_tabs_add(t, "e", 0);
    ui_tabs_add(t, "f", 0);                              // 252 px: overflow
    assert(ui_widget_move(t, SX, SY, 300, 20) == 0);     // 300 px: all fit
    click_tab(5 * TAB_W + 5);
    assert(ui_tabs_selected(t) == 5);
    ui_exit();
}

static void test_callback_removes(void)
{
    ui_widget *t = setup(3);
    remove_in_changed = true;
    click_tab(TAB_W + 5);                                // UI_CHANGED removes every tab
    assert(changes == 1 && ui_tabs_count(t) == 0 && ui_tabs_selected(t) == -1);
    fake_clear();
    ui_widget_invalidate(t);
    assert(ui_dispatch() == 0);
    ui_exit();
}

static void test_paint(void)
{
    ui_widget *t = setup(3);
    ui_tabs_set_modified(t, 1, true);
    ui_tabs_set_closable(t, 2, true);
    fake_clear();
    ui_widget_invalidate(t);
    assert(ui_dispatch() == 0);
    assert(fake_count("text") >= 3 && fake_count("circle") >= 1 && fake_count("line") >= 5);
    ui_exit();
}

int main(void)
{
    test_width();
    test_api();
    test_remove();
    test_click();
    test_widths();
    test_overflow();
    test_callback_removes();
    test_paint();
    printf("test_ui_tabs: all passed\n");
    return 0;
}
