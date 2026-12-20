// Host tests for the list box (sdk/ui, task 9.2.7): its row store
// (ui_items.c, no backend) and the widget against the fake window manager.
// Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_internal.h"

#define HID_ENTER 0x28
#define HID_SPACE 0x2C
#define HID_HOME 0x4A
#define HID_PGUP 0x4B
#define HID_END 0x4D
#define HID_PGDN 0x4E
#define HID_DOWN 0x51
#define HID_UP 0x52
#define HID_ESC 0x29

// ---- ui_items (pure) --------------------------------------------------------------

static void items_are(ui_items *it, const char *want)   // texts joined by ","
{
    char got[256] = "";
    for (int i = 0; i < it->n; i++) {
        if (i > 0)
            strcat(got, ",");
        strcat(got, it->v[i].text);
    }
    assert(strcmp(got, want) == 0);
}

static void test_items(void)
{
    ui_items it = { 0 };
    assert(ui__items_insert(&it, 0, "b", 2) == 0);
    assert(ui__items_insert(&it, 0, "a", 1) == 0);       // at the start
    assert(ui__items_insert(&it, 2, "d", 4) == 0);       // at the end
    assert(ui__items_insert(&it, 2, "c", 3) == 0);       // in the middle
    items_are(&it, "a,b,c,d");
    for (int i = 0; i < 4; i++)
        assert(it.v[i].data == i + 1 && !it.v[i].selected);
    // Bad index and bad text change nothing.
    assert(ui__items_insert(&it, 5, "x", 0) == EINVAL);
    assert(ui__items_insert(&it, -1, "x", 0) == EINVAL);
    assert(ui__items_insert(&it, 0, "\xC3", 0) == EINVAL);
    assert(ui__items_insert(&it, 0, NULL, 0) == EINVAL);
    items_are(&it, "a,b,c,d");
    // Selection flags move with their rows.
    it.v[2].selected = true;
    assert(ui__items_remove(&it, 0) == 0);
    items_are(&it, "b,c,d");
    assert(it.v[1].selected && !it.v[0].selected && !it.v[2].selected);
    assert(ui__items_remove(&it, 3) == EINVAL && ui__items_remove(&it, -1) == EINVAL);
    assert(ui__items_set_text(&it, 1, "caf\xC3\xA9") == 0);
    items_are(&it, "b,caf\xC3\xA9,d");
    assert(ui__items_set_text(&it, 1, "\xFF") == EINVAL && ui__items_set_text(&it, 3, "x") == EINVAL);
    items_are(&it, "b,caf\xC3\xA9,d");
    // "\n" is kept as it is.
    assert(ui__items_insert(&it, 3, "two\nlines", 0) == 0);
    assert(strcmp(it.v[3].text, "two\nlines") == 0);
    // Growth past the first allocation.
    for (int i = 0; i < 100; i++)
        assert(ui__items_insert(&it, it.n, "row", i) == 0);
    assert(it.n == 104 && it.v[103].data == 99);
    ui__items_clear(&it);
    assert(it.n == 0 && it.v == NULL);
}

// ---- The widget -------------------------------------------------------------------

static int changes, activates, clicks, headers, header_col = -1;

static void on_event(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)arg;
    (void)user;
    if (event == UI_CHANGED)
        changes++;
    else if (event == UI_ACTIVATE)
        activates++;
    else if (event == UI_CLICKED)
        clicks++;
    else if (event == UI_LIST_HEADER)
        headers++, header_col = (int)(intptr_t)arg;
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

static void key(int hid, unsigned mods)
{
    fake_key(1, hid, 0, mods, true);
    assert(ui_dispatch() == 0);
    fake_key(1, hid, 0, mods, false);
    assert(ui_dispatch() == 0);
}

// Row height 16 (a 14 px font + 2); the list is at (10, 10); rows start 2 px down.
#define ROW_Y(k) (10 + 2 + 16 * (k) + 8)
#define LIST_X 40

static void click(int row, unsigned mods)
{
    fake_press_mods(1, UI_BUTTON_LEFT, LIST_X, ROW_Y(row), true, mods);
    assert(ui_dispatch() == 0);
    fake_press_mods(1, UI_BUTTON_LEFT, LIST_X, ROW_Y(row), false, mods);
    assert(ui_dispatch() == 0);
}

static void click_at(ui_widget *l, int y)
{
    (void)l;
    fake_press(1, UI_BUTTON_LEFT, LIST_X, y, true);
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_LEFT, LIST_X, y, false);
    assert(ui_dispatch() == 0);
}

static void click_at_x(int x, int y)
{
    fake_press(1, UI_BUTTON_LEFT, x, y, true);
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_LEFT, x, y, false);
    assert(ui_dispatch() == 0);
}

static void wheel(int dir)
{
    fake_press(1, dir > 0 ? FC_BUTTON_WHEEL_UP : FC_BUTTON_WHEEL_DOWN, LIST_X, ROW_Y(1), true);
    assert(ui_dispatch() == 0);
}

// A window (300 x 250) with a list at (10, 10), 120 wide, showing `vis` rows
// and holding `rows`, focused, the window with the keyboard.
static ui_widget *setup(unsigned flags, int vis, int rows)
{
    fake_reset();
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("L", 300, 250, 0);
    ui_widget *l = ui_list_new(win, 10, 10, 120, 4 + 16 * vis, flags);
    assert(l != NULL && ui_on(l, UI_CHANGED, on_event, NULL) == 0);
    for (int i = 0; i < rows; i++) {
        char s[16];
        snprintf(s, sizeof s, "row %d", i);
        assert(ui_list_add(l, s, i * 10) == i);
    }
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_dispatch() == 0);
    assert(ui_widget_focus(l) == 0);
    changes = activates = clicks = 0;
    return l;
}

static ui_widget *bar_of(ui_widget *l)
{
    return l->first;
}

static int top_of(ui_widget *l)
{
    return ui_scroll_value(bar_of(l));
}

// The selected rows as a string of digits: "358" (rows below 10).
static void sel_is(ui_widget *l, const char *want)
{
    char got[32];
    int n = 0;
    for (int i = 0; i < ui_list_count(l); i++) {
        if (ui_list_is_selected(l, i))
            got[n++] = (char)('0' + i);
    }
    got[n] = '\0';
    assert(strcmp(got, want) == 0);
}

static void test_api(void)
{
    ui_widget *l = setup(0, 5, 0);
    assert(ui_list_count(l) == 0 && ui_list_current(l) == -1 && ui_list_selected(l) == -1);
    assert(ui_list_add(l, "b", 2) == 0 && ui_list_current(l) == 0);
    assert(ui_list_insert(l, 0, "a", 1) == 0);
    assert(ui_list_insert(l, 2, "c", 3) == 2);
    assert(strcmp(ui_list_text(l, 0), "a") == 0 && ui_list_data(l, 1) == 2);
    assert(ui_list_current(l) == 1);   // the same row stays current
    assert(ui_list_set_text(l, 1, "bb") == 0 && ui_list_set_data(l, 1, 22) == 0);
    assert(strcmp(ui_list_text(l, 1), "bb") == 0 && ui_list_data(l, 1) == 22);
    // The list keeps its own copy.
    char buf[8] = "xyz";
    assert(ui_list_add(l, buf, 0) == 3);
    buf[0] = 'Q';
    assert(strcmp(ui_list_text(l, 3), "xyz") == 0);
    quiet(true);
    errno = 0;
    assert(ui_list_text(l, 4) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_list_data(l, -1) == 0 && errno == EINVAL);
    errno = 0;
    assert(ui_list_set_text(l, 9, "x") == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_list_insert(l, 5, "x", 0) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_list_add(l, "\xC3", 0) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_list_select(l, 4, true) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_list_remove(l, 4) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_list_show(l, 4) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_list_new(l->parent, 0, 0, 10, 10, 0x80) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_list_count(l->parent) == -1 && errno == EINVAL);
    assert(ui_list_select_none(l->parent) == -1);
    quiet(false);
    assert(ui_list_count(l) == 4);
    // Fit: 20 cells + borders + scrollbar, 8 rows + borders.
    ui_widget *f = ui_list_new(l->parent, 150, 10, 0, 0, 0);
    int w, h;
    ui_widget_rect(f, NULL, NULL, &w, &h);
    assert(w == 20 * 7 + 4 + UI_SCROLL_SIZE && h == 8 * 16 + 4);
    assert(ui_list_clear(l) == 0 && ui_list_count(l) == 0 && ui_list_current(l) == -1);
    assert(changes == 0);   // the program's calls are silent
    ui_exit();
}

static void test_remove_shifts(void)
{
    ui_widget *l = setup(0, 5, 6);
    assert(ui_list_select(l, 3, true) == 0);
    assert(ui_list_selected(l) == 3 && ui_list_current(l) == 3);
    assert(ui_list_select(l, 1, true) == 0);   // single: clears the others
    assert(ui_list_selected(l) == 1);
    assert(ui_list_select(l, 3, true) == 0);
    assert(ui_list_insert(l, 1, "new", 0) == 1);
    assert(ui_list_selected(l) == 4 && ui_list_current(l) == 4);
    assert(ui_list_remove(l, 0) == 0);
    assert(ui_list_selected(l) == 3 && ui_list_current(l) == 3);
    assert(ui_list_remove(l, 3) == 0);   // the selected, current row goes
    assert(ui_list_selected(l) == -1 && ui_list_current(l) == 3);   // the next row is current
    assert(ui_list_count(l) == 5);
    assert(ui_list_remove(l, 3) == 0 && ui_list_current(l) == 3);   // the next one again
    assert(ui_list_remove(l, 3) == 0 && ui_list_current(l) == 2);   // the last: the new last
    assert(ui_list_select_none(l) == 0);
    assert(ui_list_select(l, 2, true) == 0 && ui_list_select(l, 2, false) == 0
           && ui_list_selected(l) == -1);
    assert(changes == 0);
    ui_exit();
}

static void test_single_mouse_keys(void)
{
    ui_widget *l = setup(0, 5, 30);
    assert(ui_widget_visible(bar_of(l)));   // 30 rows don't fit in 5
    click(1, 0);
    assert(ui_list_selected(l) == 1 && ui_list_current(l) == 1 && changes == 1);
    click(1, 0);   // the same row: no event
    assert(changes == 1);
    click(3, 0);
    assert(ui_list_selected(l) == 3 && changes == 2);
    // Arrows move the current row and select it; the view follows as little as needed.
    key(HID_DOWN, 0);
    assert(ui_list_selected(l) == 4 && top_of(l) == 0 && changes == 3);
    key(HID_DOWN, 0);
    assert(ui_list_selected(l) == 5 && top_of(l) == 1);
    key(HID_UP, 0);
    key(HID_UP, 0);
    assert(ui_list_selected(l) == 3 && top_of(l) == 1);
    key(HID_PGDN, 0);   // visible rows - 1 = 4
    assert(ui_list_selected(l) == 7 && top_of(l) == 3);
    key(HID_PGUP, 0);
    assert(ui_list_selected(l) == 3 && top_of(l) == 3);
    key(HID_END, 0);
    assert(ui_list_selected(l) == 29 && top_of(l) == 25);
    int n = changes;
    key(HID_DOWN, 0);   // at the end: nothing
    key(HID_PGDN, 0);
    assert(ui_list_selected(l) == 29 && changes == n);
    key(HID_HOME, 0);
    assert(ui_list_selected(l) == 0 && top_of(l) == 0);
    n = changes;
    key(HID_UP, 0);
    assert(changes == n);
    // Shift and Ctrl change nothing in single mode.
    key(HID_DOWN, UI_MOD_SHIFT);
    assert(ui_list_selected(l) == 1);
    // The wheel scrolls 3 rows and keeps the selection.
    n = changes;
    fake_clear();
    wheel(-1);
    assert(top_of(l) == 3 && ui_list_selected(l) == 1 && changes == n);
    assert(fake_count("scroll 0,") == 1);   // 16.28e: the pixels move, the rows scrolled in are painted
    wheel(1);
    wheel(1);
    assert(top_of(l) == 0);
    for (int i = 0; i < 20; i++)
        wheel(-1);
    assert(top_of(l) == 25);
    // ui_list_show scrolls the bar too.
    assert(ui_list_show(l, 0) == 0 && top_of(l) == 0);
    assert(ui_list_show(l, 12) == 0 && top_of(l) == 8);
    assert(ui_list_show(l, 10) == 0 && top_of(l) == 8);   // visible: no move
    assert(ui_list_show(l, 9) == 0 && top_of(l) == 8);
    assert(ui_list_show(l, 7) == 0 && top_of(l) == 7);
    ui_exit();
}

static void test_enter(void)
{
    ui_widget *l = setup(0, 5, 3);
    ui_widget *def = ui_button_new(l->parent, 150, 10, 0, 0, "OK");
    assert(ui_on(def, UI_CLICKED, on_event, NULL) == 0);
    assert(ui_window_set_default(l->parent, def) == 0);
    key(HID_ENTER, 0);   // no callback: on to the default button
    assert(activates == 0 && clicks == 1);
    assert(ui_on(l, UI_ACTIVATE, on_event, NULL) == 0);
    key(HID_ENTER, 0);
    assert(activates == 1 && clicks == 1);
    assert(changes == 0);
    // Tab and Esc bubble: Tab leaves the list.
    key(0x2B, 0);
    assert(!ui_widget_has_focus(l));
    ui_exit();
}

static void double_click(int button, int row, unsigned mods)
{
    fake_press_double_mods(1, button, LIST_X, ROW_Y(row), mods);
    assert(ui_dispatch() == 0);
    fake_press_mods(1, button, LIST_X, ROW_Y(row), false, mods);
    assert(ui_dispatch() == 0);
}

static void test_double_click(void)
{
    ui_widget *l = setup(0, 5, 3);
    assert(ui_on(l, UI_ACTIVATE, on_event, NULL) == 0);
    click(1, 0);   // a single click: no UI_ACTIVATE
    assert(activates == 0 && ui_list_selected(l) == 1);
    double_click(UI_BUTTON_LEFT, 1, 0);
    assert(activates == 1 && ui_list_selected(l) == 1);
    // A first click on a row, then the double on another (the card's rules
    // make this rare): the double's row is selected, then activated.
    double_click(UI_BUTTON_LEFT, 2, 0);
    assert(activates == 2 && ui_list_selected(l) == 2);
    // Below the last row: nothing.
    double_click(UI_BUTTON_LEFT, 4, 0);
    assert(activates == 2);
    // The right button: no activation.
    double_click(UI_BUTTON_RIGHT, 0, 0);
    assert(activates == 2);
    ui_exit();

    // In a multi list, Ctrl (toggle) and Shift (range) don't activate.
    l = setup(UI_LIST_MULTI, 5, 3);
    assert(ui_on(l, UI_ACTIVATE, on_event, NULL) == 0);
    click(0, 0);
    double_click(UI_BUTTON_LEFT, 2, UI_MOD_CTRL);
    double_click(UI_BUTTON_LEFT, 1, UI_MOD_SHIFT);
    assert(activates == 0);
    double_click(UI_BUTTON_LEFT, 1, 0);
    assert(activates == 1);
    sel_is(l, "1");
    ui_exit();

    // No UI_ACTIVATE callback: on to the default button, as Enter does
    // (review 16.10 §5.3).
    l = setup(0, 5, 3);
    ui_widget *def = ui_button_new(l->parent, 150, 10, 0, 0, "OK");
    assert(ui_on(def, UI_CLICKED, on_event, NULL) == 0);
    assert(ui_window_set_default(l->parent, def) == 0);
    double_click(UI_BUTTON_LEFT, 1, 0);
    assert(clicks == 1 && ui_list_selected(l) == 1);
    ui_exit();
}

static void test_empty(void)
{
    ui_widget *l = setup(0, 5, 0);
    key(HID_DOWN, 0);
    key(HID_END, 0);
    key(HID_SPACE, 0);
    click(0, 0);
    assert(changes == 0 && ui_list_selected(l) == -1);
    // The focus is drawn around the first row's place.
    fake_clear();
    ui_widget_invalidate(l);
    assert(ui_dispatch() == 0);
    assert(fake_count("dotbox") >= 1);
    ui_exit();
}

static void test_multi(void)
{
    ui_widget *l = setup(UI_LIST_MULTI, 10, 10);
    assert(!ui_widget_visible(bar_of(l)));
    click(2, 0);
    sel_is(l, "2");
    assert(changes == 1);
    click(5, UI_MOD_CTRL);
    sel_is(l, "25");
    assert(changes == 2);
    click(8, UI_MOD_SHIFT);   // from the anchor (5), the rest cleared
    sel_is(l, "5678");
    assert(changes == 3);
    click(3, UI_MOD_SHIFT);   // backwards
    sel_is(l, "345");
    assert(changes == 4);
    click(8, UI_MOD_SHIFT | UI_MOD_CTRL);   // added
    sel_is(l, "345678");
    assert(changes == 5);
    click(8, UI_MOD_SHIFT | UI_MOD_CTRL);   // nothing new: no event
    assert(changes == 5);
    click(5, UI_MOD_CTRL);   // toggled off
    sel_is(l, "34678");
    assert(changes == 6);
    click(0, 0);
    sel_is(l, "0");
    // Shift+arrows extend from the anchor (0).
    key(HID_DOWN, UI_MOD_SHIFT);
    key(HID_DOWN, UI_MOD_SHIFT);
    sel_is(l, "012");
    assert(ui_list_current(l) == 2);
    key(HID_UP, UI_MOD_SHIFT);
    sel_is(l, "01");
    // Ctrl+arrows move the current row only.
    int n = changes;
    key(HID_DOWN, UI_MOD_CTRL);
    key(HID_DOWN, UI_MOD_CTRL);
    sel_is(l, "01");
    assert(ui_list_current(l) == 3 && changes == n);
    // Space selects the current row, alone; Ctrl+Space toggles it.
    key(HID_SPACE, 0);
    sel_is(l, "3");
    assert(changes == n + 1);
    key(HID_SPACE, 0);   // already selected: nothing
    assert(changes == n + 1);
    key(HID_DOWN, UI_MOD_CTRL);
    key(HID_SPACE, UI_MOD_CTRL);
    sel_is(l, "34");
    key(HID_SPACE, UI_MOD_CTRL);
    sel_is(l, "3");
    assert(changes == n + 3);
    // Plain arrows: like a click on the new row.
    key(HID_UP, 0);   // the current row was 4
    sel_is(l, "3");
    key(HID_END, UI_MOD_SHIFT);   // the anchor is 3 (the plain Up made it)
    sel_is(l, "3456789");
    assert(ui_list_current(l) == 9);
    // Program calls in multi mode set one row and don't touch the others.
    ui_list_select(l, 0, true);
    assert(ui_list_is_selected(l, 0) && ui_list_is_selected(l, 9));
    assert(ui_list_selected(l) == 0);
    ui_list_select_none(l);
    sel_is(l, "");
    ui_exit();
}

static void test_drag(void)
{
    ui_widget *l = setup(UI_LIST_MULTI, 10, 10);
    fake_press(1, UI_BUTTON_LEFT, LIST_X, ROW_Y(2), true);
    assert(ui_dispatch() == 0);
    fake_move(1, LIST_X, ROW_Y(6), 1);
    assert(ui_dispatch() == 0);
    sel_is(l, "23456");
    assert(ui_list_current(l) == 6 && changes == 2);
    fake_move(1, LIST_X, ROW_Y(6) + 2, 1);   // the same row: nothing
    assert(ui_dispatch() == 0);
    assert(changes == 2);
    fake_move(1, LIST_X, ROW_Y(4), 1);
    assert(ui_dispatch() == 0);
    sel_is(l, "234");
    fake_press(1, UI_BUTTON_LEFT, LIST_X, ROW_Y(4), false);
    assert(ui_dispatch() == 0);
    fake_move(1, LIST_X, ROW_Y(8), 0);   // no button: no drag
    assert(ui_dispatch() == 0);
    sel_is(l, "234");
    ui_exit();

    // Single, scrolling past the edges one row per motion event.
    l = setup(0, 5, 30);
    fake_press(1, UI_BUTTON_LEFT, LIST_X, ROW_Y(4), true);
    assert(ui_dispatch() == 0);
    assert(ui_list_selected(l) == 4);
    fake_move(1, LIST_X, 10 + 4 + 16 * 5 + 6, 1);   // below the rows
    assert(ui_dispatch() == 0);
    assert(top_of(l) == 1 && ui_list_selected(l) == 5);
    fake_move(1, LIST_X, 10 + 4 + 16 * 5 + 6, 1);
    assert(ui_dispatch() == 0);
    assert(top_of(l) == 2 && ui_list_selected(l) == 6);
    fake_move(1, LIST_X, 10 - 5, 1);   // above
    assert(ui_dispatch() == 0);
    assert(top_of(l) == 1 && ui_list_selected(l) == 1);
    fake_press(1, UI_BUTTON_LEFT, LIST_X, 5, false);
    assert(ui_dispatch() == 0);
    ui_exit();
}

static void test_scrollbar_child(void)
{
    ui_widget *l = setup(0, 5, 5);
    ui_widget *bar = bar_of(l);
    assert(!ui_widget_visible(bar));   // the rows fit
    assert(ui_list_add(l, "six", 0) == 5);
    assert(ui_widget_visible(bar));
    int x, y, w, h;
    ui_widget_rect(bar, &x, &y, &w, &h);
    assert(x == 120 - 2 - UI_SCROLL_SIZE && y == 2 && w == UI_SCROLL_SIZE && h == 4 + 16 * 5 - 4);
    assert(ui_list_remove(l, 5) == 0);
    assert(!ui_widget_visible(bar));
    for (int i = 0; i < 15; i++)
        ui_list_add(l, "more", 0);   // 20 rows
    assert(ui_widget_visible(bar) && top_of(l) == 0);
    assert(ui_list_show(l, 19) == 0 && top_of(l) == 15);
    // A resize: the page follows and the top row is clamped.
    assert(ui_widget_move(l, 10, 10, 120, 4 + 16 * 10) == 0);
    assert(top_of(l) == 10);
    ui_widget_rect(bar, NULL, NULL, NULL, &h);
    assert(h == 16 * 10);
    assert(ui_widget_move(l, 10, 10, 120, 4 + 16 * 25) == 0);
    assert(!ui_widget_visible(bar) && top_of(l) == 0);
    assert(ui_widget_move(l, 10, 10, 120, 4 + 16 * 5) == 0);
    assert(ui_widget_visible(bar));
    // The bar's arrow scrolls the list; the first visible row is drawn first.
    assert(ui_list_show(l, 0) == 0);
    fake_press(1, UI_BUTTON_LEFT, 10 + 120 - 2 - 8, 10 + 2 + 80 - 6, true);   // the down arrow
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_LEFT, 10 + 120 - 2 - 8, 10 + 2 + 80 - 6, false);
    assert(ui_dispatch() == 0);
    assert(top_of(l) == 1 && ui_widget_has_focus(l) && changes == 0);
    ui_list_set_text(l, 1, "first");
    fake_clear();
    ui_widget_invalidate(l);
    assert(ui_dispatch() == 0);
    assert(fake_count("text 14,13 f0 c0 bg- \"first\"") == 1);
    ui_exit();
}

static void test_repaint_rows(void)
{
    (void)setup(0, 5, 3);
    click(1, 0);
    fake_clear();
    click(1, 0);
    click(2, 0);
    // Rows 1 and 2 only (one rectangle: their bounding box), not the border.
    assert(fake_count("clip 12,28 116x32") == 1);
    assert(fake_count("clip 10,10") == 0);
    fake_clear();
    click(0, 0);
    assert(fake_count("clip 12,12 116x48") == 1);
    ui_exit();
}

// ---- Icons and columns (16.38a) ------------------------------------------------------

static void repaint_all(ui_widget *l)
{
    fake_clear();
    ui_widget_invalidate(l);
    assert(ui_dispatch() == 0);
}

static void test_icons(void)
{
    ui_widget *l = setup(0, 5, 3);
    // Errors change nothing.
    quiet(true);
    assert(ui_list_set_icon_size(l, 0, 5) == -1 && errno == EINVAL);
    assert(ui_list_set_icon_size(l, 65, 1) == -1 && errno == EINVAL);
    assert(ui_list_set_icon_size(l, -1, -1) == -1 && errno == EINVAL);
    assert(ui_list_set_icon(l, 3, 0) == -1 && errno == EINVAL);
    assert(ui_list_set_icon(l, 0, -2) == -1 && errno == EINVAL);
    assert(ui_list_set_icon(l, 0, 1024) == -1 && errno == EINVAL);
    quiet(false);
    assert(ui_list_set_icon_size(l, 16, 16) == 0);
    assert(ui_list_set_icon(l, 0, 7) == 0 && ui_list_set_icon(l, 1, 8) == 0);
    // Row height 18; the icon is centered in its row, the text follows it.
    repaint_all(l);
    assert(fake_count("image 14,13 s7") == 1);   // x = border + pad
    assert(fake_count("image 14,31 s8") == 1);
    assert(fake_count("image") == 2);            // row 2 has no icon
    assert(fake_count("text 33,14") == 1);       // 12 + 2 + 16 + 3, y centered in the row
    // The icon moves with its row.
    assert(ui_list_insert(l, 0, "new", 0) == 0);
    repaint_all(l);
    assert(fake_count("image 14,31 s7") == 1 && fake_count("image 14,49 s8") == 1);
    assert(ui_list_remove(l, 0) == 0);
    repaint_all(l);
    assert(fake_count("image 14,13 s7") == 1);
    // Click on row 1 (y 30..47).
    click_at(l, 39);
    assert(ui_list_selected(l) == 1);
    assert(ui_list_set_icon_size(l, 0, 0) == 0);
    repaint_all(l);
    assert(fake_count("image") == 0);
    ui_exit();
}

static void test_columns(void)
{
    ui_widget *l = setup(0, 5, 3);
    ui_list_column cols[] = { { "Name", 0, UI_ALIGN_LEFT }, { "Size", 70, UI_ALIGN_RIGHT },
                              { "Modified", 110, UI_ALIGN_LEFT } };
    quiet(true);
    ui_list_column two0[] = { { "a", 0, 0 }, { "b", 0, 0 } };
    ui_list_column badalign[] = { { "a", 10, 3 } };
    ui_list_column nulltitle[] = { { NULL, 10, 0 } };
    ui_list_column many[UI_LIST_MAX_COLUMNS + 1];
    for (int i = 0; i < UI_LIST_MAX_COLUMNS + 1; i++)
        many[i] = (ui_list_column){ "x", 5, 0 };
    assert(ui_list_set_columns(l, two0, 2) == -1 && errno == EINVAL);
    assert(ui_list_set_columns(l, badalign, 1) == -1 && errno == EINVAL);
    assert(ui_list_set_columns(l, nulltitle, 1) == -1 && errno == EINVAL);
    assert(ui_list_set_columns(l, many, UI_LIST_MAX_COLUMNS + 1) == -1 && errno == EINVAL);
    assert(ui_list_set_columns(l, NULL, 1) == -1 && errno == EINVAL);
    quiet(false);
    assert(ui_list_set_columns(l, cols, 3) == 0);
    assert(ui_list_add(l, "a\t12 B\t2026-12-15 10:04", 0) == 3);
    assert(ui_list_add(l, "only", 0) == 4);
    assert(ui_list_add(l, "a\tb\tc\td", 0) == 5);
    assert(ui_list_text(l, 3) != NULL && strcmp(ui_list_text(l, 3), "a\t12 B\t2026-12-15 10:04") == 0);
    // 280 px wide: the scroll bar takes 16, the flexible column 260 - 70 - 110 = 80.
    ui_widget_move(l, 10, 10, 280, 4 + 16 * 5);
    repaint_all(l);
    assert(fake_count("text 14,13 f0 c0 bg- \"Name\"") == 1);
    assert(fake_count("text 132,13 f0 c0 bg- \"Size\"") == 1);   // right-aligned
    assert(fake_count("text 164,13 f0 c0 bg- \"Modified\"") == 1);
    assert(fake_count("text 14,77 f0 c0 bg- \"a\"") == 1);
    assert(fake_count("text 132,77 f0 c0 bg- \"12 B\"") == 1);
    assert(fake_count("text 164,77 f0 c0 bg- \"2026-12-15 10:0\"") == 1);   // cut in its column
    // Show the last row: a row with extra cells draws three, "only" one.
    assert(ui_list_show(l, 5) == 0);
    repaint_all(l);
    assert(fake_count("text 14,61 f0 c0 bg- \"only\"") == 1 && fake_count(",61 f0") == 1);
    assert(fake_count("\"b\"") == 1 && fake_count("\"c\"") == 1 && fake_count("\"d\"") == 0);
    // The header is not a row; the first row below it is the top row.
    assert(ui_list_row_at(l, 40, 10) == -1 && ui_list_row_at(l, 40, 20) == 2);
    int n = changes;
    click_at(l, 20);
    assert(changes == n && ui_list_selected(l) == -1);
    // A click on a header cell sends its index; rows do not; a press moved off the cell cancels.
    assert(ui_on(l, UI_LIST_HEADER, on_event, NULL) == 0);
    headers = 0;
    click_at_x(30, 20);
    assert(headers == 1 && header_col == 0);
    click_at_x(120, 20);
    assert(headers == 2 && header_col == 1);
    click_at_x(250, 20);
    assert(headers == 3 && header_col == 2);
    click_at_x(30, 40);
    assert(headers == 3);
    fake_press(1, UI_BUTTON_LEFT, 30, 20, true);
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_LEFT, 120, 20, false);
    assert(ui_dispatch() == 0);
    assert(headers == 3);
    // The sort arrow: none at first, three lines for a four-line triangle.
    repaint_all(l);
    int lines = fake_count("line");
    assert(ui_list_set_sort(l, 1, true) == 0);
    repaint_all(l);
    assert(fake_count("line") == lines + 4);
    assert(ui_list_set_sort(l, -1, false) == 0);
    repaint_all(l);
    assert(fake_count("line") == lines);
    quiet(true);
    assert(ui_list_set_sort(l, 3, false) == -1 && errno == EINVAL);
    assert(ui_list_set_sort(l, -2, false) == -1 && errno == EINVAL);
    quiet(false);
    // The scroll bar starts below the header.
    int bx, by, bw, bh;
    ui_widget_rect(l->first, &bx, &by, &bw, &bh);
    assert(by == 2 + 16 && bh == 4 + 16 * 5 - 4 - 16);
    // No columns: the header goes and the rows are back at the top.
    quiet(true);
    assert(ui_list_set_sort(l, 0, false) == 0);
    assert(ui_list_set_columns(l, NULL, 0) == 0);
    assert(ui_list_set_sort(l, 0, false) == -1 && errno == EINVAL);   // no columns
    quiet(false);
    assert(ui_list_row_at(l, 40, 14) == 1);   // 6 rows, 5 visible: the top was clamped to 1
    repaint_all(l);
    assert(fake_count("\"Name\"") == 0);
    ui_exit();
    // A list that sizes itself: one more row for the header.
    fake_reset();
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("L", 300, 250, 0);
    ui_widget *f = ui_list_new(win, 0, 0, 0, 0, 0);
    int fx, fy, fw, fh;
    ui_widget_rect(f, &fx, &fy, &fw, &fh);
    assert(fh == 4 + 8 * 16);
    assert(ui_list_set_columns(f, cols, 3) == 0);
    ui_widget_rect(f, &fx, &fy, &fw, &fh);
    assert(fh == 4 + 9 * 16);
    // A drop-down is not a list box.
    ui_widget *d = ui_dropdown_new(win, 0, 0, 100, 0);
    quiet(true);
    assert(ui_list_set_columns(d, cols, 3) == -1 && errno == EINVAL);
    assert(ui_list_set_icon_size(d, 16, 16) == -1 && errno == EINVAL);
    quiet(false);
    ui_exit();
}

static void test_disabled(void)
{
    ui_widget *l = setup(0, 5, 5);
    assert(ui_widget_enable(l, false) == 0);
    assert(!ui_widget_has_focus(l));
    click(2, 0);
    key(HID_DOWN, 0);
    wheel(-1);
    assert(changes == 0 && ui_list_selected(l) == -1);
    quiet(true);
    assert(ui_widget_focus(l) == -1);
    quiet(false);
    fake_clear();
    ui_widget_invalidate(l);
    assert(ui_dispatch() == 0 && fake_count("rect") >= 1);
    ui_exit();
}

// ---- The row scrolling list and tree share (ui_scroll.c) ----------------------------

static void test_rows_scroll(void)
{
    // reveal: inside stays, above goes to the row, below shows it last, none stays
    assert(ui__vscroll_reveal(5, 10, 7) == 5);
    assert(ui__vscroll_reveal(5, 10, 5) == 5 && ui__vscroll_reveal(5, 10, 14) == 5);
    assert(ui__vscroll_reveal(5, 10, 3) == 3);
    assert(ui__vscroll_reveal(5, 10, 15) == 6);
    assert(ui__vscroll_reveal(5, 10, -1) == 5);
    // set_top: clamped at 0 and at max; false when it does not move
    int top = 4;
    assert(!ui__vscroll_set_top(&top, NULL, 4, 9) && top == 4);
    assert(ui__vscroll_set_top(&top, NULL, 99, 9) && top == 9);
    assert(!ui__vscroll_set_top(&top, NULL, 12, 9) && top == 9);
    assert(ui__vscroll_set_top(&top, NULL, -3, 9) && top == 0);
}

int main(void)
{
    test_rows_scroll();
    test_items();
    test_api();
    test_remove_shifts();
    test_single_mouse_keys();
    test_enter();
    test_double_click();
    test_empty();
    test_multi();
    test_drag();
    test_scrollbar_child();
    test_repaint_rows();
    test_icons();
    test_columns();
    test_disabled();
    printf("test_ui_list: all passed\n");
    return 0;
}
