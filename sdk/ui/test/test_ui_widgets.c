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

int main(void)
{
    test_utf8();
    test_text();
    test_auto_size();
    test_label();
    test_label_passes_clicks();
    printf("test_ui_widgets: all passed\n");
    return 0;
}
