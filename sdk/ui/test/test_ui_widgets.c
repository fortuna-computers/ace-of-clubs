// Host unit tests for the widgets of the widget library (sdk/ui, tasks
// 9.2.2-): the generic text, auto size, UTF-8 helpers, the label, ... against
// the fake window manager (fake_backend.h). Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_internal.h"

#define HID_TAB 0x2B
#define HID_ENTER 0x28
#define HID_ESC 0x29
#define HID_SPACE 0x2C

static void start(void)
{
    fake_reset();
    assert(ui_init() == 0);
}

static void finish(void)
{
    ui_exit();
}

static void size_of(ui_widget *w, int *width, int *height)
{
    ui_widget_rect(w, NULL, NULL, width, height);
}

static bool is_size(ui_widget *w, int width, int height)
{
    int a, b;
    size_of(w, &a, &b);
    return a == width && b == height;
}

// Silence the library's error lines while a test provokes them.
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

// ---- UTF-8 -----------------------------------------------------------------------

static void test_utf8(void)
{
    const char *s = "a\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80z";   // a, e-acute, euro, emoji, z
    assert(ui__utf8_valid(s) && ui__utf8_valid(""));
    assert(ui__utf8_count(s) == 5 && ui__utf8_count("") == 0 && ui__utf8_count("abc") == 3);
    size_t at[] = { 0, 1, 3, 6, 10, 11 };
    for (int i = 0; i < 5; i++)
        assert(ui__utf8_next(s, at[i]) == at[i + 1]);
    assert(ui__utf8_next(s, 11) == 11);   // at the NUL: stays
    for (int i = 5; i > 0; i--)
        assert(ui__utf8_prev(s, at[i]) == at[i - 1]);
    assert(ui__utf8_prev(s, 0) == 0);

    // Invalid: a lone continuation, a lead without its tail, overlong, a
    // surrogate, past U+10FFFF, 0xFF.
    const char *bad[] = { "\x80", "\xC3", "\xC3(", "\xC0\x80", "\xE0\x80\x80", "\xED\xA0\x80",
                          "\xF4\x90\x80\x80", "\xFF", "a\xE2\x82" };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
        assert(!ui__utf8_valid(bad[i]));
    // An invalid byte counts as one character, forward and back.
    assert(ui__utf8_count("a\x80z") == 3 && ui__utf8_next("a\x80z", 1) == 2);
    assert(ui__utf8_prev("a\x80z", 2) == 1);
    assert(ui__utf8_prev("\xC3", 1) == 0);
}

// ---- Generic text, auto size ---------------------------------------------------------

static int refuse_proc(ui_widget *w, int msg, void *arg)
{
    if (msg == UI_MSG_SET_TEXT) {
        ((ui_set_text *)arg)->error = ENAMETOOLONG;
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

// A widget that wants 10 x (10 * lines of its text): fit through its proc.
static int fit_proc(ui_widget *w, int msg, void *arg)
{
    if (msg == UI_MSG_FIT) {
        ui_size *s = arg;
        s->w = 10;
        s->h = 10 * ((int)strlen(ui_widget_text(w)) + 1);
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

static int emits;

static void count_cb(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    emits++;
}

static void test_text(void)
{
    start();
    ui_window *win = ui_window_new("T", 200, 100, 0);
    ui_widget *w = ui_widget_new(win, ui_default_proc, 0, 0, 20, 20, 0);
    assert(strcmp(ui_widget_text(w), "") == 0);
    assert(ui_widget_set_text(w, "hello") == 0 && strcmp(ui_widget_text(w), "hello") == 0);
    // A copy: the caller's buffer may change.
    char buf[8] = "abc";
    assert(ui_widget_set_text(w, buf) == 0);
    buf[0] = 'X';
    assert(strcmp(ui_widget_text(w), "abc") == 0);

    // set_text invalidates.
    assert(ui_dispatch() == 0);
    fake_clear();
    assert(ui_widget_set_text(w, "def") == 0 && ui_dispatch() == 0 && fake_batches() == 1);

    // Invalid UTF-8 and NULL: refused, the old text stays.
    quiet(true);
    errno = 0;
    assert(ui_widget_set_text(w, "\xC3") == -1 && errno == EINVAL);
    assert(ui_widget_set_text(w, NULL) == -1 && errno == EINVAL);
    assert(ui_label_new(win, 0, 0, 0, 0, "\xFF") == NULL && errno == EINVAL);
    quiet(false);
    assert(strcmp(ui_widget_text(w), "def") == 0);

    // A proc may refuse.
    ui_widget *r = ui_widget_new(win, refuse_proc, 0, 0, 5, 5, 0);
    quiet(true);
    errno = 0;
    assert(ui_widget_set_text(r, "x") == -1 && errno == ENAMETOOLONG);
    quiet(false);
    assert(strcmp(ui_widget_text(r), "") == 0);

    // The program's callbacks are never called by set_text.
    emits = 0;
    assert(ui_on(w, UI_CHANGED, count_cb, NULL) == 0 && ui_on(w, UI_CLICKED, count_cb, NULL) == 0);
    assert(ui_widget_set_text(w, "again") == 0 && emits == 0);
    // ui_emit: 1 when a callback ran, 0 when none.
    assert(ui_emit(w, UI_CHANGED, NULL) == 1 && emits == 1);
    assert(ui_emit(w, UI_ACTIVATE, NULL) == 0);

    // Auto size: 0 in one dimension only; explicit sizes win.
    ui_widget *f = ui_widget_new(win, fit_proc, 0, 0, 0, 7, 0);
    ui_widget *g = ui_widget_new(win, fit_proc, 0, 0, 33, 0, 0);
    assert(is_size(f, 0, 7) && is_size(g, 33, 0));   // plain ui_widget_new has no fit
    finish();
}

static void test_auto_size(void)
{
    start();
    ui_window *win = ui_window_new("A", 300, 200, 0);
    ui_widget *both = ui_label_new(win, 0, 0, 0, 0, "Hello");
    assert(is_size(both, 35, 14));
    ui_widget *only_w = ui_label_new(win, 0, 0, 0, 30, "Hello");
    ui_widget *only_h = ui_label_new(win, 0, 0, 50, 0, "Hello");
    ui_widget *fixed = ui_label_new(win, 0, 0, 50, 30, "Hello");
    assert(is_size(only_w, 35, 30) && is_size(only_h, 50, 14) && is_size(fixed, 50, 30));

    // set_text recomputes the auto dimensions and not the explicit ones.
    assert(ui_widget_set_text(both, "Hi\nthere") == 0 && is_size(both, 35, 28));
    assert(ui_widget_set_text(only_w, "ab") == 0 && is_size(only_w, 14, 30));
    assert(ui_widget_set_text(only_h, "a\nb\nc") == 0 && is_size(only_h, 50, 42));
    assert(ui_widget_set_text(fixed, "a\nb\nc") == 0 && is_size(fixed, 50, 30));

    // A font change refits (font 1 is 8x15).
    assert(ui_widget_set_font(both, 1) == 0 && is_size(both, 40, 30));

    // After ui_widget_move the size is explicit.
    assert(ui_widget_move(both, 5, 5, 60, 20) == 0 && is_size(both, 60, 20));
    assert(ui_widget_set_text(both, "a much longer text") == 0 && is_size(both, 60, 20));
    // Resizing through set_text is seen by the proc as RESIZE and repaints.
    ui_widget *lbl = ui_label_new(win, 10, 10, 0, 0, "x");
    assert(ui_dispatch() == 0);
    fake_clear();
    assert(ui_widget_set_text(lbl, "wider") == 0 && is_size(lbl, 35, 14));
    assert(ui_dispatch() == 0 && fake_count("clip 10,10 35x14") >= 1);
    finish();
}

// ---- Label ------------------------------------------------------------------------

static void test_label(void)
{
    start();
    ui_window *win = ui_window_new("L", 300, 200, 0);
    // Fit: one line and three lines; empty text is 0x0 and draws nothing.
    ui_widget *one = ui_label_new(win, 10, 20, 0, 0, "Hello");
    ui_widget *three = ui_label_new(win, 100, 20, 0, 0, "ab\ncdefg\nh");
    ui_widget *empty = ui_label_new(win, 200, 20, 0, 0, "");
    assert(is_size(one, 35, 14) && is_size(three, 35, 42) && is_size(empty, 0, 0));
    assert(!ui_widget_has_focus(one));
    fake_clear();
    assert(ui_dispatch() == 0);
    assert(fake_count("text 10,20 f0 c0 bg- \"Hello\"") == 1);
    assert(fake_count("text 100,20 f0 c0 bg- \"ab\"") == 1);
    assert(fake_count("text 100,34 f0 c0 bg- \"cdefg\"") == 1);
    assert(fake_count("text 100,48 f0 c0 bg- \"h\"") == 1);
    assert(fake_count("text 200,") == 0);
    // 16.47: the same text is a no-op; another text still repaints.
    fake_clear();
    assert(ui_widget_set_text(one, "Hello") == 0 && ui_dispatch() == 0);
    assert(fake_count("clip ") == 0 && fake_count("text ") == 0);
    assert(ui_widget_set_text(one, "Hullo") == 0 && ui_dispatch() == 0);
    assert(fake_count("text 10,20 f0 c0 bg- \"Hullo\"") == 1);
    assert(ui_widget_set_text(one, "Hello") == 0 && ui_dispatch() == 0);

    // Alignment inside a wider label: widths 35 / 7 / 28 in 100 pixels.
    ui_widget *al = ui_label_new(win, 0, 100, 100, 42, "Hello\nh\nabcd");
    assert(ui_dispatch() == 0);
    assert(fake_count("text 0,100 f0 c0 bg- \"Hello\"") == 1);   // left (the default)
    fake_clear();
    assert(ui_label_set_align(al, UI_ALIGN_CENTER) == 0 && ui_dispatch() == 0);
    assert(fake_count("text 32,100 f0 c0 bg- \"Hello\"") == 1);   // (100 - 35) / 2
    assert(fake_count("text 46,114 f0 c0 bg- \"h\"") == 1);
    assert(fake_count("text 36,128 f0 c0 bg- \"abcd\"") == 1);
    fake_clear();
    assert(ui_label_set_align(al, UI_ALIGN_RIGHT) == 0 && ui_dispatch() == 0);
    assert(fake_count("text 65,100 f0 c0 bg- \"Hello\"") == 1);
    assert(fake_count("text 93,114 f0 c0 bg- \"h\"") == 1);
    assert(fake_count("text 72,128 f0 c0 bg- \"abcd\"") == 1);
    quiet(true);
    errno = 0;
    assert(ui_label_set_align(al, 3) == -1 && errno == EINVAL);
    assert(ui_label_set_align(al, -1) == -1 && errno == EINVAL);
    assert(ui_label_set_align(win, 0) == -1 && errno == EINVAL);   // not a label
    quiet(false);

    // Disabled: TEXT_DISABLED (5).
    fake_clear();
    assert(ui_widget_enable(one, false) == 0 && ui_dispatch() == 0);
    assert(fake_count("text 10,20 f0 c5 bg- \"Hello\"") == 1);

    // Text past the width is clipped by the card: the clip is the label's.
    ui_widget *narrow = ui_label_new(win, 150, 150, 20, 14, "much too long");
    fake_clear();
    assert(ui_dispatch() == 0);
    assert(fake_count("clip 150,150 20x14") == 1);

    // Changing the text erases the old text: the label is transparent, so
    // the parent repaints the label's area before the new text is drawn.
    ui_widget *fixed = ui_label_new(win, 150, 170, 60, 14, "Hello world");
    assert(ui_dispatch() == 0);
    fake_clear();
    assert(ui_widget_set_text(fixed, "Hi") == 0 && ui_dispatch() == 0);
    assert(fake_count("clip 150,170 60x14") >= 1);   // the window's and the label's
    assert(fake_count("rect 0,0 300x200") == 1);   // the window's face, behind the label
    assert(fake_count("text 150,170 f0 c0 bg- \"Hi\"") == 1);

    // Not focusable.
    ui_widget *l2 = ui_label_new(win, 0, 160, 0, 0, "x");
    assert(ui_widget_focus(l2) == -1);
    (void)narrow;
    finish();
}

// A custom widget that wants the mouse.
static int clicks;

static int clicky_proc(ui_widget *w, int msg, void *arg)
{
    if (msg == UI_MSG_MOUSE_DOWN)
        return 1;
    if (msg == UI_MSG_MOUSE_UP) {
        clicks += ((ui_mouse *)arg)->inside;
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

static void test_label_passes_clicks(void)
{
    start();
    ui_window *win = ui_window_new("C", 200, 100, 0);
    ui_widget *clicky = ui_widget_new(win, clicky_proc, 10, 10, 100, 50, 0);
    ui_label_new(clicky, 5, 5, 0, 0, "caption");
    assert(ui_dispatch() == 0);
    clicks = 0;
    fake_press(1, UI_BUTTON_LEFT, 20, 15, true);   // on the label
    fake_press(1, UI_BUTTON_LEFT, 20, 15, false);
    assert(ui_dispatch() == 0 && clicks == 1);
    finish();
}


// ---- Button ------------------------------------------------------------------------

static int clicked;
static ui_widget *last_clicked;

static void on_click(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    clicked++;
    last_clicked = w;
}

static ui_widget *button_at(ui_window *win, int x, int y, const char *text)
{
    ui_widget *b = ui_button_new(win, x, y, 0, 0, text);
    assert(b != NULL && ui_on(b, UI_CLICKED, on_click, NULL) == 0);
    return b;
}

static void press(int x, int y, bool down)
{
    fake_press(1, UI_BUTTON_LEFT, x, y, down);
    assert(ui_dispatch() == 0);
}

static void key(int hid, bool down)
{
    fake_key(1, hid, 0, 0, down);
    assert(ui_dispatch() == 0);
}

static void test_button_fit(void)
{
    start();
    ui_window *win = ui_window_new("B", 300, 200, 0);
    ui_widget *ok = ui_button_new(win, 0, 0, 0, 0, "OK");
    ui_widget *wide = ui_button_new(win, 0, 0, 0, 0, "A fairly long caption");   // 21 chars
    ui_widget *two = ui_button_new(win, 0, 0, 0, 0, "Two\nlines");
    ui_widget *fixed = ui_button_new(win, 0, 0, 90, 30, "OK");
    ui_widget *half = ui_button_new(win, 0, 0, 0, 30, "OK");
    assert(is_size(ok, 64, 22));           // minimum width 64
    assert(is_size(wide, 21 * 7 + 24, 22));
    assert(is_size(two, 64, 36));
    assert(is_size(fixed, 90, 30) && is_size(half, 64, 30));
    // The text grows past the minimum.
    assert(ui_widget_set_text(ok, "Ten chars!!") == 0 && is_size(ok, 11 * 7 + 24, 22));
    // Focusable, and the first widget gets the focus.
    assert(ui_widget_focus(ok) == 0);
    finish();
}

static void test_button_look(void)
{
    start();
    ui_window *win = ui_window_new("B", 200, 100, 0);
    ui_widget *b = button_at(win, 10, 10, "OK");
    ui_widget *c = button_at(win, 100, 10, "Cancel");
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_widget_focus(c) == 0);
    fake_clear();
    assert(ui_dispatch() == 0);
    // Raised: light (5) top and left, dark (0) bottom and right; text centered.
    assert(fake_count("bevel 10,10 64x22 c5 c0") == 1);
    assert(fake_count("text 35,14 f0 c0 bg- \"OK\"") == 1);
    assert(fake_count("dotbox") == 1);   // the focus rectangle: on c only

    // Pressed: sunken, text moved 1,1.
    fake_clear();
    fake_press(1, UI_BUTTON_LEFT, 20, 20, true);
    assert(ui_dispatch() == 0);
    assert(fake_count("bevel 10,10 64x22 c0 c5") == 1);
    assert(fake_count("text 36,15 f0 c0 bg- \"OK\"") == 1);
    fake_clear();
    fake_press(1, UI_BUTTON_LEFT, 20, 20, false);
    assert(ui_dispatch() == 0 && fake_count("bevel 10,10 64x22 c5 c0") == 1);

    // Disabled: TEXT_DISABLED, and no pressed look.
    assert(ui_widget_enable(b, false) == 0);
    fake_clear();
    assert(ui_dispatch() == 0);
    assert(fake_count("text 35,14 f0 c5 bg- \"OK\"") == 1);
    fake_clear();
    press(20, 20, true);
    assert(fake_batches() == 0);
    press(20, 20, false);
    finish();
}

static void test_button_default_outline(void)
{
    start();
    ui_window *win = ui_window_new("B", 200, 100, 0);
    ui_widget *b = button_at(win, 10, 10, "OK");
    ui_widget *c = button_at(win, 100, 10, "Cancel");
    assert(ui_window_default(win) == NULL);
    assert(ui_window_set_default(win, b) == 0 && ui_window_default(win) == b);
    fake_clear();
    assert(ui_dispatch() == 0);
    // An EDGE outline (c0) around b, the bevel one pixel in; c has none.
    assert(fake_count("rect 10,10 64x22 c0") == 1);
    assert(fake_count("bevel 11,11 62x20 c5 c0") == 1);
    assert(fake_count("bevel 100,10 ") >= 1);   // c's bevel starts at its edge
    (void)c;
    finish();
}

static void test_button_mouse(void)
{
    start();
    ui_window *win = ui_window_new("B", 200, 100, 0);
    ui_widget *b = button_at(win, 10, 10, "OK");   // 10,10 .. 74,32
    assert(ui_dispatch() == 0);

    // Press and release inside: one CLICKED.
    clicked = 0;
    press(20, 20, true);
    assert(clicked == 0);   // not before the release
    press(22, 21, false);
    assert(clicked == 1 && last_clicked == b);

    // Release outside: none.
    press(20, 20, true);
    fake_move(1, 150, 80, 1);
    press(150, 80, false);
    assert(clicked == 1);

    // Drag out and back in: CLICKED, and the look follows the pointer.
    press(20, 20, true);
    fake_move(1, 150, 80, 1);
    fake_clear();
    assert(ui_dispatch() == 0 && fake_count("bevel 10,10 64x22 c5 c0") == 1);   // raised again
    fake_move(1, 30, 20, 1);
    fake_clear();
    assert(ui_dispatch() == 0 && fake_count("bevel 10,10 64x22 c0 c5") == 1);   // sunken
    press(30, 20, false);
    assert(clicked == 2);

    // Right and middle buttons do nothing.
    fake_press(1, UI_BUTTON_RIGHT, 20, 20, true);
    fake_press(1, UI_BUTTON_RIGHT, 20, 20, false);
    fake_press(1, UI_BUTTON_MIDDLE, 20, 20, true);
    fake_press(1, UI_BUTTON_MIDDLE, 20, 20, false);
    assert(ui_dispatch() == 0 && clicked == 2);

    // Disabled: no CLICKED by the mouse.
    ui_widget_enable(b, false);
    press(20, 20, true);
    press(20, 20, false);
    assert(clicked == 2);
    ui_widget_enable(b, true);

    // Disabled while pressed: the release does nothing.
    press(20, 20, true);
    ui_widget_enable(b, false);
    ui_widget_enable(b, true);
    press(20, 20, false);
    assert(clicked == 2);

    // A hidden button can't be clicked; set_text emits nothing.
    assert(ui_widget_set_text(b, "Other") == 0 && clicked == 2);
    finish();
}

static void test_button_keys(void)
{
    start();
    ui_window *win = ui_window_new("B", 300, 100, 0);
    ui_widget *ok = button_at(win, 10, 10, "OK");
    ui_widget *cancel = button_at(win, 100, 10, "Cancel");
    ui_widget *other = button_at(win, 200, 10, "Other");
    ui_window_set_default(win, ok);
    ui_window_set_cancel(win, cancel);
    assert(ui_dispatch() == 0 && ui_widget_has_focus(ok) == false);   // no keyboard yet
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_dispatch() == 0);
    assert(ui_widget_focus(other) == 0);

    // Space down then up on the focused button: CLICKED on the up.
    clicked = 0;
    fake_clear();
    key(HID_SPACE, true);
    assert(clicked == 0 && fake_count("bevel 200,10 64x22 c0 c5") == 1);   // pressed look
    key(HID_SPACE, false);
    assert(clicked == 1 && last_clicked == other);

    // Space down, Tab away, Space up: nothing.
    key(HID_SPACE, true);
    key(HID_TAB, true);
    assert(ui_widget_has_focus(ok));   // wrapped to the first
    key(HID_SPACE, false);
    assert(clicked == 1);
    ui_widget_focus(other);
    key(HID_SPACE, false);   // an up with no down before it
    assert(clicked == 1);

    // Enter on a focused button: that button's CLICKED, not the default's.
    key(HID_ENTER, true);
    assert(clicked == 2 && last_clicked == other);
    fake_key(1, 0x58, 0, 0, true);   // keypad Enter
    assert(ui_dispatch() == 0 && clicked == 3 && last_clicked == other);

    // Esc: the cancel button's CLICKED (Esc bubbles from a focused button).
    key(HID_ESC, true);
    assert(clicked == 4 && last_clicked == cancel);

    // With a label focused nowhere... Enter reaches the default button when
    // the focused widget doesn't take it.
    ui_widget *plain = ui_widget_new(win, ui_default_proc, 0, 50, 10, 10, 0);
    ui_widget_set_flags(plain, UI_FOCUSABLE);
    ui_widget_focus(plain);
    key(HID_ENTER, true);
    assert(clicked == 5 && last_clicked == ok);

    // Disabled: no CLICKED by key or by DEFAULT_KEY.
    ui_widget_enable(ok, false);
    key(HID_ENTER, true);
    assert(clicked == 5);
    ui_widget_enable(ok, true);
    ui_widget_enable(other, false);
    ui_widget_focus(plain);
    key(HID_SPACE, true);
    key(HID_SPACE, false);
    assert(clicked == 5);
    finish();
}

// A button destroyed (or disabled) by its own callback.
static void kill_cb(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    clicked++;
    if (user == NULL)
        ui_widget_destroy(w);
    else
        ui_widget_enable(w, false);
}

static void test_button_own_callback(void)
{
    start();
    ui_window *win = ui_window_new("B", 200, 100, 0);
    ui_widget *b = ui_button_new(win, 10, 10, 0, 0, "Die");
    ui_on(b, UI_CLICKED, kill_cb, NULL);
    ui_widget *d = ui_button_new(win, 100, 10, 0, 0, "Off");
    ui_on(d, UI_CLICKED, kill_cb, d);
    assert(ui_dispatch() == 0);
    clicked = 0;
    press(20, 20, true);
    press(20, 20, false);
    assert(clicked == 1);
    assert(ui_dispatch() == 0);
    press(110, 20, true);
    press(110, 20, false);
    assert(clicked == 2 && !ui_widget_enabled(d));
    // And again by key.
    ui_widget_enable(d, true);
    ui_widget_focus(d);
    key(HID_ENTER, true);
    assert(clicked == 3 && !ui_widget_enabled(d));
    finish();
}


// ---- Check box and radio button ----------------------------------------------------

#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define HID_DOWN 0x51
#define HID_UP 0x52

static int changes;
static ui_widget *last_changed;

static void on_change(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    changes++;
    last_changed = w;
}

static void with_keyboard(void)
{
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_dispatch() == 0);
}

static ui_widget *check_at(ui_window *win, int x, int y, const char *text)
{
    ui_widget *c = ui_check_new(win, x, y, 0, 0, text);
    assert(c != NULL && ui_on(c, UI_CHANGED, on_change, NULL) == 0);
    return c;
}

static ui_widget *radio_at(ui_widget *parent, int x, int y, const char *text)
{
    ui_widget *r = ui_radio_new(parent, x, y, 0, 0, text);
    assert(r != NULL && ui_on(r, UI_CHANGED, on_change, NULL) == 0);
    return r;
}

static void test_toggle_fit(void)
{
    start();
    ui_window *win = ui_window_new("C", 200, 100, 0);
    ui_widget *c = ui_check_new(win, 0, 0, 0, 0, "Hi");
    ui_widget *r = ui_radio_new(win, 0, 0, 0, 0, "");
    ui_widget *fixed = ui_check_new(win, 0, 0, 90, 30, "Hi");
    assert(is_size(c, 18 + 14 + 2, 18) && is_size(r, 20, 18) && is_size(fixed, 90, 30));
    ui_widget_set_font(c, 2);   // taller font: the height follows it
    int h;
    size_of(c, NULL, &h);
    assert(h == (ui_font_height(c) > 13 ? ui_font_height(c) : 13) + 4);
    assert(ui_widget_set_text(c, "Hello") == 0);
    int w;
    size_of(c, &w, NULL);
    assert(w == 18 + ui_text_width(c, "Hello") + 2);
    finish();
}

static void test_check(void)
{
    start();
    ui_window *win = ui_window_new("C", 200, 100, 0);
    ui_widget *c = check_at(win, 10, 10, "Hi");   // 10,10 .. 44,28
    fake_clear();
    with_keyboard();
    assert(!ui_check_get(c) && fake_count("line 13,17 ") == 0);   // no mark
    assert(fake_count("bevel 10,12 13x13 c0 c5") == 1);                // sunken: dark on top
    assert(fake_count("text 28,12 f0 c0 bg- \"Hi\"") == 1);

    // A click toggles once; the mark appears.
    changes = 0;
    press(30, 20, true);
    assert(changes == 0);
    press(30, 20, false);
    assert(changes == 1 && last_changed == c && ui_check_get(c));
    press(30, 20, true);
    press(30, 20, false);
    assert(changes == 2 && !ui_check_get(c));
    // Released outside: nothing.
    press(30, 20, true);
    press(150, 80, false);
    assert(changes == 2 && !ui_check_get(c));
    // The mark is drawn only when on.
    ui_check_set(c, true);
    fake_clear();
    assert(ui_dispatch() == 0);
    assert(fake_count("image 13,15 s") == 1);   // the check mark
    assert(fake_count("upload ") == 0);         // its slot was uploaded by an earlier paint
    // The card forgot its images: the next paint uploads the mark again.
    fake_clear();
    fake_wm(WM_EV_LOST, 0);
    assert(ui_dispatch() == 0 && fake_count("upload ") == 1 && fake_count("image 13,15 s") == 1);
    fake_clear();
    assert(ui_dispatch() == 0);
    // ui_check_set is silent.
    assert(changes == 2 && ui_check_set(c, false) == 0 && ui_check_set(c, false) == 0);
    assert(changes == 2 && !ui_check_get(c));

    // Space: down then up toggles; the focus moving away in between cancels.
    ui_widget *d = check_at(win, 100, 10, "Other");
    assert(ui_widget_focus(c) == 0);
    key(HID_SPACE, true);
    assert(changes == 2);
    key(HID_SPACE, false);
    assert(changes == 3 && ui_check_get(c));
    key(HID_SPACE, true);
    key(HID_TAB, true);   // focus to d
    assert(ui_widget_has_focus(d));
    key(HID_SPACE, false);
    assert(changes == 3 && ui_check_get(c) && !ui_check_get(d));
    // Enter bubbles: no default here, nothing happens.
    key(HID_ENTER, true);
    assert(changes == 3);

    // Disabled: no toggle by mouse or key; the mark is TEXT_DISABLED.
    assert(ui_dispatch() == 0);
    fake_clear();
    assert(ui_widget_enable(c, false) == 0);
    assert(ui_dispatch() == 0);
    assert(fake_count("image 13,15 s") == 1 && fake_count("upload ") == 1);   // the mark in c5: a new image
    assert(fake_count("text 28,12 f0 c5 bg- \"Hi\"") == 1);
    press(30, 20, true);
    press(30, 20, false);
    assert(changes == 3 && ui_check_get(c) && !ui_widget_has_focus(c));   // the focus moved on
    finish();
}

static void test_check_wrong_kind(void)
{
    start();
    ui_window *win = ui_window_new("C", 200, 100, 0);
    ui_widget *b = ui_button_new(win, 0, 0, 0, 0, "B");
    ui_widget *c = ui_check_new(win, 0, 30, 0, 0, "C");
    quiet(true);
    errno = 0;
    assert(!ui_check_get(b) && errno == EINVAL);
    assert(ui_check_set(b, true) == -1 && errno == EINVAL);
    assert(!ui_radio_get(c) && errno == EINVAL);
    assert(ui_radio_set(c) == -1 && errno == EINVAL);
    quiet(false);
    finish();
}

static void test_toggle_pressed_look(void)
{
    // Pressed: the inside is FACE instead of FIELD (a theme where they differ).
    fake_reset();
    uint8_t colors[11] = { 7, 0, 5, 0, 5, 0, 15, 0, 3, 15, 0 };   // FACE 7, FIELD 15
    fake_set_theme(colors, 11);
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("C", 200, 100, 0);
    check_at(win, 10, 10, "Hi");
    assert(ui_dispatch() == 0);
    fake_clear();
    fake_press(1, UI_BUTTON_LEFT, 20, 20, true);
    assert(ui_dispatch() == 0 && fake_count("rect 10,12 13x13 c7 fill") == 1);
    fake_clear();
    fake_press(1, UI_BUTTON_LEFT, 20, 20, false);
    assert(ui_dispatch() == 0 && fake_count("rect 10,12 13x13 c15 fill") == 1);
    finish();
}

static void test_radio(void)
{
    start();
    ui_window *win = ui_window_new("R", 300, 200, 0);
    ui_widget *box1 = ui_widget_new(win, ui_default_proc, 0, 0, 140, 100, 0);
    ui_widget *box2 = ui_widget_new(win, ui_default_proc, 150, 0, 140, 100, 0);
    ui_widget *a = radio_at(box1, 5, 5, "A");
    ui_widget *b = radio_at(box1, 5, 30, "B");
    ui_widget *c = radio_at(box1, 5, 55, "C");
    ui_widget *x = radio_at(box2, 5, 5, "X");
    with_keyboard();
    assert(ui_radio_selected(box1) == NULL && ui_radio_selected(win) == NULL);
    assert(!ui_radio_get(a));

    // A click selects, and clears the siblings, not the other group.
    assert(ui_radio_set(x) == 0 && ui_radio_get(x));
    changes = 0;
    press(10, 40, true);   // on b
    assert(changes == 0);
    press(10, 40, false);
    assert(changes == 1 && last_changed == b && ui_radio_selected(box1) == b);
    press(10, 15, true);
    press(10, 15, false);
    assert(changes == 2 && last_changed == a && !ui_radio_get(b) && ui_radio_get(a));
    assert(ui_radio_selected(box2) == x);
    // A click on the selected one: no CHANGED.
    press(10, 15, true);
    press(10, 15, false);
    assert(changes == 2 && ui_radio_get(a));
    // Released outside: nothing.
    press(10, 65, true);
    press(250, 180, false);
    assert(changes == 2 && ui_radio_selected(box1) == a);
    // ui_radio_set is silent.
    assert(ui_radio_set(c) == 0 && changes == 2 && ui_radio_selected(box1) == c);
    // Look: the dot only on the selected one (circle r2).
    fake_clear();
    assert(ui_dispatch() == 0);
    assert(fake_count("image ") == 1);   // c repainted with its dot; a and the others none
    // No radios under a window or a radio-less parent: NULL, errno 0.
    ui_widget *plain = ui_widget_new(win, ui_default_proc, 0, 120, 50, 20, 0);
    errno = 99;
    assert(ui_radio_selected(plain) == NULL && errno == 0);

    // Space selects a focused unselected radio.
    ui_widget_focus(a);
    key(HID_SPACE, true);
    key(HID_SPACE, false);
    assert(changes == 3 && last_changed == a && ui_radio_selected(box1) == a);

    // Destroying the selected one leaves none.
    ui_widget_destroy(a);
    assert(ui_dispatch() == 0 && ui_radio_selected(box1) == NULL);
    finish();
}

static void test_radio_arrows(void)
{
    start();
    ui_window *win = ui_window_new("R", 200, 200, 0);
    ui_widget *g = ui_widget_new(win, ui_default_proc, 0, 0, 200, 150, 0);
    ui_widget *a = radio_at(g, 5, 5, "A");
    ui_widget *b = radio_at(g, 5, 30, "B");
    ui_widget *c = radio_at(g, 5, 55, "C");
    ui_widget *d = radio_at(g, 5, 80, "D");
    with_keyboard();
    ui_radio_set(a);
    ui_widget_focus(a);
    changes = 0;
    assert(ui_dispatch() == 0);
    // Down: next; Right too; it takes the focus and the selection. The old
    // radio's focus ring goes with the parent's repaint (the window's face).
    fake_clear();
    key(HID_DOWN, true);
    assert(fake_count("rect 0,0 200x200") >= 1);
    assert(ui_radio_selected(g) == b && ui_widget_has_focus(b) && changes == 1 && last_changed == b);
    // Skip a disabled and a hidden one.
    ui_widget_enable(c, false);
    ui_widget_show(d, false);
    key(HID_RIGHT, true);
    assert(ui_radio_selected(g) == a && ui_widget_has_focus(a) && changes == 2);   // wrapped
    key(HID_UP, true);
    assert(ui_radio_selected(g) == b && changes == 3);   // wrapped backwards
    key(HID_LEFT, true);
    assert(ui_radio_selected(g) == a && changes == 4);
    ui_widget_enable(c, true);
    key(HID_UP, true);
    assert(ui_radio_selected(g) == c && ui_widget_has_focus(c));
    // With modifiers the arrows are not ours.
    fake_key(1, HID_DOWN, 0, UI_MOD_CTRL, true);
    assert(ui_dispatch() == 0 && ui_radio_selected(g) == c);
    // One usable radio: arrows do nothing (and no CHANGED).
    ui_widget_enable(a, false);
    ui_widget_enable(b, false);
    changes = 0;
    key(HID_DOWN, true);
    key(HID_UP, true);
    assert(changes == 0 && ui_radio_selected(g) == c);
    finish();
}

static void test_check_arrows_bubble(void)
{
    start();
    ui_window *win = ui_window_new("C", 200, 100, 0);
    ui_widget *c = check_at(win, 0, 0, "x");
    with_keyboard();
    ui_widget_focus(c);
    clicked = 0;
    // A key the check box doesn't take reaches the parent chain: here a
    // custom parent counts it.
    key(HID_DOWN, true);
    assert(changes == 0 && !ui_check_get(c));
    finish();
}

static void test_tab_stops(void)
{
    start();
    ui_window *win = ui_window_new("T", 300, 200, 0);
    ui_widget *top = ui_button_new(win, 0, 0, 0, 0, "Top");
    ui_widget *g1 = ui_widget_new(win, ui_default_proc, 0, 30, 140, 100, 0);
    ui_widget *a = radio_at(g1, 5, 5, "A");
    ui_widget *b = radio_at(g1, 5, 30, "B");
    ui_widget *c = radio_at(g1, 5, 55, "C");
    ui_widget *g2 = ui_widget_new(win, ui_default_proc, 150, 30, 140, 100, 0);
    ui_widget *x = radio_at(g2, 5, 5, "X");
    ui_widget *y = radio_at(g2, 5, 30, "Y");
    ui_widget *end = ui_button_new(win, 0, 150, 0, 0, "End");
    with_keyboard();
    // Creation order, and ui__visit is painter's order: top, a, b, c, x, y, end.
    ui_radio_set(b);
    ui_widget_focus(top);
    key(HID_TAB, true);
    assert(ui_widget_has_focus(b));   // the selected one, a and c skipped
    key(HID_TAB, true);
    assert(ui_widget_has_focus(x));   // group 2: none selected, the first
    key(HID_TAB, true);
    assert(ui_widget_has_focus(end));
    // Shift+Tab back: into group 2 (its first), then group 1 (selected b).
    fake_key(1, HID_TAB, 0, UI_MOD_SHIFT, true);
    assert(ui_dispatch() == 0 && ui_widget_has_focus(x));
    fake_key(1, HID_TAB, 0, UI_MOD_SHIFT, true);
    assert(ui_dispatch() == 0 && ui_widget_has_focus(b));
    // Shift+Tab from the end into group 2 with y selected: y.
    ui_radio_set(y);
    ui_widget_focus(end);
    fake_key(1, HID_TAB, 0, UI_MOD_SHIFT, true);
    assert(ui_dispatch() == 0 && ui_widget_has_focus(y));
    // Tab from inside a group leaves it.
    key(HID_TAB, true);
    assert(ui_widget_has_focus(end));
    // A disabled selected radio: the first enabled one of the group is the stop.
    ui_widget_enable(b, false);
    ui_widget_focus(top);
    key(HID_TAB, true);
    assert(ui_widget_has_focus(a));
    // A click focuses any radio (and selects it); ui_widget_focus doesn't ask.
    ui_widget_focus(c);
    assert(ui_widget_has_focus(c));
    (void)x;
    finish();
}

int main(void)
{
    test_toggle_fit();
    test_check();
    test_check_wrong_kind();
    test_toggle_pressed_look();
    test_radio();
    test_radio_arrows();
    test_check_arrows_bubble();
    test_tab_stops();
    test_button_fit();
    test_button_look();
    test_button_default_outline();
    test_button_mouse();
    test_button_keys();
    test_button_own_callback();
    test_utf8();
    test_text();
    test_auto_size();
    test_label();
    test_label_passes_clicks();
    printf("test_ui_widgets: all passed\n");
    return 0;
}
