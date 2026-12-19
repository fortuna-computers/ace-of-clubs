// Host tests for ui_draw_clip, the group box, the image and the progress
// bar (sdk/ui, task 9.2.10) against the fake window manager. Run with
// `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_internal.h"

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

static ui_window *setup(void)
{
    fake_reset();
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("T", 300, 200, 0);
    assert(win != NULL && ui_dispatch() == 0);
    fake_clear();
    return win;
}

static void flush(void)
{
    assert(ui_dispatch() == 0);
}

static void tick(long ms)
{
    fake_advance(ms);
    assert(ui_dispatch() == 0);
}

// ---- ui_draw_clip -------------------------------------------------------------

static int clip_proc(ui_widget *w, int msg, void *arg)
{
    if (msg == UI_MSG_PAINT) {
        int *mode = ui_widget_user(w);
        if (*mode == 0)
            ui_draw_clip(w, 5, 5, 10, 10);
        else if (*mode == 1)
            ui_draw_clip(w, 5, 5, 0, 10);
        else if (*mode == 2)
            ui_draw_clip(w, -20, -20, 200, 200);
        else
            ui_draw_clip(w, 100, 100, 10, 10);
        ui_draw_rect(w, 0, 0, 5, 5, 1, true);
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

static void test_clip(void)
{
    ui_window *win = setup();
    int mode = 0;
    ui_widget *a = ui_widget_new(win, clip_proc, 20, 30, 40, 40, 0);
    ui_widget *b = ui_widget_new(win, ui_default_proc, 100, 30, 40, 40, 0);
    ui_widget_set_user(a, &mode);
    (void)b;
    flush();
    // Its own clip, then the narrower one in window coordinates.
    assert(fake_count("clip 20,30 40x40") == 1 && fake_count("clip 25,35 10x10") == 1);
    // Size 0: a 0-size clip.
    mode = 1;
    fake_clear();
    ui_widget_invalidate(a);
    flush();
    assert(fake_count("clip 0,0 0x0") == 1);
    // Bigger than the widget: its own clip.
    mode = 2;
    fake_clear();
    ui_widget_invalidate(a);
    flush();
    assert(fake_count("clip 20,30 40x40") == 2);
    // Outside the widget: nothing visible.
    mode = 3;
    fake_clear();
    ui_widget_invalidate(a);
    flush();
    assert(fake_count("clip 0,0 0x0") == 1);
    // The next widget in the same flush starts with its own clip.
    mode = 0;
    fake_clear();
    ui_widget_invalidate(a);
    ui_widget_invalidate(b);
    flush();
    assert(fake_count("clip 100,30 40x40") == 1);
    // Outside PAINT: EINVAL.
    quiet(true);
    errno = 0;
    assert(ui_draw_clip(a, 0, 0, 1, 1) == -1 && errno == EINVAL);
    quiet(false);
    ui_exit();
}

// ---- Group box -------------------------------------------------------------------

static int changes;

static void on_changed(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)arg;
    (void)user;
    if (event == UI_CHANGED)
        changes++;
}

static int clicks;

static void on_click(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)arg;
    (void)user;
    if (event == UI_CLICKED)
        clicks++;
}

static void test_group(void)
{
    ui_window *win = setup();
    quiet(true);
    errno = 0;
    assert(ui_group_new(win, 0, 0, 0, 50, "x") == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_group_new(win, 0, 0, 50, 0, "x") == NULL && errno == EINVAL);
    quiet(false);
    ui_widget *g = ui_group_new(win, 10, 10, 100, 60, "Cap\nsecond");
    assert(g != NULL);
    ui_widget *btn = ui_button_new(g, 10, 20, 40, 20, "B");
    flush();
    // Frame twice (dark, then light offset by 1), the caption cutting the top.
    int fh = ui_font_height(g);
    char line[80];
    snprintf(line, sizeof line, "rect 10,%d 99x%d c0", 10 + fh / 2, 60 - 1 - fh / 2);
    assert(fake_count(line) == 1);
    snprintf(line, sizeof line, "rect 11,%d 99x%d c5", 11 + fh / 2, 60 - 1 - fh / 2);
    assert(fake_count(line) == 1);
    snprintf(line, sizeof line, "rect 16,10 25x%d c15 fill", fh);
    assert(fake_count(line) == 1);
    assert(fake_count("text 18,10 f0 c0 bg- \"Cap\"") == 1);
    assert(fake_count("second") == 0);
    // The child is painted after the group and clipped to it, in its own place.
    assert(strstr(fake_log(), "clip 20,30 40x20") > strstr(fake_log(), "text 18,10"));
    // Disabled: TEXT_DISABLED caption, and the child too.
    fake_clear();
    assert(ui_widget_enable(g, false) == 0 && !ui_widget_enabled(btn));
    flush();
    assert(fake_count("text 18,10 f0 c5 bg- \"Cap\"") == 1);
    assert(ui_widget_enable(g, true) == 0 && ui_widget_enabled(btn));
    // Hidden: the child goes with it.
    fake_clear();
    assert(ui_widget_show(g, false) == 0 && !ui_widget_visible(btn));
    assert(ui_widget_show(g, true) == 0);
    // Clicks: on the child it reaches it; on the frame it bubbles (nothing).
    ui_on(btn, UI_CLICKED, on_click, NULL);
    flush();
    clicks = 0;
    fake_press(1, UI_BUTTON_LEFT, 30, 40, true);
    flush();
    fake_press(1, UI_BUTTON_LEFT, 30, 40, false);
    flush();
    assert(clicks == 1);
    fake_press(1, UI_BUTTON_LEFT, 12, 60, true);
    flush();
    fake_press(1, UI_BUTTON_LEFT, 12, 60, false);
    flush();
    assert(clicks == 1);
    ui_exit();

    // No caption: no text, no cut.
    win = setup();
    g = ui_group_new(win, 10, 10, 100, 60, NULL);
    assert(g != NULL);
    flush();
    assert(fake_count("text ") == 0 && fake_count("fill") == 0 && fake_count("rect ") == 2);
    ui_exit();
}

static void test_group_radios(void)
{
    ui_window *win = setup();
    ui_widget *g1 = ui_group_new(win, 0, 0, 100, 80, "One");
    ui_widget *g2 = ui_group_new(win, 120, 0, 100, 80, "Two");
    ui_widget *a1 = ui_radio_new(g1, 5, 20, 0, 0, "a1");
    ui_widget *b1 = ui_radio_new(g1, 5, 40, 0, 0, "b1");
    ui_widget *a2 = ui_radio_new(g2, 5, 20, 0, 0, "a2");
    ui_widget *b2 = ui_radio_new(g2, 5, 40, 0, 0, "b2");
    (void)b2;
    assert(ui_radio_set(a1) == 0 && ui_radio_set(a2) == 0);
    assert(ui_radio_selected(g1) == a1 && ui_radio_selected(g2) == a2);
    assert(ui_radio_set(b1) == 0);
    assert(ui_radio_selected(g1) == b1 && ui_radio_selected(g2) == a2 && ui_radio_get(a2));
    // Arrows in one group leave the other alone.
    ui_on(win, UI_CHANGED, on_changed, NULL);
    assert(ui_widget_focus(a1) == 0);
    fake_key(1, 0x51 /* Down */, 0, 0, true);
    flush();
    assert(ui_radio_selected(g2) == a2);
    ui_exit();
}

// ---- Image -----------------------------------------------------------------------

static void test_image(void)
{
    ui_window *win = setup();
    quiet(true);
    errno = 0;
    assert(ui_image_new(win, 0, 0, 0, 10, 1, 4, 4) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_image_new(win, 0, 0, 10, 0, 1, 4, 4) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_image_new(win, 0, 0, 10, 10, 1024, 4, 4) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_image_new(win, 0, 0, 10, 10, -2, 4, 4) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_image_new(win, 0, 0, 10, 10, 1, -1, 4) == NULL && errno == EINVAL);
    quiet(false);
    // Centered, no frame: 50x40 at (10,20), image 10x10 -> (30,35).
    ui_widget *im = ui_image_new(win, 10, 20, 50, 40, 7, 10, 10);
    assert(im != NULL);
    flush();
    assert(fake_count("image 30,35 s7") == 1 && fake_count("line ") == 0);
    // Larger than the widget: negative offset, centered.
    fake_clear();
    assert(ui_image_set(im, 7, 70, 50) == 0);
    flush();
    assert(fake_count("image 0,15 s7") == 1);
    // A frame: bevel lines, inner area 2 px in, clipped to it.
    fake_clear();
    assert(ui_image_set(im, 8, 10, 10) == 0 && ui_image_set_frame(im, true) == 0);
    flush();
    assert(fake_count("bevel ") == 1 && fake_count("line ") == 0 && fake_count("clip 12,22 46x36") == 1);
    assert(fake_count("image 30,35 s8") == 1);
    fake_clear();
    assert(ui_image_set_frame(im, false) == 0);
    flush();
    assert(fake_count("line ") == 0 && fake_count("image 30,35 s8") == 1);
    // Empty: nothing but the frame.
    fake_clear();
    assert(ui_image_set(im, -1, 0, 0) == 0 && ui_image_set_frame(im, true) == 0);
    flush();
    assert(fake_count("image ") == 0 && fake_count("bevel ") == 1);
    // Bad arguments and the wrong widget.
    quiet(true);
    errno = 0;
    assert(ui_image_set(im, 2000, 1, 1) == -1 && errno == EINVAL);
    ui_widget *other = ui_widget_new(win, ui_default_proc, 0, 0, 5, 5, 0);
    errno = 0;
    assert(ui_image_set(other, 1, 1, 1) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_image_set_frame(other, true) == -1 && errno == EINVAL);
    quiet(false);
    // A click bubbles to the parent (the window).
    ui_on(win, UI_CLICKED, on_click, NULL);
    ui_exit();
}

// ---- Progress bar ------------------------------------------------------------------

// Widget 100x16 at (10,10): inner 96x12 at (12,12).
static ui_widget *bar(ui_window *win)
{
    ui_widget *p = ui_progress_new(win, 10, 10, 100, 16);
    assert(p != NULL);
    flush();
    fake_clear();
    return p;
}

static void paint_bar(ui_widget *p)
{
    fake_clear();
    ui_widget_invalidate(p);
    flush();
}

static void test_progress_values(void)
{
    ui_window *win = setup();
    quiet(true);
    errno = 0;
    assert(ui_progress_new(win, 0, 0, 0, 10) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_progress_new(win, 0, 0, 10, 0) == NULL && errno == EINVAL);
    quiet(false);
    ui_widget *p = bar(win);
    assert(ui_progress_value(p) == 0);
    assert(ui_progress_set(p, 150) == 0 && ui_progress_value(p) == 100);
    assert(ui_progress_set(p, -5) == 0 && ui_progress_value(p) == 0);
    assert(ui_progress_set(p, 40) == 0);
    quiet(true);
    errno = 0;
    assert(ui_progress_set_range(p, 10, 10) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_progress_set_range(p, 10, 5) == -1 && errno == EINVAL);
    quiet(false);
    assert(ui_progress_value(p) == 40);   // the range stayed 0-100
    assert(ui_progress_set_range(p, 0, 20) == 0 && ui_progress_value(p) == 20);
    assert(ui_progress_set_range(p, 50, 60) == 0 && ui_progress_value(p) == 50);
    quiet(true);
    ui_widget *other = ui_widget_new(win, ui_default_proc, 0, 0, 5, 5, 0);
    errno = 0;
    assert(ui_progress_value(other) == -1 && errno == EINVAL);
    quiet(false);
    ui_exit();
}

static void test_progress_paint(void)
{
    ui_window *win = setup();
    ui_widget *p = bar(win);
    paint_bar(p);
    assert(fake_count("rect 12,12 96x12 c15 fill") == 1);   // the field
    assert(fake_count("rect 12,12 0x12 c3") == 0);           // nothing to fill
    assert(ui_progress_set(p, 50) == 0);
    paint_bar(p);
    assert(fake_count("rect 12,12 48x12 c3 fill") == 1);
    assert(ui_progress_set(p, 100) == 0);
    paint_bar(p);
    assert(fake_count("rect 12,12 96x12 c3 fill") == 1);
    assert(ui_progress_set_range(p, -50, 50) == 0 && ui_progress_set(p, 0) == 0);
    paint_bar(p);
    assert(fake_count("rect 12,12 48x12 c3 fill") == 1);
    assert(ui_progress_set(p, -50) == 0 && ui_progress_set(p, 50) == 0);
    paint_bar(p);
    assert(fake_count("rect 12,12 96x12 c3 fill") == 1);
    // A full int range: no overflow.
    assert(ui_progress_set_range(p, 0, INT_MAX) == 0 && ui_progress_set(p, INT_MAX / 2) == 0);
    paint_bar(p);
    assert(fake_count("rect 12,12 47x12 c3 fill") == 1);
    assert(ui_progress_set_range(p, INT_MIN, INT_MAX) == 0 && ui_progress_set(p, 0) == 0);
    paint_bar(p);
    assert(fake_count("rect 12,12 48x12 c3 fill") == 1);
    // The same value again: no repaint.
    fake_clear();
    assert(ui_progress_set(p, 0) == 0);
    flush();
    assert(fake_batches() == 0);
    // Disabled: TEXT_DISABLED fill.
    assert(ui_progress_set_range(p, 0, 100) == 0 && ui_progress_set(p, 50) == 0);
    assert(ui_widget_enable(p, false) == 0);
    paint_bar(p);
    assert(fake_count("rect 12,12 48x12 c5 fill") == 1);
    ui_exit();
}

static void test_progress_text(void)
{
    ui_window *win = setup();
    ui_widget *p = bar(win);
    assert(ui_progress_set_text(p, true) == 0);
    int fh = ui_font_height(p);
    char line[80];
    // 0%: both clips, both texts.
    paint_bar(p);
    assert(fake_count("text ") == 2 && fake_count("\"0%\"") == 2);
    assert(fake_count("clip 0,0 0x0") == 1 && fake_count("clip 12,12 96x12") == 1);
    assert(strstr(fake_log(), "c15 bg- \"0%\"") != NULL && strstr(fake_log(), "c0 bg- \"0%\"") != NULL);
    // 50%: filled part HIGHLIGHT_TEXT, the rest FIELD_TEXT, same position.
    assert(ui_progress_set(p, 50) == 0);
    paint_bar(p);
    assert(fake_count("clip 12,12 48x12") == 1 && fake_count("clip 60,12 48x12") == 1);
    int tx = 12 + (96 - ui_text_width(p, "50%")) / 2, ty = 12 + (12 - fh) / 2;
    snprintf(line, sizeof line, "text %d,%d f0 c15 bg- \"50%%\"", tx, ty);
    assert(fake_count(line) == 1);
    snprintf(line, sizeof line, "text %d,%d f0 c0 bg- \"50%%\"", tx, ty);
    assert(fake_count(line) == 1);
    assert(strstr(fake_log(), "c15 bg- \"50%\"") < strstr(fake_log(), "c0 bg- \"50%\""));
    // 100%.
    assert(ui_progress_set(p, 100) == 0);
    paint_bar(p);
    assert(fake_count("\"100%\"") == 2);
    // Rounded down.
    assert(ui_progress_set_range(p, 0, 3) == 0 && ui_progress_set(p, 1) == 0);
    paint_bar(p);
    assert(fake_count("\"33%\"") == 2);
    // Off: no text.
    assert(ui_progress_set_text(p, false) == 0);
    paint_bar(p);
    assert(fake_count("text ") == 0);
    ui_exit();
}

static void test_progress_busy(void)
{
    ui_window *win = setup();
    ui_widget *p = bar(win);
    assert(ui_next_timeout() == -1);
    assert(ui_progress_set_text(p, true) == 0 && ui_progress_set(p, 50) == 0);
    assert(ui_progress_set_busy(p, true) == 0);
    assert(ui_next_timeout() == 50);
    // The block: a quarter of 96 = 24 px, at 0; no text while busy.
    paint_bar(p);
    assert(fake_count("rect 12,12 24x12 c3 fill") == 1 && fake_count("text ") == 0);
    tick(50);
    fake_clear();
    ui_widget_invalidate(p);
    flush();
    assert(fake_count("rect 16,12 24x12 c3 fill") == 1);
    // It reaches the end (room 72) and bounces back.
    for (int i = 0; i < 17; i++)   // 4 + 17 * 4 = 72
        tick(50);
    paint_bar(p);
    assert(fake_count("rect 84,12 24x12 c3 fill") == 1);
    tick(50);
    paint_bar(p);
    assert(fake_count("rect 80,12 24x12 c3 fill") == 1);
    for (int i = 0; i < 17; i++)
        tick(50);
    paint_bar(p);
    assert(fake_count("rect 12,12 24x12 c3 fill") == 1);
    tick(50);
    paint_bar(p);
    assert(fake_count("rect 16,12 24x12 c3 fill") == 1);
    // Off: the timer goes, the value shows again.
    assert(ui_progress_set_busy(p, false) == 0 && ui_next_timeout() == -1);
    paint_bar(p);
    assert(fake_count("rect 12,12 48x12 c3 fill") == 1 && fake_count("\"50%\"") == 2);
    // On twice: one timer.
    assert(ui_progress_set_busy(p, true) == 0 && ui_progress_set_busy(p, true) == 0);
    assert(ui_progress_set_busy(p, false) == 0 && ui_next_timeout() == -1);
    // Destroyed while busy: the timer goes with it.
    assert(ui_progress_set_busy(p, true) == 0 && ui_next_timeout() == 50);
    assert(ui_widget_destroy(p) == 0);
    flush();
    assert(ui_next_timeout() == -1);
    tick(500);
    // A narrow bar: the block is at least 8 px.
    ui_widget *n = ui_progress_new(win, 10, 50, 20, 16);
    assert(ui_progress_set_busy(n, true) == 0);
    tick(50);
    tick(50);
    fake_clear();
    ui_widget_invalidate(n);
    flush();
    assert(fake_count("rect 20,52 8x12 c3 fill") == 1);   // inner 16: block 8, room 8
    ui_exit();
}

int main(void)
{
    test_clip();
    test_group();
    test_group_radios();
    test_image();
    test_progress_values();
    test_progress_paint();
    test_progress_text();
    test_progress_busy();
    printf("test_ui_group: all passed\n");
    return 0;
}
