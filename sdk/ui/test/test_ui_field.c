// Host tests for the text field (sdk/ui, task 9.2.5): its buffer logic
// (ui_edit.c, no backend) and the widget against the fake window manager.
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

#define HID_TAB 0x2B
#define HID_ENTER 0x28
#define HID_BACKSPACE 0x2A
#define HID_A 0x04
#define HID_HOME 0x4A
#define HID_DELETE 0x4C
#define HID_END 0x4D
#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define HID_CHAR 0x10   // any key with a character

// ---- ui_edit (pure) ---------------------------------------------------------------

static void edit_is(ui_edit *e, const char *text, size_t cur, size_t anchor)
{
    assert(strcmp(ui__edit_str(e), text) == 0);
    assert(e->cur == cur && e->anchor == anchor);
}

static void test_edit_insert(void)
{
    ui_edit e = { .max = 255 };
    assert(ui__edit_insert(&e, "ab") == 0);
    edit_is(&e, "ab", 2, 2);
    assert(ui__edit_insert(&e, "\xc3\xa7") == 0);   // c-cedilla, 2 bytes
    edit_is(&e, "ab\xc3\xa7", 4, 4);
    ui__edit_move(&e, 1, false);
    assert(ui__edit_insert(&e, "X") == 0);
    edit_is(&e, "aXb\xc3\xa7", 2, 2);
    // Replace a selection.
    ui__edit_select(&e, 0, 3);
    assert(ui__edit_insert(&e, "Z") == 0);
    edit_is(&e, "Z\xc3\xa7", 1, 1);
    free(e.text);
}

static void test_edit_delete(void)
{
    ui_edit e = { .max = 255 };
    bool changed;
    assert(ui__edit_insert(&e, "a\xc3\xa7z") == 0);   // a, c-cedilla, z: 4 bytes
    // Backspace and Delete at the ends change nothing.
    ui__edit_move(&e, 0, false);
    assert(ui__edit_delete(&e, -1, false, &changed) == 0 && !changed);
    ui__edit_move(&e, 4, false);
    assert(ui__edit_delete(&e, 1, false, &changed) == 0 && !changed);
    // Backspace removes a whole multibyte code point.
    ui__edit_move(&e, 3, false);
    assert(ui__edit_delete(&e, -1, false, &changed) == 0 && changed);
    edit_is(&e, "az", 1, 1);
    ui__edit_move(&e, 0, false);
    assert(ui__edit_delete(&e, 1, false, &changed) == 0 && changed);
    edit_is(&e, "z", 0, 0);
    // A selection goes whole, in either direction.
    ui__edit_set(&e, "hello");
    ui__edit_select(&e, 4, 1);
    assert(ui__edit_delete(&e, 1, false, &changed) == 0 && changed);
    edit_is(&e, "ho", 1, 1);
    free(e.text);
}

static void test_edit_words(void)
{
    ui_edit e = { .max = 255 };
    ui__edit_set(&e, "foo  bar_1, \xc3\xa7x.");
    // bytes: foo 0-2, 2 spaces, bar_1 5-9, ", " 10-11, c-cedilla+x 12-14, "." 15
    assert(ui__edit_word_next(&e, 0) == 5);
    assert(ui__edit_word_next(&e, 5) == 12);
    assert(ui__edit_word_next(&e, 12) == 16);   // the non-ASCII word, then "."
    assert(ui__edit_word_next(&e, 16) == 16);
    assert(ui__edit_word_prev(&e, 16) == 12);
    assert(ui__edit_word_prev(&e, 12) == 5);
    assert(ui__edit_word_prev(&e, 5) == 0);
    assert(ui__edit_word_prev(&e, 0) == 0);
    // Ctrl+Backspace / Ctrl+Delete.
    bool changed;
    ui__edit_set(&e, "one two");
    assert(ui__edit_delete(&e, -1, true, &changed) == 0 && changed);
    edit_is(&e, "one ", 4, 4);
    ui__edit_move(&e, 0, false);
    assert(ui__edit_delete(&e, 1, true, &changed) == 0 && changed);
    edit_is(&e, "", 0, 0);
    // One word: password.
    e.one_word = true;
    ui__edit_set(&e, "a b c");
    assert(ui__edit_word_next(&e, 0) == 5 && ui__edit_word_prev(&e, 3) == 0);
    free(e.text);
}

static void word_at_is(ui_edit *e, size_t i, size_t from, size_t to)
{
    size_t a = 99, b = 99;
    ui__edit_word_at(e, i, &a, &b);
    assert(a == from && b == to);
}

static void test_edit_word_at(void)
{
    ui_edit e = { .max = 255 };
    word_at_is(&e, 0, 0, 0);   // empty text
    ui__edit_set(&e, "ab_1  .,x\ny\n\nz");
    // a b _ 1 sp sp . , x \n y \n \n z
    // 0 1 2 3 4  5  6 7 8 9  10 11 12 13
    word_at_is(&e, 0, 0, 4);
    word_at_is(&e, 3, 0, 4);
    word_at_is(&e, 4, 4, 6);    // blanks
    word_at_is(&e, 6, 6, 8);    // punctuation
    word_at_is(&e, 8, 8, 9);
    word_at_is(&e, 9, 8, 9);    // on the '\n': the character before
    word_at_is(&e, 10, 10, 11); // a line of its own: the '\n's not taken
    word_at_is(&e, 12, 12, 12); // an empty line: empty
    word_at_is(&e, 14, 13, 14); // the end: the character before
    word_at_is(&e, 99, 13, 14); // clamped
    ui__edit_set(&e, "x\n");
    word_at_is(&e, 2, 2, 2);    // the end after a '\n'
    ui__edit_set(&e, "a\tb");
    word_at_is(&e, 1, 1, 2);    // a tab is a blank
    // UTF-8 stays whole: "a\xc3\xa7\xc3\xa3o x"
    ui__edit_set(&e, "a\xc3\xa7\xc3\xa3o x");
    word_at_is(&e, 3, 0, 6);
    e.one_word = true;
    word_at_is(&e, 7, 0, 8);
    free(e.text);
}

static void test_edit_max(void)
{
    ui_edit e = { .max = 3 };
    assert(ui__edit_insert(&e, "ab") == 0);
    assert(ui__edit_insert(&e, "c") == 0);
    assert(ui__edit_insert(&e, "d") == ENOSPC);
    edit_is(&e, "abc", 3, 3);
    // A multibyte char that would pass the limit is dropped whole.
    ui__edit_set(&e, "ab");
    assert(ui__edit_insert(&e, "\xc3\xa7") == ENOSPC);
    edit_is(&e, "ab", 2, 2);
    // A selection frees room.
    ui__edit_select(&e, 0, 2);
    assert(ui__edit_insert(&e, "xyz") == 0);
    edit_is(&e, "xyz", 3, 3);
    // set over the limit: refused, text kept.
    assert(ui__edit_set(&e, "abcd") == EINVAL);
    edit_is(&e, "xyz", 3, 3);
    // Lowering the limit cuts at a code point.
    ui__edit_set(&e, "ab\xc3\xa7");   // 4 bytes with max 3? no: set refused
    edit_is(&e, "xyz", 3, 3);
    e.max = 0;
    ui__edit_set(&e, "ab\xc3\xa7");
    assert(ui__edit_set_max(&e, 3) == 0);
    edit_is(&e, "ab", 2, 2);
    assert(ui__edit_set_max(&e, 1) == 0);
    edit_is(&e, "a", 1, 1);
    free(e.text);
}

// ---- The widget ------------------------------------------------------------------------

static void start(void)
{
    fake_reset();
    assert(ui_init() == 0);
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

static int changes, activates, clicks;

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
}

static void with_keyboard(void)
{
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_dispatch() == 0);
}

static void key(int hid, unsigned mods)
{
    fake_key(1, hid, 0, mods, true);
    assert(ui_dispatch() == 0);
    fake_key(1, hid, 0, mods, false);
    assert(ui_dispatch() == 0);
}

static void typed(const char *s)
{
    for (; *s != '\0'; s++) {
        fake_key(1, HID_CHAR, (unsigned char)*s, 0, true);
        assert(ui_dispatch() == 0);
    }
}

static void typed_cp(uint32_t cp)
{
    fake_key(1, HID_CHAR, cp, 0, true);
    assert(ui_dispatch() == 0);
}

static void click(int x, int y)
{
    fake_press(1, UI_BUTTON_LEFT, x, y, true);
    assert(ui_dispatch() == 0);
    fake_press(1, UI_BUTTON_LEFT, x, y, false);
    assert(ui_dispatch() == 0);
}

// Repaint f into an empty log.
static void redraw(ui_widget *f)
{
    fake_clear();
    ui_widget_invalidate(f);
    assert(ui_dispatch() == 0);
}

static void sel_is(ui_widget *w, size_t a, size_t b)
{
    size_t s, e;
    assert(ui_field_selection(w, &s, &e) == 0);
    assert(s == a && e == b);
}

static void text_is(ui_widget *w, const char *t)
{
    assert(strcmp(ui_widget_text(w), t) == 0);
}

// A window with one field at (10, 10), focused, the window with the keyboard.
static ui_widget *setup(ui_window **win)
{
    start();
    *win = ui_window_new("F", 300, 100, 0);
    ui_widget *f = ui_field_new(*win, 10, 10, 0, 0);
    assert(f != NULL && ui_on(f, UI_CHANGED, on_event, NULL) == 0);
    with_keyboard();
    assert(ui_widget_focus(f) == 0);
    changes = activates = clicks = 0;
    return f;
}

static void test_fit_and_paint(void)
{
    ui_window *win;
    ui_widget *f = setup(&win);
    int w, h;
    ui_widget_rect(f, NULL, NULL, &w, &h);
    assert(w == 146 && h == 20);   // 20 cells of 7 + 6; 14 + 6
    typed("abc");
    fake_clear();
    ui_widget_invalidate(f);
    assert(ui_dispatch() == 0);
    // Sunken bevel, FIELD (15) inside, text in FIELD_TEXT (0) at 3 px padding.
    assert(fake_count("rect 10,10 146x20 c15 fill") == 1);
    assert(fake_count("bevel 10,10 146x20 c0 c5") == 1);   // the dark top edge
    assert(fake_count("text 13,13 f0 c0 bg- \"abc\"") == 1);
    assert(fake_count("line 34,13 34,26 c0") == 1);    // the cursor after 3 cells
    // Disabled: FACE, TEXT_DISABLED, no cursor.
    ui_widget_enable(f, false);
    fake_clear();
    assert(ui_dispatch() == 0);
    assert(fake_count("text 13,13 f0 c5 bg- \"abc\"") == 1);
    assert(fake_count("line 34,13 34,26") == 0);
    ui_exit();
}

static void test_typing_and_changed(void)
{
    ui_window *win;
    ui_widget *f = setup(&win);
    typed("ab");
    assert(changes == 2);
    text_is(f, "ab");
    typed_cp(0xE7);
    text_is(f, "ab\xc3\xa7");
    assert(changes == 3);
    // Control characters are ignored.
    typed_cp(0x07);
    typed_cp(0x7F);
    text_is(f, "ab\xc3\xa7");
    assert(changes == 3);
    // Backspace: a whole code point; at the start nothing, no CHANGED.
    key(HID_BACKSPACE, 0);
    text_is(f, "ab");
    assert(changes == 4);
    key(HID_HOME, 0);
    key(HID_BACKSPACE, 0);
    assert(changes == 4);
    key(HID_DELETE, 0);
    text_is(f, "b");
    assert(changes == 5);
    // ui_widget_set_text is silent and puts the cursor at the end.
    assert(ui_widget_set_text(f, "hello") == 0);
    assert(changes == 5);
    sel_is(f, 5, 5);
    // Ctrl+key (not handled) types nothing.
    fake_key(1, HID_CHAR, 'x', UI_MOD_CTRL, true);
    assert(ui_dispatch() == 0);
    text_is(f, "hello");
    ui_exit();
}

static void test_selection_keys(void)
{
    ui_window *win;
    ui_widget *f = setup(&win);
    ui_widget_set_text(f, "hello world");
    key(HID_HOME, 0);
    sel_is(f, 0, 0);
    key(HID_RIGHT, UI_MOD_SHIFT);
    key(HID_RIGHT, UI_MOD_SHIFT);
    size_t s, e;
    ui_field_selection(f, &s, &e);
    assert(s == 0 && e == 2);
    // Right without Shift collapses to the right side, Left to the left.
    key(HID_RIGHT, 0);
    sel_is(f, 2, 2);
    key(HID_LEFT, UI_MOD_SHIFT);
    key(HID_LEFT, 0);
    sel_is(f, 1, 1);
    key(HID_END, UI_MOD_SHIFT);
    sel_is(f, 1, 11);
    // Typing replaces the selection.
    typed("J");
    text_is(f, "hJ");
    // Ctrl+A.
    key(HID_A, UI_MOD_CTRL);
    sel_is(f, 0, 2);
    key(HID_BACKSPACE, 0);
    text_is(f, "");
    // Words.
    ui_widget_set_text(f, "one two  three");
    key(HID_LEFT, UI_MOD_CTRL);
    sel_is(f, 9, 9);
    key(HID_LEFT, UI_MOD_CTRL);
    sel_is(f, 4, 4);
    key(HID_RIGHT, UI_MOD_CTRL);
    sel_is(f, 9, 9);
    key(HID_BACKSPACE, UI_MOD_CTRL);
    text_is(f, "one three");
    key(HID_DELETE, UI_MOD_CTRL);
    text_is(f, "one ");
    ui_exit();
}

static void test_api_select_max(void)
{
    ui_window *win;
    ui_widget *f = setup(&win);
    ui_widget_set_text(f, "a\xc3\xa7z");
    // Clamped and moved back to a code point start (offset 2 is inside c-cedilla).
    assert(ui_field_select(f, 2, 99) == 0);
    sel_is(f, 1, 4);
    assert(ui_field_select(f, 3, 0) == 0);   // anchor 3, cursor 0
    sel_is(f, 0, 3);
    assert(ui_field_selection(f, NULL, NULL) == 0);
    // Max length: refused, EINVAL, text kept.
    assert(ui_field_set_max_length(f, 3) == 0);
    text_is(f, "a\xc3\xa7");   // 4 bytes cut to the 3 that fit
    quiet(true);
    errno = 0;
    assert(ui_widget_set_text(f, "abcd") == -1 && errno == EINVAL);
    quiet(false);
    text_is(f, "a\xc3\xa7");
    // Lowering the max cuts at a code point, silently.
    assert(ui_field_set_max_length(f, 2) == 0);
    text_is(f, "a");
    assert(changes == 0);
    // Typing past the limit: dropped, nothing else.
    key(HID_END, 0);
    typed("b");
    typed("c");
    text_is(f, "ab");
    assert(changes == 1);
    // 0: no limit.
    assert(ui_field_set_max_length(f, 0) == 0);
    for (int i = 0; i < 300; i++)
        typed("x");
    assert(strlen(ui_widget_text(f)) == 302);
    // Default is 255.
    ui_widget *g = ui_field_new(win, 10, 50, 0, 0);
    ui_widget_focus(g);
    for (int i = 0; i < 300; i++)
        typed("y");
    assert(strlen(ui_widget_text(g)) == 255);
    // Wrong kind of widget.
    ui_widget *b = ui_button_new(win, 0, 70, 0, 0, "B");
    quiet(true);
    assert(ui_field_select(b, 0, 0) == -1 && errno == EINVAL);
    quiet(false);
    ui_exit();
}

static void test_enter(void)
{
    ui_window *win;
    ui_widget *f = setup(&win);
    ui_widget *ok = ui_button_new(win, 10, 50, 0, 0, "OK");
    ui_on(ok, UI_CLICKED, on_event, NULL);
    ui_window_set_default(win, ok);
    // No ACTIVATE callback: Enter bubbles to the default button.
    key(HID_ENTER, 0);
    assert(clicks == 1 && activates == 0);
    // With the callback: it runs and the button isn't clicked.
    ui_on(f, UI_ACTIVATE, on_event, NULL);
    key(HID_ENTER, 0);
    assert(clicks == 1 && activates == 1);
    fake_key(1, 0x58, 0, 0, true);   // keypad Enter
    assert(ui_dispatch() == 0 && activates == 2);
    ui_exit();
}

static void test_password(void)
{
    ui_window *win;
    ui_widget *f = setup(&win);
    assert(ui_field_set_password(f, true) == 0);
    typed("ab");
    typed_cp(0xE7);
    fake_clear();
    ui_widget_invalidate(f);
    assert(ui_dispatch() == 0);
    assert(fake_count("\"***\"") == 1 && fake_count("\"ab") == 0);
    text_is(f, "ab\xc3\xa7");
    // Word moves jump to the ends.
    ui_widget_set_text(f, "one two");
    key(HID_LEFT, UI_MOD_CTRL);
    sel_is(f, 0, 0);
    key(HID_RIGHT, UI_MOD_CTRL);
    sel_is(f, 7, 7);
    ui_exit();
}

static void test_tab_and_click_focus(void)
{
    ui_window *win;
    ui_widget *f = setup(&win);
    ui_widget *g = ui_field_new(win, 10, 50, 0, 0);
    ui_widget_set_text(f, "hello");
    ui_widget_set_text(g, "world");
    // Tab selects all.
    key(HID_TAB, 0);
    assert(ui_widget_has_focus(g));
    sel_is(g, 0, 5);
    key(HID_TAB, UI_MOD_SHIFT);
    assert(ui_widget_has_focus(f));
    sel_is(f, 0, 5);
    // A click on the other field puts the cursor where it landed: x 13 + 7*2 = 27 is the
    // boundary between cells 2 and 3 (text origin 10 + 3).
    click(10 + 3 + 14 + 1, 50 + 10);
    assert(ui_widget_has_focus(g));
    sel_is(g, 2, 2);
    // Rounding: just under half a cell goes left, half goes right.
    click(10 + 3 + 3, 60);
    sel_is(g, 0, 0);
    click(10 + 3 + 4, 60);
    sel_is(g, 1, 1);
    // Past the end of the text.
    click(10 + 3 + 100, 60);
    sel_is(g, 5, 5);
    // Focus out keeps the selection.
    ui_widget_focus(f);
    sel_is(g, 5, 5);
    ui_exit();
}

static void test_mouse_select_and_scroll(void)
{
    ui_window *win;
    ui_widget *f = setup(&win);
    ui_widget_set_text(f, "0123456789");
    // Press, drag, release.
    fake_press(1, UI_BUTTON_LEFT, 10 + 3 + 7 * 2, 20, true);
    assert(ui_dispatch() == 0);
    fake_move(1, 10 + 3 + 7 * 6, 20, 1);
    assert(ui_dispatch() == 0);
    sel_is(f, 2, 6);
    fake_press(1, UI_BUTTON_LEFT, 10 + 3 + 7 * 6, 20, false);
    assert(ui_dispatch() == 0);
    fake_move(1, 10 + 3 + 7 * 8, 20, 0);   // released: no drag
    assert(ui_dispatch() == 0);
    sel_is(f, 2, 6);
    // Shift+press extends from the cursor (here at 6).
    fake_push(&(wm_event){ .type = WM_EV_CARD, .window = 1,
                           .card = { .type = FC_EV_MOUSE_BUTTON, .pressed = true, .window = 1,
                                     .modifiers = UI_MOD_SHIFT,
                                     .mouse_button = { .button = UI_BUTTON_LEFT,
                                                       .x = 10 + 3 + 7 * 9, .y = 20 } } });
    assert(ui_dispatch() == 0);
    sel_is(f, 2, 9);
    fake_press(1, UI_BUTTON_LEFT, 10 + 3 + 7 * 9, 20, false);
    assert(ui_dispatch() == 0);

    // Scrolling: 20 visible cells; 30 characters.
    ui_widget_set_text(f, "abcdefghijklmnopqrstuvwxyz0123");
    redraw(f);
    // The cursor is at the end: the view shows the last 20 cells (10..29).
    assert(fake_count("text 13,13 f0 c0 bg- \"klmnopqrstuvwxyz0123\"") == 1);
    key(HID_HOME, 0);
    redraw(f);
    assert(fake_count("text 13,13 f0 c0 bg- \"abcdefghijklmnopqrst\"") == 1);
    // Moving right inside the view doesn't scroll; one past the edge scrolls one cell.
    for (int i = 0; i < 20; i++)
        key(HID_RIGHT, 0);
    redraw(f);
    assert(fake_count("\"abcdefghijklmnopqrst\"") == 1);
    key(HID_RIGHT, 0);
    redraw(f);
    assert(fake_count("\"bcdefghijklmnopqrstu\"") == 1);
    key(HID_END, 0);
    redraw(f);
    assert(fake_count("\"klmnopqrstuvwxyz0123\"") == 1);
    // Dragging past the right edge scrolls one cell per motion event.
    key(HID_HOME, 0);
    fake_press(1, UI_BUTTON_LEFT, 10 + 3 + 7, 20, true);
    assert(ui_dispatch() == 0);
    fake_move(1, 10 + 146 + 30, 20, 1);
    assert(ui_dispatch() == 0);
    redraw(f);
    assert(fake_count("\"bcdefghijklmnopqrstu\"") == 1);
    fake_move(1, 10 + 146 + 30, 20, 1);
    assert(ui_dispatch() == 0);
    sel_is(f, 1, 22);
    fake_press(1, UI_BUTTON_LEFT, 10 + 146 + 30, 20, false);
    assert(ui_dispatch() == 0);
    ui_exit();
}

// The middle of the field's cell c (text origin x 13, 7 px a cell).
#define CELL_X(c) (10 + 3 + 7 * (c) + 3)

static void dbl(int x)
{
    fake_press_double(1, UI_BUTTON_LEFT, x, 20);
    assert(ui_dispatch() == 0);
}

static void drag_to(int x)
{
    fake_move(1, x, 20, 1);
    assert(ui_dispatch() == 0);
}

static void release(int x)
{
    fake_press(1, UI_BUTTON_LEFT, x, 20, false);
    assert(ui_dispatch() == 0);
}

static void test_double_click(void)
{
    ui_window *win;
    ui_widget *f = setup(&win);
    ui_widget_set_text(f, "foo bar_baz qux");
    // A first press, then the double: the word under the pointer.
    click(CELL_X(6), 20);
    dbl(CELL_X(6));
    sel_is(f, 4, 11);
    release(CELL_X(6));
    // The right half of the word's last cell still takes the word (no rounding).
    dbl(10 + 3 + 7 * 10 + 6);
    sel_is(f, 4, 11);
    release(0);
    // On the space: the space.
    dbl(CELL_X(3));
    sel_is(f, 3, 4);
    release(0);
    // Past the end of the text: the last word.
    dbl(CELL_X(18));
    sel_is(f, 12, 15);
    release(0);
    // Drag into "qux": "bar_baz qux"; into "foo": "foo bar_baz", cursor at 0;
    // back inside the word: just it.
    dbl(CELL_X(5));
    drag_to(CELL_X(13));
    sel_is(f, 4, 15);
    drag_to(CELL_X(1));
    sel_is(f, 0, 11);
    key(HID_RIGHT, UI_MOD_SHIFT);   // the cursor was at 0, the anchor at 11
    sel_is(f, 1, 11);
    dbl(CELL_X(5));
    drag_to(CELL_X(8));
    sel_is(f, 4, 11);
    // Released: moves change nothing; a single click places the cursor.
    release(CELL_X(8));
    drag_to(CELL_X(13));
    sel_is(f, 4, 11);
    fake_press(1, UI_BUTTON_LEFT, 10 + 3 + 7 * 2, 20, true);
    assert(ui_dispatch() == 0);
    sel_is(f, 2, 2);
    drag_to(10 + 3 + 7 * 6);
    sel_is(f, 2, 6);   // a plain drag, not by words
    release(0);
    // Punctuation run.
    ui_widget_set_text(f, "a...b");
    dbl(CELL_X(2));
    sel_is(f, 1, 4);
    release(0);
    // A UTF-8 word stays whole.
    ui_widget_set_text(f, "a\xc3\xa7\xc3\xa3o x");
    dbl(CELL_X(1));
    sel_is(f, 0, 6);
    release(0);
    // Empty text: nothing, no crash.
    ui_widget_set_text(f, "");
    dbl(CELL_X(1));
    sel_is(f, 0, 0);
    release(0);
    // Password: all of it.
    ui_widget_set_text(f, "one two");
    assert(ui_field_set_password(f, true) == 0);
    dbl(CELL_X(1));
    sel_is(f, 0, 7);
    release(0);
    assert(ui_field_set_password(f, false) == 0);
    // A drag past the right edge scrolls and extends by words. 20 cells
    // visible; the words are 4 cells and a space.
    ui_widget_set_text(f, "aaaa bbbb cccc dddd eeee ffff gggg");
    key(HID_HOME, 0);
    dbl(CELL_X(1));
    sel_is(f, 0, 4);
    drag_to(10 + 146 + 30);   // cell 20: "eeee" (20..24)
    sel_is(f, 0, 24);
    redraw(f);
    assert(fake_count("\"aaaa bbbb cccc dddd \"") == 0);   // scrolled
    release(0);
    assert(changes == 0);
    ui_exit();
}

static void test_selection_look(void)
{
    ui_window *win;
    ui_widget *f = setup(&win);
    ui_widget_set_text(f, "abcdef");
    ui_field_select(f, 1, 3);
    fake_clear();
    assert(ui_dispatch() == 0);
    // HIGHLIGHT (3) behind cells 1-2, text in three pieces; HIGHLIGHT_TEXT (15) inside.
    assert(fake_count("rect 20,13 14x14 c3 fill") == 1);
    assert(fake_count("text 13,13 f0 c0 bg- \"a\"") == 1);
    assert(fake_count("text 20,13 f0 c15 bg- \"bc\"") == 1);
    assert(fake_count("text 34,13 f0 c0 bg- \"def\"") == 1);
    // Unfocused: no selection drawn, no cursor.
    ui_widget *g = ui_field_new(win, 10, 50, 0, 0);
    ui_widget_focus(g);
    fake_clear();
    assert(ui_dispatch() == 0);
    assert(fake_count("c3 fill") == 0 && fake_count("text 13,13 f0 c0 bg- \"abcdef\"") == 1);
    sel_is(f, 1, 3);
    ui_exit();
}

static void test_blink(void)
{
    ui_window *win;
    ui_widget *f = setup(&win);
    ui_widget_set_text(f, "ab");
    fake_clear();
    assert(ui_dispatch() == 0);
    assert(fake_count("line 27,13 27,26 c0") == 1);   // cursor visible
    int t = ui_next_timeout();
    assert(t > 0 && t <= UI_CURSOR_BLINK_MS);
    fake_advance(UI_CURSOR_BLINK_MS);
    fake_clear();
    assert(ui_dispatch() == 0);
    assert(fake_count("line 27,13 27,26") == 0 && fake_count("text 13,13") == 1);
    assert(fake_batches() == 1);
    fake_advance(UI_CURSOR_BLINK_MS);
    fake_clear();
    assert(ui_dispatch() == 0);
    assert(fake_count("line 27,13 27,26 c0") == 1);
    // A key shows the cursor and restarts the period.
    fake_advance(UI_CURSOR_BLINK_MS);
    assert(ui_dispatch() == 0);   // hidden
    fake_advance(100);
    key(HID_LEFT, 0);
    fake_clear();
    assert(ui_dispatch() == 0);
    t = ui_next_timeout();
    assert(t > UI_CURSOR_BLINK_MS - 50 && t <= UI_CURSOR_BLINK_MS);
    // The window losing the keyboard stops it; getting it back restarts it.
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = false });
    assert(ui_dispatch() == 0);
    fake_advance(UI_CURSOR_BLINK_MS);
    assert(ui_dispatch() == 0);
    assert(ui_next_timeout() == -1);
    with_keyboard();
    assert(ui_next_timeout() > 0);
    // Focus out cancels; so does destroying the field.
    ui_widget *g = ui_field_new(win, 10, 50, 0, 0);
    ui_widget_focus(g);
    assert(ui_dispatch() == 0);
    ui_widget_destroy(g);
    assert(ui_dispatch() == 0);
    ui_widget *b = ui_button_new(win, 10, 80, 0, 0, "B");
    ui_widget_focus(b);
    assert(ui_dispatch() == 0);
    assert(ui_next_timeout() == -1);
    ui_exit();
}

static void test_disabled(void)
{
    ui_window *win;
    ui_widget *f = setup(&win);
    ui_widget *g = ui_field_new(win, 10, 50, 0, 0);
    ui_widget_set_text(g, "x");
    ui_widget_enable(g, false);
    // Tab skips it, a click doesn't focus it.
    key(HID_TAB, 0);
    assert(ui_widget_has_focus(f));
    click(20, 60);
    assert(ui_widget_has_focus(f));
    quiet(true);
    assert(ui_widget_focus(g) == -1);
    quiet(false);
    ui_exit();
}

int main(void)
{
    test_edit_insert();
    test_edit_delete();
    test_edit_words();
    test_edit_word_at();
    test_edit_max();
    test_fit_and_paint();
    test_typing_and_changed();
    test_selection_keys();
    test_api_select_max();
    test_enter();
    test_password();
    test_tab_and_click_focus();
    test_mouse_select_and_scroll();
    test_double_click();
    test_selection_look();
    test_blink();
    test_disabled();
    printf("test_ui_field: all passed\n");
    return 0;
}
