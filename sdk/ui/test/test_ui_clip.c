// Host tests for the clipboard in the widget library (sdk/ui, task 9.2.13):
// ui_clip_*, the text field's and area's cut/copy/paste keys, paste
// filtering and limits, password and read-only modes, the built-in
// right-click menu, ui_widget_edit and ui_window_focused. Against the fake
// window manager, whose clipboard is a string. Run with `make test` in kernel/.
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

#define HID_C 0x06
#define HID_V 0x19
#define HID_X 0x1B
#define HID_INSERT 0x49
#define HID_DELETE 0x4C
#define HID_END 0x4D
#define HID_CHAR 0x10   // any key with a character

static int changes, menus, contexts;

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

static void on_event(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)arg;
    (void)user;
    if (event == UI_CHANGED)
        changes++;
    else if (event == UI_MENU)
        menus++;
    else if (event == UI_CONTEXT)
        contexts++;
}

static void key(int hid, uint32_t ch, unsigned mods)
{
    fake_key(1, hid, ch, mods, true);
    assert(ui_dispatch() == 0);
    fake_key(1, hid, ch, mods, false);
    assert(ui_dispatch() == 0);
}

static void ctrl(int hid, char ch)
{
    key(hid, (uint32_t)ch, UI_MOD_CTRL);
}

static void text_is(ui_widget *w, const char *t)
{
    if (strcmp(ui_widget_text(w), t) != 0) {
        fprintf(stderr, "text \"%s\", want \"%s\"\n", ui_widget_text(w), t);
        assert(false);
    }
}

static void clip_is(const char *t)
{
    if (strcmp(fake_clip(), t) != 0) {
        fprintf(stderr, "clipboard \"%s\", want \"%s\"\n", fake_clip(), t);
        assert(false);
    }
}

// A window with a field at (10, 10) and an area at (10, 40), the window
// with the keyboard and w (one of them) focused, holding text.
static ui_window *win;
static ui_widget *field, *area;

static void setup(bool use_area, const char *text)
{
    fake_reset();
    assert(ui_init() == 0);
    win = ui_window_new("C", 300, 200, 0);
    field = ui_field_new(win, 10, 10, 100, 0);
    area = ui_area_new(win, 10, 40, 200, 100, 0);
    assert(field != NULL && area != NULL);
    ui_widget *w = use_area ? area : field;
    assert(ui_widget_set_text(w, text) == 0);
    ui_on(w, UI_CHANGED, on_event, NULL);
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_dispatch() == 0);
    assert(ui_widget_focus(w) == 0);
    changes = menus = contexts = 0;
}

static void select_(ui_widget *w, size_t a, size_t b)
{
    if (w == field)
        assert(ui_field_select(w, a, b) == 0);
    else
        assert(ui_area_select(w, a, b) == 0);
}

static void sel_is(ui_widget *w, size_t a, size_t b)
{
    size_t s, e;
    assert((w == field ? ui_field_selection(w, &s, &e) : ui_area_selection(w, &s, &e)) == 0);
    assert(s == a && e == b);
}

static void test_clip_text(void)
{
    setup(false, "");
    assert(ui_clip_set_text("héllo", 6) == 0);
    clip_is("héllo");
    char *t = ui_clip_text();
    assert(t != NULL && strcmp(t, "héllo") == 0);
    free(t);
    assert(ui_clip_set_text(NULL, 0) == 0);   // empties it
    t = ui_clip_text();
    assert(t != NULL && strcmp(t, "") == 0);
    free(t);
    fake_clip_put(7, "not text");   // another type reads as empty
    t = ui_clip_text();
    assert(t != NULL && strcmp(t, "") == 0);
    free(t);
    quiet(true);
    assert(ui_clip_set_text(NULL, 3) == -1 && errno == EINVAL);
    fake_clip_fail(EIO);
    assert(ui_clip_text() == NULL && errno == EIO);
    fake_clip_fail(EFBIG);
    assert(ui_clip_set_text("x", 1) == -1 && errno == EFBIG);
    quiet(false);
    ui_exit();
}

// Ctrl+C, Ctrl+X, Ctrl+V; then the same with Ctrl+Ins, Shift+Del, Shift+Ins.
static void field_keys(int copy_hid, unsigned copy_mods, int cut_hid, unsigned cut_mods,
                       int paste_hid, unsigned paste_mods)
{
    setup(false, "abcd");
    fake_clip_put(0, "old");
    select_(field, 1, 3);
    key(copy_hid, 0, copy_mods);
    clip_is("bc");
    text_is(field, "abcd");
    assert(changes == 0);
    key(cut_hid, 0, cut_mods);
    text_is(field, "ad");
    assert(changes == 1);
    sel_is(field, 1, 1);
    key(HID_END, 0, 0);
    key(paste_hid, 0, paste_mods);
    text_is(field, "adbc");
    sel_is(field, 4, 4);
    assert(changes == 2);
    ui_exit();
}

static void test_field_keys(void)
{
    field_keys(HID_C, UI_MOD_CTRL, HID_X, UI_MOD_CTRL, HID_V, UI_MOD_CTRL);
    field_keys(HID_INSERT, UI_MOD_CTRL, HID_DELETE, UI_MOD_SHIFT, HID_INSERT, UI_MOD_SHIFT);

    // Shift+Del with no selection does nothing (not a Delete); copy with
    // none keeps the clipboard.
    setup(false, "abcd");
    fake_clip_put(0, "kept");
    select_(field, 1, 1);
    key(HID_DELETE, 0, UI_MOD_SHIFT);
    text_is(field, "abcd");
    ctrl(HID_C, 'c');
    ctrl(HID_X, 'x');
    clip_is("kept");
    assert(changes == 0);
    assert(ui_widget_edit(field, UI_EDIT_COPY) == 0);
    assert(ui_widget_edit(field, UI_EDIT_CUT) == 0);
    // Ctrl+C and Ctrl+V with their characters don't type them.
    ctrl(HID_V, 'v');
    text_is(field, "akeptbcd");
    ctrl(HID_C, 'c');
    text_is(field, "akeptbcd");
    ui_exit();
}

static void test_paste_rules(void)
{
    // A paste replaces the selection.
    setup(false, "abcd");
    fake_clip_put(0, "XY");
    select_(field, 1, 3);
    assert(ui_widget_edit(field, UI_EDIT_PASTE) == 1);
    text_is(field, "aXYd");
    sel_is(field, 3, 3);
    assert(changes == 1);
    ui_exit();

    // Filtering: the field turns line breaks into spaces, drops other controls.
    setup(false, "");
    fake_clip_put(0, "a\r\nb\nc\rd\te\x01");
    assert(ui_widget_edit(field, UI_EDIT_PASTE) == 1);
    text_is(field, "a b c de");
    ui_exit();
    // The area keeps them as '\n', and tabs.
    setup(true, "");
    fake_clip_put(0, "a\r\nb\nc\rd\te\x01");
    assert(ui_widget_edit(area, UI_EDIT_PASTE) == 1);
    text_is(area, "a\nb\nc\nd\te");
    assert(changes == 1);
    ui_exit();

    // Past the limit: what fits, cut at a whole code point.
    setup(false, "abc");
    assert(ui_field_set_max_length(field, 5) == 0);
    key(HID_END, 0, 0);
    fake_clip_put(0, "dé");
    assert(ui_widget_edit(field, UI_EDIT_PASTE) == 1);
    text_is(field, "abcd");
    assert(ui_widget_set_text(field, "ab") == 0);
    assert(ui_widget_edit(field, UI_EDIT_PASTE) == 1);
    text_is(field, "abdé");
    // Nothing fits: nothing changes.
    changes = 0;
    assert(ui_widget_edit(field, UI_EDIT_PASTE) == 0);
    text_is(field, "abdé");
    assert(changes == 0);
    ui_exit();

    // An empty clipboard: nothing changes, no UI_CHANGED.
    setup(false, "abcd");
    select_(field, 1, 3);
    assert(ui_widget_edit(field, UI_EDIT_PASTE) == 0);
    text_is(field, "abcd");
    sel_is(field, 1, 3);
    assert(changes == 0);

    // A clipboard error: -1, logged, the text unchanged.
    fake_clip_put(0, "zz");
    fake_clip_fail(EIO);
    quiet(true);
    assert(ui_widget_edit(field, UI_EDIT_PASTE) == -1 && errno == EIO);
    fake_clip_fail(EIO);
    assert(ui_widget_edit(field, UI_EDIT_CUT) == -1 && errno == EIO);
    quiet(false);
    text_is(field, "abcd");
    assert(changes == 0);
    ui_exit();
}

static void test_modes(void)
{
    // Password: no copy or cut out of it; paste works.
    setup(false, "secret");
    assert(ui_field_set_password(field, true) == 0);
    fake_clip_put(0, "clip");
    select_(field, 0, 6);
    assert(ui_widget_edit(field, UI_EDIT_COPY) == 0);
    assert(ui_widget_edit(field, UI_EDIT_CUT) == 0);
    ctrl(HID_C, 'c');
    clip_is("clip");
    text_is(field, "secret");
    assert(ui_widget_edit(field, UI_EDIT_PASTE) == 1);
    text_is(field, "clip");
    ui_exit();

    // Read-only area: copy works; cut and paste do nothing.
    setup(true, "one\ntwo");
    assert(ui_area_set_readonly(area, true) == 0);
    select_(area, 4, 7);
    assert(ui_widget_edit(area, UI_EDIT_COPY) == 1);
    clip_is("two");
    assert(ui_widget_edit(area, UI_EDIT_CUT) == 0);
    assert(ui_widget_edit(area, UI_EDIT_PASTE) == 0);
    ctrl(HID_X, 'x');
    ctrl(HID_V, 'v');
    key(HID_DELETE, 0, UI_MOD_SHIFT);
    text_is(area, "one\ntwo");
    assert(changes == 0);
    assert(ui_widget_edit(area, UI_EDIT_SELECT_ALL) == 1);
    sel_is(area, 0, 7);
    ui_exit();

    // An editable area: cut, then paste at the end.
    setup(true, "one\ntwo");
    select_(area, 0, 4);
    ctrl(HID_X, 'x');
    clip_is("one\n");
    text_is(area, "two");
    ctrl(HID_V, 'v');
    text_is(area, "one\ntwo");
    assert(changes == 2);
    ui_exit();
}

static void popup_done(bool picked, int id)
{
    fake_push(&(wm_event){ .type = WM_EV_MENU_POPUP_DONE,
                           .popup_done = { .window = 1, .picked = picked, .id = (uint16_t)id } });
    assert(ui_dispatch() == 0);
}

static void right_press(int x, int y)
{
    fake_press(1, UI_BUTTON_RIGHT, x, y, true);
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_RIGHT, x, y, false);
    assert(ui_dispatch() == 0);
}

static void test_context_menu(void)
{
    // No selection: Cut and Copy disabled; Paste (id 3) pastes.
    setup(false, "abcd");
    ui_on(field, UI_MENU, on_event, NULL);
    select_(field, 4, 4);
    fake_clip_put(0, "XY");
    fake_clear();
    right_press(20, 15);
    assert(fake_count("menu popup 1 20,15 7") == 1);
    assert(fake_count("menu item 1 f0x2 \"Cut\"") == 1);
    assert(fake_count("menu item 2 f0x2 \"Copy\"") == 1);
    assert(fake_count("menu item 3 f0x0 \"Paste\"") == 1);
    assert(fake_count("menu item 0 f0x1 \"\"") == 2);
    assert(fake_count("menu item 4 f0x0 \"Select All\"") == 1);
    assert(fake_count("menu item 5 f0x2 \"Undo\"") == 1);   // nothing to undo yet
    popup_done(true, 3);
    text_is(field, "abcdXY");
    assert(changes == 1 && menus == 0);   // the field took it: no UI_MENU
    // With a selection, all enabled; Copy picked.
    select_(field, 0, 2);
    fake_clear();
    right_press(20, 15);
    assert(fake_count("menu item 1 f0x0 \"Cut\"") == 1);
    assert(fake_count("menu item 2 f0x0 \"Copy\"") == 1);
    popup_done(true, 2);
    clip_is("ab");
    // Dismissed: nothing.
    right_press(20, 15);
    popup_done(false, 0);
    text_is(field, "abcdXY");
    // A pick of a menu the program opened on the field reaches UI_MENU.
    wm_menu_item mine[] = { { .id = 3, .label = "Mine" } };
    assert(ui_popup_menu(field, 0, 0, mine, 1) == 0);
    popup_done(true, 3);
    assert(menus == 1);
    text_is(field, "abcdXY");
    // Password: Cut and Copy disabled even with a selection.
    assert(ui_field_set_password(field, true) == 0);
    select_(field, 0, 2);
    fake_clear();
    right_press(20, 15);
    assert(fake_count("menu item 1 f0x2 \"Cut\"") == 1);
    assert(fake_count("menu item 2 f0x2 \"Copy\"") == 1);
    popup_done(false, 0);
    ui_exit();

    // Read-only area with a selection: Cut and Paste disabled, Copy not.
    setup(true, "one\ntwo");
    assert(ui_area_set_readonly(area, true) == 0);
    select_(area, 0, 3);
    fake_clear();
    right_press(30, 50);
    assert(fake_count("menu popup 1 30,50 7") == 1);
    assert(fake_count("menu item 1 f0x2 \"Cut\"") == 1);
    assert(fake_count("menu item 2 f0x0 \"Copy\"") == 1);
    assert(fake_count("menu item 3 f0x2 \"Paste\"") == 1);
    popup_done(true, 2);
    clip_is("one");
    ui_exit();

    // An unfocused area gets the focus from the right press.
    setup(false, "abc");
    ui_widget_set_text(area, "text");
    right_press(30, 50);
    assert(ui_window_focused(win) == area);
    popup_done(true, 4);   // Select All
    sel_is(area, 0, 4);
    ui_exit();

    // A program's UI_CONTEXT callback wins: no built-in menu.
    setup(false, "abcd");
    ui_on(field, UI_CONTEXT, on_event, NULL);
    fake_clear();
    right_press(20, 15);
    assert(contexts == 1 && fake_count("menu popup") == 0);
    ui_exit();
}

static void test_edit_and_focused(void)
{
    fake_reset();
    assert(ui_init() == 0);
    win = ui_window_new("C", 300, 200, 0);
    ui_widget *label = ui_label_new(win, 10, 100, 0, 0, "label");
    assert(ui_window_focused(win) == NULL);
    field = ui_field_new(win, 10, 10, 100, 0);
    assert(ui_widget_focus(field) == 0);
    assert(ui_window_focused(win) == field);
    assert(ui_widget_edit(label, UI_EDIT_COPY) == 0);
    assert(ui_widget_edit(label, UI_EDIT_PASTE) == 0);
    quiet(true);
    assert(ui_widget_edit(field, (ui_edit_cmd)9) == -1 && errno == EINVAL);
    assert(ui_widget_edit(NULL, UI_EDIT_COPY) == -1 && errno == EINVAL);
    assert(ui_window_focused(label) == NULL && errno == EINVAL);
    quiet(false);
    assert(ui_widget_set_text(field, "hi") == 0);
    assert(ui_widget_edit(field, UI_EDIT_SELECT_ALL) == 1);
    sel_is(field, 0, 2);
    assert(ui_widget_edit(field, UI_EDIT_COPY) == 1);
    clip_is("hi");
    ui_exit();
}

int main(void)
{
    test_clip_text();
    test_field_keys();
    test_paste_rules();
    test_modes();
    test_context_menu();
    test_edit_and_focused();
    printf("test_ui_clip: all passed\n");
    return 0;
}
