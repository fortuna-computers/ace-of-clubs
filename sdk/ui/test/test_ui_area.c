// Host tests for the text area widget (sdk/ui, task 9.2.11) against the
// fake window manager. The layout and the append buffer are in
// test_ui_rows.c. Run with `make test` in kernel/.
//
// Geometry: font 0 is 7x14 px. An area 76 px wide shows 10 cells (7 with the
// vertical bar: 76 - 3 - 18 = 55); 62 px high shows 4 rows (2 with the
// horizontal bar).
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
#define HID_ENTER 0x28
#define HID_BACKSPACE 0x2A
#define HID_TAB 0x2B
#define HID_HOME 0x4A
#define HID_PAGEUP 0x4B
#define HID_DELETE 0x4C
#define HID_END 0x4D
#define HID_PAGEDOWN 0x4E
#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define HID_DOWN 0x51
#define HID_UP 0x52
#define HID_CHAR 0x10   // any key with a character

#define AX 10   // the area's corner in the window
#define AY 10
#define AW 76
#define AH 62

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

static void click(int x, int y)
{
    press(x, y, 0);
    release(x, y);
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

static void sel_is(ui_widget *w, size_t a, size_t b)
{
    size_t s, e;
    assert(ui_area_selection(w, &s, &e) == 0);
    assert(s == a && e == b);
}

static void text_is(ui_widget *w, const char *t)
{
    assert(strcmp(ui_widget_text(w), t) == 0);
}

// A window (300 x 200) with an area at (10, 10), AW x AH, focused, the
// window with the keyboard.
static ui_widget *setup(ui_window **win, unsigned flags)
{
    start();
    *win = ui_window_new("A", 300, 200, 0);
    ui_widget *a = ui_area_new(*win, AX, AY, AW, AH, flags);
    assert(a != NULL && ui_on(a, UI_CHANGED, on_event, NULL) == 0);
    with_keyboard();
    assert(ui_widget_focus(a) == 0);
    changes = activates = clicks = 0;
    return a;
}

static void repaint(ui_widget *a)
{
    fake_clear();
    ui_widget_invalidate(a);
    assert(ui_dispatch() == 0);
}

// The child scrollbars (vertical first) and whether each shows.
static ui_widget *bar(ui_widget *a, bool vertical)
{
    return vertical ? a->first : a->first->next;
}

static void test_fit_and_paint(void)
{
    start();
    ui_window *win = ui_window_new("A", 400, 200, 0);
    ui_widget *a = ui_area_new(win, 10, 10, 0, 0, 0);
    int w, h;
    ui_widget_rect(a, NULL, NULL, &w, &h);
    assert(w == 40 * 7 + 3 + 2 + 16 && h == 6 * 14 + 6);
    ui_widget_set_text(a, "abc\n\tx");
    with_keyboard();
    ui_widget_focus(a);
    repaint(a);
    assert(fake_count("rect 10,10 301x90 c15 fill") == 0);   // no whole fill: rows carry their background (16.28c)
    assert(fake_count("text 13,13 f0 c0 bg15 \"abc\"") == 1);
    assert(fake_count("text 13,27 f0 c0 bg15 \"        x\"") == 1);   // a tab: 8 spaces
    assert(fake_count("line 13,13 13,26 c0") == 1);                 // the cursor at 0
    // Read-only repaints the same text (FACE and FIELD are both 15 by default).
    ui_area_set_readonly(a, true);
    repaint(a);
    assert(fake_count("text 13,13 f0 c0 bg15 \"abc\"") == 1);
    ui_exit();
}

// 16.28c: a blink and a key repaint only what changed.
static void test_less_repaint(void)
{
    ui_window *win;
    ui_widget *a = setup(&win, 0);
    ui_widget_set_text(a, "abc\ndef\nghi");
    repaint(a);
    // A blink tick: only the caret's cell, no row text, no whole fill.
    fake_clear();
    fake_advance(500);
    assert(ui_dispatch() == 0);
    assert(fake_count("clip 13,13 1x14") == 1);
    assert(fake_count("clip ") == 1);
    // A letter typed in the first row: the first row's clip, not the others.
    fake_clear();
    typed("x");
    assert(fake_count("clip ") == 1 && fake_count("clip 12,13 71x14") == 1);   // row 1 only
    // Moving the cursor down repaints the two caret cells only: no row text.
    fake_clear();
    key(HID_DOWN, 0);
    assert(fake_count("clip ") <= 2);   // the old and the new caret cell
    ui_exit();
}

// 16.28d: scrolling by a row moves the pixels on the card and paints one row.
static void test_scroll_by_pixels(void)
{
    ui_window *win;
    ui_widget *a = setup(&win, 0);
    ui_widget_set_text(a, "a\nb\nc\nd\ne\nf\ng\nh\ni\nj\nk\nl\nm\nn\no\np");
    repaint(a);
    key(HID_DOWN, 0);
    key(HID_DOWN, 0);
    key(HID_DOWN, 0);
    fake_clear();
    key(HID_DOWN, 0);                                      // row 4: the view scrolls one row
    assert(fake_count("scroll 0,14 c15") == 1);
    assert(fake_count("text 13,55 f0 c0 bg15 \"e\"") == 1);   // the strip scrolled in: row 4, the last visible
    assert(fake_count("clip 12,12 72x58") == 0);   // not the whole view: the strip and the old caret
    // A jump further than the view repaints it whole, without a scroll command.
    fake_clear();
    key(HID_END, UI_MOD_CTRL);
    assert(fake_count("scroll ") == 0);
    ui_exit();
}

static void test_typing_keys(void)
{
    ui_window *win;
    ui_widget *a = setup(&win, 0);
    typed("ab");
    assert(changes == 2);
    key(HID_ENTER, 0);
    typed("c");
    text_is(a, "ab\nc");
    assert(changes == 4);
    key(HID_TAB, 0);
    text_is(a, "ab\nc\t");
    assert(changes == 5 && ui_widget_has_focus(a));
    // Backspace and Delete.
    key(HID_BACKSPACE, 0);
    key(HID_BACKSPACE, 0);
    text_is(a, "ab\n");
    key(HID_HOME, UI_MOD_CTRL);
    key(HID_DELETE, 0);
    text_is(a, "b\n");
    assert(changes == 8);
    // Nothing to delete at the start: no CHANGED.
    key(HID_BACKSPACE, 0);
    assert(changes == 8);
    // A control character is ignored; Ctrl+key types nothing.
    fake_key(1, HID_CHAR, 7, 0, true);
    assert(ui_dispatch() == 0);
    fake_key(1, HID_CHAR, 'x', UI_MOD_CTRL, true);
    assert(ui_dispatch() == 0);
    text_is(a, "b\n");
    // set_text is silent; \r\n becomes \n; the cursor is at 0.
    assert(ui_widget_set_text(a, "x\r\ny\r\n") == 0);
    text_is(a, "x\ny\n");
    sel_is(a, 0, 0);
    assert(changes == 8);
    ui_exit();
}

static void test_focus_and_activate(void)
{
    ui_window *win;
    ui_widget *a = setup(&win, 0);
    ui_widget *b = ui_button_new(win, 10, 100, 0, 0, "OK");
    ui_on(b, UI_CLICKED, on_event, NULL);
    ui_window_set_default(win, b);
    // Ctrl+Tab and Ctrl+Shift+Tab move the focus.
    key(HID_TAB, UI_MOD_CTRL);
    assert(ui_widget_has_focus(b));
    ui_widget *c = ui_button_new(win, 60, 100, 0, 0, "C");
    ui_widget_focus(a);
    key(HID_TAB, UI_MOD_CTRL | UI_MOD_SHIFT);
    assert(ui_widget_has_focus(c));
    ui_widget_focus(a);
    text_is(a, "");
    // Ctrl+Enter, no callback: the default button is clicked.
    key(HID_ENTER, UI_MOD_CTRL);
    assert(clicks == 1 && activates == 0);
    // With a callback it stops there.
    ui_on(a, UI_ACTIVATE, on_event, NULL);
    key(HID_ENTER, UI_MOD_CTRL);
    assert(activates == 1 && clicks == 1);
    text_is(a, "");
    ui_exit();
}

static void test_readonly(void)
{
    ui_window *win;
    ui_widget *a = setup(&win, 0);
    ui_widget *b = ui_button_new(win, 10, 100, 0, 0, "OK");
    ui_window_set_default(win, b);
    ui_on(b, UI_CLICKED, on_event, NULL);
    ui_widget_set_text(a, "abc\ndef");
    assert(ui_area_set_readonly(a, true) == 0);
    typed("x");
    key(HID_BACKSPACE, 0);
    key(HID_DELETE, 0);
    key(HID_ENTER, 0);   // acts as Ctrl+Enter: the default button
    assert(clicks == 1);
    text_is(a, "abc\ndef");
    assert(changes == 0);
    // Arrows move.
    key(HID_RIGHT, 0);
    key(HID_DOWN, 0);
    sel_is(a, 5, 5);
    // Tab moves the focus.
    key(HID_TAB, 0);
    assert(ui_widget_has_focus(b));
    ui_exit();
}

static void test_up_down_and_wrap_keys(void)
{
    ui_window *win;
    ui_widget *a = setup(&win, 0);
    // Up/Down keep the goal column through a shorter row.
    ui_widget_set_text(a, "abcdef\nab\nabcdef");
    ui_area_select(a, 5, 5);
    key(HID_DOWN, 0);
    sel_is(a, 9, 9);   // row "ab": the end
    key(HID_DOWN, 0);
    sel_is(a, 15, 15);   // back at column 5
    key(HID_UP, 0);
    key(HID_UP, 0);
    sel_is(a, 5, 5);
    key(HID_UP, 0);   // the first row: stays
    sel_is(a, 5, 5);
    // Shift+Down extends.
    key(HID_DOWN, UI_MOD_SHIFT);
    sel_is(a, 5, 9);
    // Wrapped rows (10 cells): "hello " / "world big" / "x".
    ui_widget_set_text(a, "hello world bigger");
    // Rows: "hello " (0-6), "world " (6-12), "bigger" (12-18).
    ui_area_select(a, 8, 8);
    key(HID_HOME, 0);
    sel_is(a, 6, 6);
    key(HID_END, 0);
    sel_is(a, 12, 12);   // a wrap end, shown at the end of row 1, not row 2's start
    repaint(a);
    assert(fake_count("line 55,27 55,40 c0") == 1);   // 6 cells in, second row
    key(HID_DOWN, 0);
    sel_is(a, 18, 18);
    key(HID_HOME, UI_MOD_CTRL);
    sel_is(a, 0, 0);
    key(HID_END, UI_MOD_CTRL);
    sel_is(a, 18, 18);
    ui_exit();
}

static void test_scrollbars_and_paging(void)
{
    ui_window *win;
    ui_widget *a = setup(&win, 0);
    ui_widget *vb = bar(a, true), *hb = bar(a, false);
    assert(!ui_widget_visible(vb) && !ui_widget_visible(hb));
    ui_widget_set_text(a, "1\n2\n3\n4");   // 4 rows fit
    assert(!ui_widget_visible(vb));
    ui_widget_set_text(a, "1\n2\n3\n4\n5\n6\n7\n8\n9\n10");
    assert(ui_widget_visible(vb) && !ui_widget_visible(hb));
    // The text narrowed for the bar: 7 cells, so "abcdefgh" wraps.
    ui_widget_set_text(a, "abcdefgh\n2\n3\n4\n5\n6\n7\n8\n9\n10");
    repaint(a);
    assert(fake_count("\"abcdefg\"") == 1 && fake_count("\"h\"") == 1);
    // PgDn moves 3 rows (4 visible - 1), the view too.
    ui_widget_set_text(a, "1\n2\n3\n4\n5\n6\n7\n8\n9\n10");
    key(HID_PAGEDOWN, 0);
    sel_is(a, 6, 6);   // row 3: "4"
    assert(ui_scroll_value(vb) == 3);
    key(HID_END, UI_MOD_CTRL);
    assert(ui_scroll_value(vb) == 6);
    key(HID_PAGEUP, 0);
    assert(ui_scroll_value(vb) == 3);
    // A drag of the bar moves the view, not the cursor.
    ui_scroll_set_value(vb, 0);
    assert(ui_scroll_value(vb) == 0);
    sel_is(a, 13, 13);   // Ctrl+End then PgUp: three rows up
    click(AX + AW - 2 - 8, AY + AH - 2 - 8);   // the arrow at the bottom: one row
    assert(ui_scroll_value(vb) == 1);
    sel_is(a, 13, 13);
    ui_exit();
}

static void test_nowrap(void)
{
    ui_window *win;
    ui_widget *a = setup(&win, UI_AREA_NOWRAP);
    ui_widget *hb = bar(a, false), *vb = bar(a, true);
    ui_widget_set_text(a, "short");
    assert(!ui_widget_visible(hb));
    ui_widget_set_text(a, "abcdefghijklmnopqrstuvwxyz\nx");
    assert(ui_widget_visible(hb) && !ui_widget_visible(vb));
    // The cursor at the end of the long line scrolls the view right.
    key(HID_END, 0);
    assert(ui_scroll_value(hb) == 26 - 10);
    repaint(a);
    assert(fake_count("\"qrstuvwxyz\"") == 1);
    key(HID_HOME, 0);
    assert(ui_scroll_value(hb) == 0);
    // The bar's drag changes the view only.
    ui_scroll_set_value(hb, 5);
    sel_is(a, 0, 0);
    ui_exit();
}

static void test_set_text_and_limit(void)
{
    ui_window *win;
    ui_widget *a = setup(&win, 0);
    ui_widget *vb = bar(a, true);
    ui_widget_set_text(a, "1\n2\n3\n4\n5\n6\n7\n8");
    key(HID_END, UI_MOD_CTRL);
    assert(ui_scroll_value(vb) > 0);
    ui_widget_set_text(a, "1\n2\n3\n4\n5\n6\n7\n8");
    assert(ui_scroll_value(vb) == 0);
    sel_is(a, 0, 0);
    // The limit.
    assert(ui_area_set_max_length(a, 5) == 0);
    quiet(true);
    assert(ui_widget_set_text(a, "123456") == -1 && errno == EINVAL);
    quiet(false);
    text_is(a, "1\n2\n3");   // the limit cut it; the refused set changed nothing
    ui_exit();
}

static void test_limit_typing(void)
{
    ui_window *win;
    ui_widget *a = setup(&win, 0);
    assert(ui_area_set_max_length(a, 3) == 0);
    typed("abc");
    assert(changes == 3);
    typed("d");
    key(HID_ENTER, 0);
    text_is(a, "abc");
    assert(changes == 3);
    // Lowering the limit cuts at a whole code point.
    assert(ui_widget_set_text(a, "a\xc3\xa7") == 0);
    assert(ui_area_set_max_length(a, 2) == 0);
    text_is(a, "a");
    ui_exit();
}

static void test_append(void)
{
    ui_window *win;
    ui_widget *a = setup(&win, 0);
    ui_widget *vb = bar(a, true);
    ui_area_set_readonly(a, true);
    for (int i = 0; i < 10; i++) {
        char line[16];
        snprintf(line, sizeof line, "line %d\n", i);
        assert(ui_area_append(a, line) == 0);
    }
    assert(changes == 0);
    // At the bottom: the view follows the end (11 rows, 4 visible).
    assert(ui_scroll_value(vb) == 7);
    // Scrolled up: it stays.
    ui_scroll_set_value(vb, 2);
    key(HID_HOME, 0);   // the cursor has nothing to do with the view
    wheel(AX + 5, AY + 5, 1);
    assert(ui_scroll_value(vb) == 0);
    assert(ui_area_append(a, "tail\r\n") == 0);
    assert(ui_scroll_value(vb) == 0);
    assert(strstr(ui_widget_text(a), "tail\n") != NULL && strchr(ui_widget_text(a), '\r') == NULL);
    quiet(true);
    assert(ui_area_append(a, "\xff") == -1 && errno == EINVAL);
    quiet(false);
    // The limit drops whole lines from the start.
    ui_area_set_max_length(a, 20);
    for (int i = 0; i < 20; i++) {
        char line[16];
        snprintf(line, sizeof line, "n%02d\n", i);
        assert(ui_area_append(a, line) == 0);
        assert(strlen(ui_widget_text(a)) <= 20);
    }
    text_is(a, "n15\nn16\nn17\nn18\nn19\n");
    ui_exit();
}

static void test_mouse(void)
{
    ui_window *win;
    ui_widget *a = setup(&win, 0);
    ui_widget_set_text(a, "abcdef\nxy\n\nlast");
    // Rows are 14 px from y = 13; cells 7 px from x = 13 (window: +10).
    click(AX + 3 + 3 * 7, AY + 3 + 5);   // row 0, 3 cells in
    sel_is(a, 3, 3);
    click(AX + 3 + 5 * 7 + 3, AY + 3 + 14 + 5);   // row 1 ("xy"), past its end: clamped
    sel_is(a, 9, 9);
    click(AX + 5, AY + 3 + 3 * 14 + 2);   // row 3, column 0
    sel_is(a, 11, 11);
    ui_widget_set_text(a, "ab\ncd");
    click(AX + 5, AY + AH - 4);   // below the last row: the end
    sel_is(a, 5, 5);
    ui_widget_set_text(a, "abcdef\nxy\n\nlast");
    // Shift+click extends; a drag selects.
    click(AX + 3, AY + 5);
    press(AX + 3 + 2 * 7, AY + 5, UI_MOD_SHIFT);
    release(AX + 3 + 2 * 7, AY + 5);
    sel_is(a, 0, 2);
    click(AX + 3 + 1 * 7, AY + 5);
    press(AX + 3 + 1 * 7, AY + 5, 0);
    move(AX + 3 + 3 * 7, AY + 3 + 14 + 5);   // row 1: "xy" -> end at col 2
    release(AX + 3 + 3 * 7, AY + 3 + 14 + 5);
    sel_is(a, 1, 9);
    ui_exit();
}

static void dbl(int x, int y)
{
    fake_press_double(1, UI_BUTTON_LEFT, x, y);
    assert(ui_dispatch() == 0);
}

// The middle of cell col in row (window coordinates).
#define CX(col) (AX + 3 + 7 * (col) + 3)
#define RY(row) (AY + 3 + 14 * (row) + 5)

static void test_double_click(void)
{
    ui_window *win;
    ui_widget *a = setup(&win, 0);
    // Rows (10 cells): "hello " (0-6), "world " (6-12), "bigger" (12-18), "ab" (19-21).
    ui_widget_set_text(a, "hello world bigger\nab");
    // A word on a middle row.
    dbl(CX(2), RY(1));
    sel_is(a, 6, 11);
    release(CX(2), RY(1));
    // Past a wrapped row's end: its last character (the space).
    dbl(CX(8), RY(0));
    sel_is(a, 5, 6);
    release(0, 0);
    // After a click at a wrap end (the cursor drawn at row 0's end), the
    // double-click's cursor (byte 6) is drawn at row 1's start.
    click(CX(8), RY(0));
    sel_is(a, 6, 6);
    dbl(CX(5), RY(0));
    sel_is(a, 5, 6);
    release(0, 0);
    repaint(a);
    assert(fake_count("line 13,27 13,40 c0") == 1);
    // At a line's end: the word, without the '\n'.
    dbl(CX(8), RY(2));
    sel_is(a, 12, 18);
    release(0, 0);
    // A drag across rows extends by words, both ways.
    dbl(CX(2), RY(1));
    move(CX(0), RY(3));
    sel_is(a, 6, 21);
    move(CX(1), RY(0));
    sel_is(a, 0, 11);
    key(HID_RIGHT, UI_MOD_SHIFT);   // the cursor was at 0
    sel_is(a, 1, 11);
    release(0, 0);
    // An empty line: an empty selection, the cursor there.
    ui_widget_set_text(a, "ab\n\ncd");
    dbl(CX(3), RY(1));
    sel_is(a, 3, 3);
    release(0, 0);
    // Below the last row: the last word.
    dbl(CX(1), RY(3));
    sel_is(a, 4, 6);
    release(0, 0);
    // Ending in '\n': below the last row is the empty line after it.
    ui_widget_set_text(a, "ab\n");
    dbl(CX(1), RY(3));
    sel_is(a, 3, 3);
    release(0, 0);
    assert(changes == 0);
    ui_exit();
}

static void test_wheel(void)
{
    ui_window *win;
    ui_widget *a = setup(&win, 0);
    ui_widget *vb = bar(a, true);
    ui_widget_set_text(a, "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n11\n12");
    ui_area_select(a, 2, 2);
    wheel(AX + 10, AY + 10, -1);
    assert(ui_scroll_value(vb) == 3);
    sel_is(a, 2, 2);
    wheel(AX + 10, AY + 10, 1);
    assert(ui_scroll_value(vb) == 0);
    ui_exit();
}

static void test_resize_and_misuse(void)
{
    ui_window *win;
    ui_widget *a = setup(&win, 0);
    ui_widget *vb = bar(a, true);
    ui_widget_set_text(a, "a\nb\nc\nd\ne");
    assert(ui_widget_visible(vb));
    ui_widget_move(a, AX, AY, AW, AH + 28);   // 6 rows: all fit
    assert(!ui_widget_visible(vb));
    ui_widget *b = ui_button_new(win, 10, 150, 0, 0, "B");
    quiet(true);
    assert(ui_area_set_readonly(b, true) == -1 && errno == EINVAL);
    assert(ui_area_append(b, "x") == -1 && errno == EINVAL);
    assert(ui_area_new(win, 0, 0, 10, 10, 0x80) == NULL && errno == EINVAL);
    quiet(false);
    ui_widget_destroy(a);
    assert(ui_dispatch() == 0);
    ui_exit();
}

// A text theme (18.7.1b): its colors, margin and spacing; NULL goes back.
static void test_theme(void)
{
    start();
    ui_window *win = ui_window_new("A", 400, 200, 0);
    ui_widget *a = ui_area_new(win, 10, 10, 0, 0, 0);
    ui_widget_set_text(a, "abc\nxyz");
    ui_text_theme t = { .bg = 0, .fg = 6, .link = 1, .heading = 1, .code_bg = 0, .dim = 8, .sel_bg = 4,
                        .sel_fg = 15, .bold = -1, .italic = -1, .margin = 6, .spacing = 2 };
    strcpy(t.font, "0");
    assert(ui_area_set_theme(a, &t) == 0);
    repaint(a);
    // Text at margin 6 + the bevel 2 from the widget's edge (10), rows 14 + 2 apart.
    assert(fake_count("text 18,18 f0 c6 bg0 \"abc\"") == 1);
    assert(fake_count("text 18,34 f0 c6 bg0 \"xyz\"") == 1);
    int w, h;
    ui_widget_rect(a, NULL, NULL, &w, &h);
    assert(ui_area_set_theme(NULL, &t) == -1);
    assert(ui_area_set_theme(a, NULL) == 0);
    repaint(a);
    assert(fake_count("text 13,13 f0 c0 bg15 \"abc\"") == 1);
    assert(fake_count("text 13,27 f0 c0 bg15 \"xyz\"") == 1);
    ui_exit();
}

int main(void)
{
    test_theme();
    test_fit_and_paint();
    test_less_repaint();
    test_scroll_by_pixels();
    test_typing_keys();
    test_focus_and_activate();
    test_readonly();
    test_up_down_and_wrap_keys();
    test_scrollbars_and_paging();
    test_nowrap();
    test_set_text_and_limit();
    test_limit_typing();
    test_append();
    test_mouse();
    test_double_click();
    test_wheel();
    test_resize_and_misuse();
    printf("test_ui_area: all passed\n");
    return 0;
}
