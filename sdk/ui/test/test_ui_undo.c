// Host tests for undo and the text area additions (sdk/ui, task 9.4d1): the
// pure history (ui_undo.c through ui_edit), the field's and area's undo and
// redo, ui_widget_can_edit, ui_area_replace, ui_area_set_wrap and
// UI_AREA_CURSOR. Against the fake window manager. Run with `make test`.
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

#define HID_A 0x04
#define HID_V 0x19
#define HID_Y 0x1C
#define HID_Z 0x1D
#define HID_ENTER 0x28
#define HID_BACKSPACE 0x2A
#define HID_DELETE 0x4C
#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define HID_CHAR 0x10

static int changes, cursors;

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
    else if (event == UI_AREA_CURSOR)
        cursors++;
}

static void key(int hid, uint32_t ch, unsigned mods)
{
    fake_key(1, hid, ch, mods, true);
    assert(ui_dispatch() == 0);
    fake_key(1, hid, ch, mods, false);
    assert(ui_dispatch() == 0);
}

static void typed(const char *s)
{
    for (; *s != '\0'; s++) {
        fake_key(1, HID_CHAR, (unsigned char)*s, 0, true);
        assert(ui_dispatch() == 0);
    }
}

static void undo(void) { key(HID_Z, 'z', UI_MOD_CTRL); }
static void redo(void) { key(HID_Y, 'y', UI_MOD_CTRL); }

static void text_is(ui_widget *w, const char *t)
{
    if (strcmp(ui_widget_text(w), t) != 0) {
        fprintf(stderr, "text \"%s\", want \"%s\"\n", ui_widget_text(w), t);
        assert(false);
    }
}

static ui_window *win;
static ui_widget *field, *area;

// A window with a field and an area, the window with the keyboard, the
// field or the area focused, holding text.
static ui_widget *setup(bool use_area, const char *text)
{
    fake_reset();
    assert(ui_init() == 0);
    win = ui_window_new("U", 300, 200, 0);
    field = ui_field_new(win, 10, 10, 100, 0);
    area = ui_area_new(win, 10, 40, 200, 100, 0);
    assert(field != NULL && area != NULL);
    ui_widget *w = use_area ? area : field;
    assert(ui_widget_set_text(w, text) == 0);
    ui_on(w, UI_CHANGED, on_event, NULL);
    ui_on(w, UI_AREA_CURSOR, on_event, NULL);
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_dispatch() == 0);
    assert(ui_widget_focus(w) == 0);
    changes = cursors = 0;
    return w;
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

static bool can(ui_widget *w, ui_edit_cmd c)
{
    int r = ui_widget_can_edit(w, c);
    assert(r == 0 || r == 1);
    return r;
}

// ---- The pure history ------------------------------------------------------------

static void test_history_runs(void)
{
    ui_edit e = { .max = 0 };
    for (const char *p = "hello"; *p; p++) {
        char c[2] = { *p, 0 };
        assert(ui__edit_type(&e, c) == 0);
    }
    assert(e.undo.n == 1);
    for (const char *p = " world"; *p; p++) {
        char c[2] = { *p, 0 };
        assert(ui__edit_type(&e, c) == 0);
    }
    assert(e.undo.n == 2);   // the blank started a new step
    bool ch;
    assert(ui__edit_undo(&e, &ch) == 0 && ch);
    assert(strcmp(ui__edit_str(&e), "hello") == 0 && e.cur == 5);
    assert(ui__edit_undo(&e, &ch) == 0 && ch);
    assert(strcmp(ui__edit_str(&e), "") == 0);
    assert(ui__edit_undo(&e, &ch) == 0 && !ch);
    assert(ui__edit_redo(&e, &ch) == 0 && ch);
    assert(strcmp(ui__edit_str(&e), "hello") == 0 && e.cur == 5);
    // A new edit after an undo drops the redo.
    ui__edit_move(&e, 5, false);
    assert(ui__edit_type(&e, "!") == 0);
    assert(!ui__edit_can_redo(&e));
    ui__edit_free(&e);
    free(e.text);
}

static void test_history_deletes(void)
{
    ui_edit e = { .max = 0 };
    assert(ui__edit_set(&e, "abcdefgh") == 0);
    ui__edit_move(&e, 4, false);
    bool ch;
    for (int i = 0; i < 3; i++)
        assert(ui__edit_delete(&e, -1, false, &ch) == 0 && ch);   // Backspace x3
    for (int i = 0; i < 2; i++)
        assert(ui__edit_delete(&e, 1, false, &ch) == 0 && ch);    // Delete x2
    assert(strcmp(ui__edit_str(&e), "agh") == 0);
    assert(e.undo.n == 1);
    assert(ui__edit_undo(&e, &ch) == 0 && ch);
    assert(strcmp(ui__edit_str(&e), "abcdefgh") == 0 && e.cur == 4 && e.anchor == 4);
    // Typing then Backspace: two steps.
    ui__edit_free(&e);
    ui__edit_move(&e, 8, false);
    assert(ui__edit_type(&e, "a") == 0 && ui__edit_type(&e, "b") == 0);
    assert(ui__edit_delete(&e, -1, false, &ch) == 0);
    assert(e.undo.n == 2);
    ui__edit_free(&e);
    free(e.text);
}

static void test_history_cap(void)
{
    ui_edit e = { .max = 0 };
    char *big = malloc(20001);
    memset(big, 'x', 20000);
    big[20000] = '\0';
    for (int i = 0; i < 4; i++)
        assert(ui__edit_insert(&e, big) == 0);   // 4 steps of 20000 bytes
    assert(e.undo.n == 1);                        // only the newest fits (> 32 KB total)
    free(big);
    char *huge = malloc(40001);
    memset(huge, 'y', 40000);
    huge[40000] = '\0';
    assert(ui__edit_insert(&e, huge) == 0);
    assert(e.undo.n == 1);   // kept although bigger than the cap
    bool ch;
    assert(ui__edit_undo(&e, &ch) == 0 && ch);
    assert(ui__edit_len(&e) == 80000);
    free(huge);
    ui__edit_free(&e);
    free(e.text);
}

// ---- Widgets ---------------------------------------------------------------------

static void test_typing_steps(void)
{
    for (int use_area = 0; use_area < 2; use_area++) {
        ui_widget *w = setup(use_area, "");
        typed("hello world");
        text_is(w, "hello world");
        assert(changes == 11);
        undo();
        text_is(w, "hello");
        assert(changes == 12);
        undo();
        text_is(w, "");
        undo();   // nothing: no event
        assert(changes == 13);
        redo();
        text_is(w, "hello");
        sel_is(w, 5, 5);
        redo();
        text_is(w, "hello world");
        assert(!can(w, UI_EDIT_REDO));
        // Alt+Backspace undoes too.
        key(HID_BACKSPACE, 0, UI_MOD_ALT);
        text_is(w, "hello");
        ui_exit();
    }
}

static void test_click_ends_run(void)
{
    ui_widget *w = setup(false, "");
    typed("ab");
    key(HID_LEFT, 0, 0);
    key(HID_RIGHT, 0, 0);
    typed("cd");
    text_is(w, "abcd");
    undo();
    text_is(w, "ab");
    undo();
    text_is(w, "");
    ui_exit();
}

static void test_selection_restored(void)
{
    ui_widget *w = setup(true, "hello world");
    select_(w, 0, 5);
    typed("X");   // typing over a selection: a step of its own
    text_is(w, "X world");
    typed("Y");
    undo();
    text_is(w, "X world");   // Y alone
    undo();
    text_is(w, "hello world");
    sel_is(w, 0, 5);
    // Paste over a selection: one step, the old text selected again.
    fake_clip_put(0, "PASTED");
    select_(w, 6, 11);
    key(HID_V, 'v', UI_MOD_CTRL);
    text_is(w, "hello PASTED");
    undo();
    text_is(w, "hello world");
    sel_is(w, 6, 11);
    redo();
    text_is(w, "hello PASTED");
    sel_is(w, 12, 12);
    ui_exit();
}

static void test_deletes_widget(void)
{
    ui_widget *w = setup(false, "abcdefgh");
    select_(w, 4, 4);
    for (int i = 0; i < 3; i++)
        key(HID_BACKSPACE, 0, 0);
    for (int i = 0; i < 2; i++)
        key(HID_DELETE, 0, 0);
    text_is(w, "agh");
    undo();
    text_is(w, "abcdefgh");
    sel_is(w, 4, 4);
    ui_exit();
}

static void test_clearing(void)
{
    ui_widget *w = setup(true, "");
    typed("abc");
    assert(can(w, UI_EDIT_UNDO));
    assert(ui_widget_set_text(w, "new") == 0);
    assert(!can(w, UI_EDIT_UNDO) && !can(w, UI_EDIT_REDO));
    typed("x");
    assert(can(w, UI_EDIT_UNDO));
    assert(ui_area_append(w, "log") == 0);
    assert(!can(w, UI_EDIT_UNDO));
    typed("y");
    assert(ui_area_set_max_length(w, 2) == 0);   // cuts
    assert(!can(w, UI_EDIT_UNDO));
    ui_exit();
}

static void test_password(void)
{
    ui_widget *w = setup(false, "");
    assert(ui_field_set_password(w, true) == 0);
    typed("secret");
    assert(!can(w, UI_EDIT_UNDO));
    undo();
    text_is(w, "secret");
    assert(!can(w, UI_EDIT_COPY));
    ui_exit();
    // Turning the password mode on drops the history.
    w = setup(false, "");
    typed("abc");
    assert(can(w, UI_EDIT_UNDO));
    assert(ui_field_set_password(w, true) == 0);
    assert(!can(w, UI_EDIT_UNDO));
    ui_exit();
}

static void test_can_edit(void)
{
    ui_widget *w = setup(true, "one two");
    assert(!can(w, UI_EDIT_CUT) && !can(w, UI_EDIT_COPY));
    assert(can(w, UI_EDIT_PASTE) && can(w, UI_EDIT_SELECT_ALL));
    select_(w, 0, 3);
    assert(can(w, UI_EDIT_CUT) && can(w, UI_EDIT_COPY));
    assert(ui_area_set_readonly(w, true) == 0);
    assert(!can(w, UI_EDIT_CUT) && !can(w, UI_EDIT_PASTE) && !can(w, UI_EDIT_UNDO));
    assert(can(w, UI_EDIT_COPY));
    ui_widget *l = ui_label_new(win, 0, 150, 0, 0, "x");
    assert(!can(l, UI_EDIT_COPY) && !can(l, UI_EDIT_PASTE));
    quiet(true);
    assert(ui_widget_can_edit(w, (ui_edit_cmd)99) == -1 && errno == EINVAL);
    assert(ui_widget_can_edit(NULL, UI_EDIT_CUT) == -1);
    assert(ui_widget_edit(w, (ui_edit_cmd)99) == -1 && errno == EINVAL);
    quiet(false);
    ui_exit();
}

static void test_menu_undo(void)
{
    ui_widget *w = setup(false, "");
    fake_clear();
    fake_press(1, UI_BUTTON_RIGHT, 20, 15, true);
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_RIGHT, 20, 15, false);
    assert(ui_dispatch() == 0);
    assert(fake_count("menu item 5 f0x2 \"Undo\"") == 1);   // disabled
    fake_push(&(wm_event){ .type = WM_EV_MENU_POPUP_DONE,
                           .popup_done = { .window = 1, .picked = false, .id = 0 } });
    assert(ui_dispatch() == 0);
    typed("ab");
    fake_clear();
    fake_press(1, UI_BUTTON_RIGHT, 20, 15, true);
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_RIGHT, 20, 15, false);
    assert(ui_dispatch() == 0);
    assert(fake_count("menu item 5 f0x0 \"Undo\"") == 1);
    fake_push(&(wm_event){ .type = WM_EV_MENU_POPUP_DONE,
                           .popup_done = { .window = 1, .picked = true, .id = 5 } });
    assert(ui_dispatch() == 0);
    text_is(w, "");
    ui_exit();
}

static void test_replace(void)
{
    ui_widget *a = setup(true, "hello world");
    assert(ui_area_replace(a, 6, 11, "there") == 0);
    text_is(a, "hello there");
    sel_is(a, 11, 11);
    assert(changes == 0);   // silent
    assert(ui_area_replace(a, 0, 0, ">") == 0);
    text_is(a, ">hello there");
    assert(ui_area_replace(a, 100, 200, "!") == 0);   // clamped: appended
    text_is(a, ">hello there!");
    assert(ui_area_replace(a, 0, 1, "") == 0);
    text_is(a, "hello there!");
    undo();
    text_is(a, ">hello there!");
    undo();
    text_is(a, ">hello there");
    assert(changes == 2);
    quiet(true);
    assert(ui_area_replace(a, 3, 2, "x") == -1 && errno == EINVAL);
    assert(ui_area_replace(a, 0, 1, "\xff") == -1 && errno == EINVAL);
    assert(ui_area_replace(a, 0, 1, NULL) == -1 && errno == EINVAL);
    assert(ui_area_set_max_length(a, 14) == 0);
    assert(ui_area_replace(a, 0, 0, "toolong") == -1 && errno == EFBIG);
    assert(ui_area_replace(field, 0, 0, "x") == -1 && errno == EINVAL);
    quiet(false);
    text_is(a, ">hello there");   // unchanged
    // Code point snapping: byte 1 of "é" moves back.
    assert(ui_widget_set_text(a, "\xc3\xa9x") == 0);
    assert(ui_area_replace(a, 1, 3, "Z") == 0);
    text_is(a, "Z");
    ui_exit();
}

static void test_wrap(void)
{
    ui_widget *a = setup(true, "");
    // 200 px wide: 27 cells with the bar; a 60-char line wraps.
    char line[61];
    memset(line, 'a', 60);
    line[60] = '\0';
    assert(ui_widget_set_text(a, line) == 0);
    select_(a, 10, 20);
    // Wrapped: the line paints in several pieces; unwrapped, in one.
    fake_clear();
    ui_widget_invalidate(a);
    assert(ui_dispatch() == 0);
    assert(fake_count("text 13,57 ") == 1);   // a second row
    assert(ui_area_set_wrap(a, false) == 0);
    text_is(a, line);
    sel_is(a, 10, 20);
    fake_clear();
    ui_widget_invalidate(a);
    assert(ui_dispatch() == 0);
    assert(fake_count("text 13,57 ") == 0);
    assert(ui_area_set_wrap(a, true) == 0);
    text_is(a, line);
    sel_is(a, 10, 20);
    quiet(true);
    assert(ui_area_set_wrap(field, true) == -1 && errno == EINVAL);
    quiet(false);
    ui_exit();
}

static void test_cursor_event(void)
{
    ui_widget *a = setup(true, "abc def");
    select_(a, 3, 3);
    assert(cursors == 0);                       // the program's call: silent
    key(HID_RIGHT, 0, 0);
    assert(cursors == 1);
    key(HID_LEFT, 0, UI_MOD_SHIFT);
    assert(cursors == 2);                       // the selection moved
    key(HID_LEFT, 0, 0);                        // collapses to the left end
    assert(cursors == 3);
    select_(a, 0, 0);
    key(HID_LEFT, 0, 0);                        // at 0: nothing moves
    assert(cursors == 3);
    typed("x");
    assert(cursors == 4 && changes == 1);       // typing moves it: one event
    undo();
    assert(cursors == 5);
    fake_press(1, UI_BUTTON_LEFT, 40, 50, true);
    assert(ui_dispatch() == 0);
    assert(cursors == 6);
    fake_press(1, UI_BUTTON_LEFT, 40, 50, false);
    assert(ui_dispatch() == 0);
    assert(cursors == 6);
    assert(ui_area_replace(a, 0, 1, "q") == 0);
    assert(cursors == 6);
    ui_exit();
}

int main(void)
{
    test_history_runs();
    test_history_deletes();
    test_history_cap();
    test_typing_steps();
    test_click_ends_run();
    test_selection_restored();
    test_deletes_widget();
    test_clearing();
    test_password();
    test_can_edit();
    test_menu_undo();
    test_replace();
    test_wrap();
    test_cursor_event();
    printf("test_ui_undo: all passed\n");
    return 0;
}
