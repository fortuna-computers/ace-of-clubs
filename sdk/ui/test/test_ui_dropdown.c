// Host tests for popups (ui_popup.c) and the drop-down (task 9.2.8) against
// the fake window manager. Run with `make test` in kernel/.
//
// The window (id 1) sits at 50,40 on a 640x480 screen; a drop-down at 10,10
// in it is 92x20 (font 0: 7x14, rows 16 px) at screen 60,50, so its list
// opens at screen y 70 as window 2 (row i at y 2 + 16 i from the popup's top).
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_internal.h"

#define HID_ENTER 0x28
#define HID_ESC 0x29
#define HID_TAB 0x2B
#define HID_SPACE 0x2C
#define HID_F4 0x3D
#define HID_HOME 0x4A
#define HID_END 0x4D
#define HID_DOWN 0x51
#define HID_UP 0x52

static int changes, clicks;

static void on_changed(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)arg;
    (void)user;
    if (event == UI_CHANGED)
        changes++;
}

static void on_click(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    clicks++;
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

static void press(int win, int x, int y)
{
    fake_press(win, UI_BUTTON_LEFT, x, y, true);
    assert(ui_dispatch() == 0);
}

static void release(int win, int x, int y)
{
    fake_press(win, UI_BUTTON_LEFT, x, y, false);
    assert(ui_dispatch() == 0);
}

static void move(int win, int x, int y)
{
    fake_move(win, x, y, 1);
    assert(ui_dispatch() == 0);
}

// The id of the last popup the fake created (0: none yet).
static int last_popup(void)
{
    int id = 0;
    for (const char *p = fake_log(); (p = strstr(p, "popup ")) != NULL; p += 6)
        sscanf(p + 6, "%d", &id);
    return id;
}

static void wm_event_for(int type, int win)
{
    fake_wm(type, win);
    assert(ui_dispatch() == 0);
}

static void focus_event(int win, bool in)
{
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = (uint16_t)win, .focus_in = in });
    assert(ui_dispatch() == 0);
}

// A window with a drop-down of n items "Item 0"... at 10,10 (92x20).
static ui_widget *setup(ui_window **win, int n)
{
    fake_reset();
    assert(ui_init() == 0);
    *win = ui_window_new("D", 300, 200, 0);
    fake_geometry(1, 50, 40, 300, 200);
    ui_widget *d = ui_dropdown_new(*win, 10, 10, 0, 0);
    assert(d != NULL && ui_on(d, UI_CHANGED, on_changed, NULL) == 0);
    char text[16];
    for (int i = 0; i < n; i++) {
        snprintf(text, sizeof text, "Item %d", i);
        assert(ui_list_add(d, text, 100 + i) == i);
    }
    assert(ui_dispatch() == 0);
    changes = clicks = 0;
    return d;
}

static void teardown(void)
{
    ui_exit();
}

// ---- The drop-down closed ---------------------------------------------------------

static void test_api(void)
{
    ui_window *win;
    ui_widget *d = setup(&win, 5);
    int w, h;
    ui_widget_rect(d, NULL, NULL, &w, &h);
    assert(w == 92 && h == 20);   // 10 cells + 6 + the arrow
    assert(ui_list_count(d) == 5 && strcmp(ui_list_text(d, 2), "Item 2") == 0);
    assert(ui_list_data(d, 2) == 102 && ui_list_selected(d) == -1 && ui_list_current(d) == -1);
    assert(ui_list_select(d, 3, true) == 0 && ui_list_selected(d) == 3 && ui_list_current(d) == 3);
    assert(ui_list_is_selected(d, 3) && !ui_list_is_selected(d, 2));
    assert(ui_list_select(d, 1, true) == 0 && ui_list_selected(d) == 1);
    assert(ui_list_select(d, 1, false) == 0 && ui_list_selected(d) == -1);
    assert(ui_list_select(d, 4, true) == 0 && ui_list_select_none(d) == 0
           && ui_list_selected(d) == -1);
    assert(ui_list_set_text(d, 0, "Zero") == 0 && strcmp(ui_list_text(d, 0), "Zero") == 0);
    assert(ui_list_set_data(d, 0, 7) == 0 && ui_list_data(d, 0) == 7);
    assert(ui_list_show(d, 4) == 0);
    assert(ui_list_insert(d, 0, "New", 1) == 0 && ui_list_count(d) == 6);
    assert(ui_list_remove(d, 0) == 0 && ui_list_count(d) == 5);
    assert(changes == 0);   // silent
    // The width follows the widest item while automatic.
    assert(ui_list_add(d, "A very long item indeed, really", 0) == 5);
    ui_widget_rect(d, NULL, NULL, &w, NULL);
    assert(w == 31 * 7 + 6 + UI_SCROLL_SIZE);
    assert(ui_list_clear(d) == 0 && ui_list_count(d) == 0);
    ui_widget_rect(d, NULL, NULL, &w, NULL);
    assert(w == 92);
    quiet(true);
    errno = 0;
    assert(ui_widget_set_text(d, "x") == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_dropdown_set_rows(d, 0) == -1 && errno == EINVAL);
    assert(ui_dropdown_set_rows(d, 33) == -1 && errno == EINVAL);
    ui_widget *b = ui_button_new(win, 10, 100, 0, 0, "b");
    errno = 0;
    assert(ui_dropdown_open(b, true) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_list_add(b, "x", 0) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_list_count(b) == -1 && errno == EINVAL);
    quiet(false);
    assert(ui_dropdown_set_rows(d, 1) == 0 && ui_dropdown_set_rows(d, 32) == 0);
    teardown();
}

static void test_closed_keys(void)
{
    ui_window *win;
    ui_widget *d = setup(&win, 3);
    ui_widget *b = ui_button_new(win, 10, 100, 0, 0, "OK");
    assert(ui_on(b, UI_CLICKED, on_click, NULL) == 0);
    assert(ui_window_set_default(win, b) == 0);
    assert(ui_dispatch() == 0);
    assert(ui_widget_focus(d) == 0);
    key(1, HID_UP, 0);   // none selected: Up does nothing
    assert(ui_list_selected(d) == -1 && changes == 0);
    key(1, HID_DOWN, 0);   // none selected: Down picks the first
    assert(ui_list_selected(d) == 0 && changes == 1);
    key(1, HID_DOWN, 0);
    key(1, HID_DOWN, 0);
    assert(ui_list_selected(d) == 2 && changes == 3);
    key(1, HID_DOWN, 0);   // not past the end
    assert(ui_list_selected(d) == 2 && changes == 3);
    key(1, HID_HOME, 0);
    assert(ui_list_selected(d) == 0 && changes == 4);
    key(1, HID_UP, 0);
    assert(ui_list_selected(d) == 0 && changes == 4);
    key(1, HID_END, 0);
    assert(ui_list_selected(d) == 2 && changes == 5);
    key(1, HID_END, 0);
    assert(changes == 5);
    assert(!ui_dropdown_is_open(d));
    // Open with Alt+Down, F4, Space.
    key(1, HID_DOWN, UI_MOD_ALT);
    assert(ui_dropdown_is_open(d) && fake_count("popup 2 ") == 1);
    assert(ui_dropdown_open(d, false) == 0 && !ui_dropdown_is_open(d));
    key(1, HID_F4, 0);
    assert(ui_dropdown_is_open(d));
    ui_dropdown_open(d, false);
    key(1, HID_SPACE, 0);
    assert(ui_dropdown_is_open(d));
    ui_dropdown_open(d, false);
    assert(changes == 5);
    // Enter reaches the default button while closed.
    key(1, HID_ENTER, 0);
    assert(clicks == 1);
    teardown();
}

// ---- Popups ---------------------------------------------------------------------------

// How many times the fake was told to destroy window id.
static int destroyed(int id)
{
    char line[32];
    int n = 0;
    snprintf(line, sizeof line, "destroy %d\n", id);
    for (const char *p = fake_log(); (p = strstr(p, line)) != NULL; p++)
        n += p == fake_log() || p[-1] == '\n';
    return n;
}

static void test_popup_core(void)
{
    ui_window *win;
    ui_widget *d = setup(&win, 5);
    fake_clear();
    assert(ui_dropdown_open(d, true) == 0);
    assert(ui_dispatch() == 0);
    int p = last_popup();
    assert(fake_count("popup 2 60,70 92x84 bg15") == 1 && p == 2);   // from the window's GEOMETRY
    assert(fake_count("batch 2") >= 1);
    assert(ui_dropdown_open(d, true) == 0 && fake_count("popup ") == 1);   // already open
    // Closing by the program is silent and destroys the popup.
    assert(ui_dropdown_open(d, false) == 0);
    assert(destroyed(p) == 1 && !ui_dropdown_is_open(d));
    // A press outside, from the WM.
    ui_dropdown_open(d, true);
    p = last_popup();
    wm_event_for(WM_EV_POPUP_OUTSIDE, p);
    assert(!ui_dropdown_is_open(d) && destroyed(p) == 1 && changes == 0);
    // The owner window losing the keyboard.
    ui_dropdown_open(d, true);
    p = last_popup();
    focus_event(1, false);
    assert(!ui_dropdown_is_open(d) && destroyed(p) == 1);
    // Moving, resizing, minimizing, LOST.
    ui_dropdown_open(d, true);
    fake_geometry(1, 60, 40, 300, 200);
    assert(ui_dispatch() == 0 && !ui_dropdown_is_open(d));
    ui_dropdown_open(d, true);
    fake_geometry(1, 60, 40, 320, 200);
    assert(ui_dispatch() == 0 && !ui_dropdown_is_open(d));
    ui_dropdown_open(d, true);
    fake_geometry(1, 60, 40, 320, 200);   // same: stays open
    assert(ui_dispatch() == 0 && ui_dropdown_is_open(d));
    wm_event_for(WM_EV_STATE, 1);
    assert(!ui_dropdown_is_open(d));
    ui_dropdown_open(d, true);
    wm_event_for(WM_EV_LOST, 0);
    assert(!ui_dropdown_is_open(d));
    // Hidden, disabled.
    ui_dropdown_open(d, true);
    p = last_popup();
    assert(ui_widget_show(d, false) == 0 && !ui_dropdown_is_open(d) && destroyed(p) == 1);
    assert(ui_widget_show(d, true) == 0);
    ui_dropdown_open(d, true);
    assert(ui_widget_enable(d, false) == 0 && !ui_dropdown_is_open(d));
    assert(ui_widget_enable(d, true) == 0);
    // The owner's parent hidden.
    ui_widget *panel = ui_widget_new(win, ui_default_proc, 0, 120, 100, 50, 0);
    ui_widget *d2 = ui_dropdown_new(panel, 5, 5, 0, 0);
    ui_list_add(d2, "a", 0);
    ui_dropdown_open(d2, true);
    assert(ui_dropdown_is_open(d2));
    assert(ui_widget_show(panel, false) == 0 && !ui_dropdown_is_open(d2));
    ui_widget_show(panel, true);
    // One popup per window: a second closes the first.
    ui_dropdown_open(d, true);
    p = last_popup();
    assert(ui_dropdown_is_open(d));
    ui_dropdown_open(d2, true);
    assert(ui_dropdown_is_open(d2) && !ui_dropdown_is_open(d) && destroyed(p) == 1);
    ui_dropdown_open(d2, false);
    assert(changes == 0);
    // Destroyed while open: the popup goes.
    ui_dropdown_open(d, true);
    p = last_popup();
    assert(ui_widget_destroy(d) == 0);
    assert(destroyed(p) == 1);
    // The window destroyed while open.
    ui_dropdown_open(d2, true);
    p = last_popup();
    assert(ui_widget_destroy(win) == 0);
    assert(destroyed(1) == 1 && destroyed(p) == 1 && ui__live_windows() == 0);
    teardown();
}

// ---- Placement ---------------------------------------------------------------------------

static void test_placement(void)
{
    ui_window *win;
    ui_widget *d = setup(&win, 5);
    // Below, rows = count.
    fake_clear();
    ui_dropdown_open(d, true);
    assert(fake_count("popup 2 60,70 92x84") == 1);
    ui_dropdown_open(d, false);
    // The rows setting caps the height; a scrollbar then widens the list.
    for (int i = 5; i < 12; i++)
        ui_list_add(d, "Item", 0);
    ui_dropdown_set_rows(d, 4);
    fake_clear();
    ui_dropdown_open(d, true);
    assert(fake_count("popup 3 60,70 92x68") == 1);   // widest 42 + 8 + 16 = 66: the box's 92 wins
    ui_dropdown_open(d, false);
    teardown();

    // Above when the bottom of the screen is too close.
    d = setup(&win, 5);
    fake_geometry(1, 50, 400, 300, 200);
    assert(ui_dispatch() == 0);
    fake_clear();
    ui_dropdown_open(d, true);
    assert(fake_count("popup 2 60,326 92x84") == 1);
    teardown();

    // Neither fits: the larger side, fewer rows.
    d = setup(&win, 5);
    fake_set_screen(640, 100);
    fake_clear();
    ui_dropdown_open(d, true);
    assert(fake_count("popup 2 60,14 92x36") == 1);   // 50 above: 2 rows of 16 + 4
    teardown();

    // x moved left to stay on screen.
    d = setup(&win, 5);
    fake_geometry(1, 560, 40, 300, 200);   // box at 570..662, screen 640
    assert(ui_dispatch() == 0);
    fake_clear();
    ui_dropdown_open(d, true);
    assert(fake_count("popup 2 548,70 92x84") == 1);
    teardown();

    // A wide item widens the list past the box.
    d = setup(&win, 2);
    ui_list_add(d, "An item far wider than the box is", 0);   // 33 cells
    fake_clear();
    ui_dropdown_open(d, true);
    assert(fake_count("popup 2 60,70 253x52") == 1);   // the auto-sized box grew with the item
    teardown();

    // No items: it doesn't open.
    d = setup(&win, 0);
    assert(ui_dropdown_open(d, true) == 0 && !ui_dropdown_is_open(d));
    key(1, HID_SPACE, 0);
    assert(!ui_dropdown_is_open(d) && fake_count("popup ") == 0);
    teardown();
}

// ---- Picking --------------------------------------------------------------------------------

static void test_click_row(void)
{
    ui_window *win;
    ui_widget *d = setup(&win, 5);
    press(1, 15, 15);   // on the box
    assert(ui_dropdown_is_open(d));
    release(1, 15, 15);   // released on the box: stays open
    assert(ui_dropdown_is_open(d) && changes == 0);
    // A click on row 2 of the popup.
    press(2, 20, 2 + 16 * 2 + 3);
    release(2, 20, 2 + 16 * 2 + 3);
    assert(!ui_dropdown_is_open(d) && ui_list_selected(d) == 2 && changes == 1);
    assert(fake_count("destroy 2") == 1);
    // The same row again: no change.
    ui_dropdown_open(d, true);
    assert(ui_dispatch() == 0);
    press(3, 20, 2 + 16 * 2 + 3);
    release(3, 20, 2 + 16 * 2 + 3);
    assert(!ui_dropdown_is_open(d) && ui_list_selected(d) == 2 && changes == 1);
    // A release on the list's margin picks nothing.
    ui_dropdown_open(d, true);
    press(4, 20, 1);
    release(4, 20, 1);
    assert(ui_dropdown_is_open(d) && changes == 1);
    teardown();
}

static void test_drag_pick(void)
{
    ui_window *win;
    ui_widget *d = setup(&win, 5);
    // Press on the box, drag into the popup, release over row 3.
    press(1, 15, 15);
    assert(ui_dropdown_is_open(d));
    // Row 3 is at screen y 70 + 2 + 16 * 3 + 3 = 123, window y 83 (window at 50,40).
    move(1, 20, 83);
    release(1, 20, 83);
    assert(!ui_dropdown_is_open(d) && ui_list_selected(d) == 3 && changes == 1);
    // Drag out of everything and release: stays open.
    press(1, 15, 15);
    assert(ui_dropdown_is_open(d));
    move(1, 250, 150);
    release(1, 250, 150);
    assert(ui_dropdown_is_open(d) && ui_list_selected(d) == 3 && changes == 1);
    teardown();
}

static void test_keys_open(void)
{
    ui_window *win;
    ui_widget *d = setup(&win, 5);
    ui_widget *b = ui_button_new(win, 10, 100, 0, 0, "OK");
    ui_on(b, UI_CLICKED, on_click, NULL);
    ui_window_set_default(win, b);
    ui_window_set_cancel(win, b);
    assert(ui_dispatch() == 0);
    ui_widget_focus(d);
    ui_list_select(d, 1, true);
    key(1, HID_SPACE, 0);
    assert(ui_dropdown_is_open(d));
    key(1, HID_DOWN, 0);
    key(1, HID_DOWN, 0);
    key(1, HID_UP, 0);
    assert(ui_list_selected(d) == 1 && changes == 0);   // only the highlight moved
    key(1, HID_ENTER, 0);   // picks row 2, does not click the default button
    assert(!ui_dropdown_is_open(d) && ui_list_selected(d) == 2 && changes == 1 && clicks == 0);
    // Esc closes with no change and doesn't reach the cancel button.
    key(1, HID_SPACE, 0);
    key(1, HID_END, 0);
    key(1, HID_ESC, 0);
    assert(!ui_dropdown_is_open(d) && ui_list_selected(d) == 2 && changes == 1 && clicks == 0);
    // F4 picks; Alt+Up picks.
    key(1, HID_SPACE, 0);
    key(1, HID_END, 0);
    key(1, HID_F4, 0);
    assert(!ui_dropdown_is_open(d) && ui_list_selected(d) == 4 && changes == 2);
    key(1, HID_SPACE, 0);
    key(1, HID_HOME, 0);
    key(1, HID_UP, UI_MOD_ALT);
    assert(!ui_dropdown_is_open(d) && ui_list_selected(d) == 0 && changes == 3);
    // Tab closes without a change and moves the focus on.
    key(1, HID_SPACE, 0);
    key(1, HID_END, 0);
    key(1, HID_TAB, 0);
    assert(!ui_dropdown_is_open(d) && ui_list_selected(d) == 0 && changes == 3);
    assert(win->win->focus == b && clicks == 0);
    // A press outside: no change.
    ui_dropdown_open(d, true);
    key(1, HID_END, 0);
    wm_event_for(WM_EV_POPUP_OUTSIDE, last_popup());
    assert(!ui_dropdown_is_open(d) && ui_list_selected(d) == 0 && changes == 3);
    teardown();
}

// ---- The store changing while open --------------------------------------------------------

static void test_store_changes(void)
{
    ui_window *win;
    ui_widget *d = setup(&win, 5);
    ui_dropdown_open(d, true);
    key(1, HID_END, 0);   // the highlight on the last row
    assert(ui_list_remove(d, 4) == 0 && ui_dispatch() == 0);
    assert(ui_dropdown_is_open(d));
    key(1, HID_ENTER, 0);   // picks what is highlighted now: row 3
    assert(ui_list_selected(d) == 3 && changes == 1);
    ui_dropdown_open(d, true);
    assert(ui_list_clear(d) == 0 && ui_dispatch() == 0);
    key(1, HID_DOWN, 0);
    key(1, HID_ENTER, 0);
    assert(!ui_dropdown_is_open(d) && changes == 1);
    teardown();
}

// A disabled drop-down takes no input.
static void test_disabled(void)
{
    ui_window *win;
    ui_widget *d = setup(&win, 3);
    assert(ui_widget_enable(d, false) == 0);
    press(1, 15, 15);
    release(1, 15, 15);
    assert(!ui_dropdown_is_open(d));
    quiet(true);
    assert(ui_dropdown_open(d, true) == -1);
    quiet(false);
    teardown();
}

// ---- A drop-down in a dialog that ui_dialog_run is running (16.30) ---------------

static ui_widget *dlg_dd;
static ui_window *dlg_win;
static int dlg_id;

static void dlg_open_it(int id, void *user)
{
    (void)id, (void)user;
    // The click on the box (the dialog's window is `dlg_id`, at 10,10 inside).
    fake_press(dlg_id, UI_BUTTON_LEFT, 15, 15, true);
    fake_press(dlg_id, UI_BUTTON_LEFT, 15, 15, false);
}

static void dlg_pick_row(int id, void *user)
{
    (void)id, (void)user;
    assert(ui_dropdown_is_open(dlg_dd));
    int p = last_popup();
    fake_press(p, UI_BUTTON_LEFT, 20, 2 + 16 * 2 + 3, true);
    fake_press(p, UI_BUTTON_LEFT, 20, 2 + 16 * 2 + 3, false);
}

static void dlg_end(int id, void *user)
{
    (void)id, (void)user;
    assert(!ui_dropdown_is_open(dlg_dd) && ui_list_selected(dlg_dd) == 2);
    assert(ui_dialog_end(dlg_win, UI_ID_OK) == 0);
}

static void test_in_dialog(void)
{
    ui_window *owner;
    ui_widget *unused = setup(&owner, 1);
    (void)unused;
    dlg_win = ui_dialog_new(owner, "Settings", 200, 100, 0);
    assert(dlg_win != NULL);
    dlg_id = 2;
    fake_geometry(dlg_id, 80, 70, 200, 100);
    dlg_dd = ui_dropdown_new(dlg_win, 10, 10, 0, 0);
    for (int i = 0; i < 5; i++) {
        char text[16];
        snprintf(text, sizeof text, "Item %d", i);
        assert(ui_list_add(dlg_dd, text, i) == i);
    }
    assert(ui_dispatch() == 0);
    ui_timer(10, false, dlg_open_it, NULL);
    ui_timer(60, false, dlg_pick_row, NULL);
    ui_timer(110, false, dlg_end, NULL);
    assert(ui_dialog_run(dlg_win) == UI_ID_OK);
    teardown();
}

int main(void)
{
    test_in_dialog();
    test_api();
    test_closed_keys();
    test_popup_core();
    test_placement();
    test_click_row();
    test_drag_pick();
    test_keys_open();
    test_store_changes();
    test_disabled();
    printf("test_ui_dropdown: all passed\n");
    return 0;
}
