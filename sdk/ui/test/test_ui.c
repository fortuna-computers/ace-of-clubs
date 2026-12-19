// Host unit tests for the widget library (sdk/ui, task 9.2.1), against the
// fake window manager (fake_backend.h). Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <poll.h>
#include <unistd.h>

#include "fake_backend.h"
#include "../ui_internal.h"
#include "ui.h"

#define HID_TAB 0x2B
#define HID_ENTER 0x28
#define HID_ESC 0x29
#define HID_A 0x04

// ---- A probe widget: records its messages ---------------------------------------

static char msgs[16384];

static void note(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void note(const char *fmt, ...)
{
    size_t n = strlen(msgs);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msgs + n, sizeof msgs - n, fmt, ap);
    va_end(ap);
    n = strlen(msgs);
    if (n + 1 < sizeof msgs)
        strcat(msgs, ";");
}

static void msgs_clear(void)
{
    msgs[0] = '\0';
}

static bool seen(const char *s)
{
    return strstr(msgs, s) != NULL;
}

typedef struct {
    const char *name;
    unsigned handles;   // bit n: returns 1 for message n
} probe;

static const char *names[] = {
    [UI_MSG_CREATE] = "CREATE", [UI_MSG_DESTROY] = "DESTROY", [UI_MSG_PAINT] = "PAINT",
    [UI_MSG_MOUSE_DOWN] = "DOWN", [UI_MSG_MOUSE_UP] = "UP", [UI_MSG_MOUSE_MOVE] = "MOVE",
    [UI_MSG_WHEEL] = "WHEEL", [UI_MSG_ENTER] = "ENTER", [UI_MSG_LEAVE] = "LEAVE",
    [UI_MSG_KEY_DOWN] = "KEYDOWN", [UI_MSG_KEY_UP] = "KEYUP", [UI_MSG_CHAR] = "CHAR",
    [UI_MSG_FOCUS_IN] = "FIN", [UI_MSG_FOCUS_OUT] = "FOUT", [UI_MSG_RESIZE] = "RESIZE",
    [UI_MSG_ENABLE] = "ENABLE", [UI_MSG_THEME] = "THEME", [UI_MSG_DEFAULT_KEY] = "DEFKEY",
};

static const char *creating;   // the name of the probe being created

static int probe_proc(ui_widget *w, int msg, void *arg)
{
    probe *p = ui_widget_data(w);
    if (msg == UI_MSG_TAB_STOP)   // asked on every Tab scan: not part of the traces
        return ui_default_proc(w, msg, arg);
    if (msg == UI_MSG_CREATE)
        p->name = creating;
    const char *n = p->name;
    switch (msg) {
    case UI_MSG_PAINT: {
        ui_paint *a = arg;
        note("%s PAINT %d,%d %dx%d", n, a->x, a->y, a->w, a->h);
        int ww, hh;
        ui_widget_rect(w, NULL, NULL, &ww, &hh);
        ui_draw_rect(w, 0, 0, ww, hh, 7, true);
        break;
    }
    case UI_MSG_MOUSE_DOWN:
    case UI_MSG_MOUSE_UP:
    case UI_MSG_MOUSE_MOVE: {
        ui_mouse *m = arg;
        note("%s %s %d,%d%s", n, names[msg], m->x, m->y,
             msg == UI_MSG_MOUSE_UP ? (m->inside ? " in" : " out") : "");
        break;
    }
    case UI_MSG_WHEEL:
        note("%s WHEEL %d", n, ((ui_mouse *)arg)->wheel);
        break;
    case UI_MSG_KEY_DOWN:
    case UI_MSG_KEY_UP:
    case UI_MSG_CHAR:
    case UI_MSG_DEFAULT_KEY:
        note("%s %s %d %s", n, names[msg], ((ui_key *)arg)->hid, ((ui_key *)arg)->utf8);
        break;
    case UI_MSG_RESIZE:
        note("%s RESIZE %dx%d", n, ((ui_size *)arg)->w, ((ui_size *)arg)->h);
        break;
    case UI_MSG_ENABLE:
        note("%s ENABLE %d", n, *(bool *)arg);
        break;
    default:
        note("%s %s", n, names[msg]);
        break;
    }
    if (p->handles & (1u << msg))
        return 1;
    return ui_default_proc(w, msg, arg);
}

static ui_widget *probe_new(ui_widget *parent, const char *name, int x, int y, int w, int h,
                            unsigned handles)
{
    creating = name;
    ui_widget *wd = ui_widget_new(parent, probe_proc, x, y, w, h, sizeof(probe));
    assert(wd != NULL);
    ((probe *)ui_widget_data(wd))->handles = handles;
    return wd;
}

#define H(msg) (1u << (msg))

static void start(void)
{
    fake_reset();
    msgs_clear();
    assert(ui_init() == 0);
}

static void finish(void)
{
    ui_exit();
}

// ---- Errors go to stderr: captured in a file ----------------------------------------

static FILE *err_file;
static int saved_stderr = -1;

static void err_capture(void)
{
    fflush(stderr);
    err_file = tmpfile();
    assert(err_file != NULL);
    saved_stderr = dup(2);
    dup2(fileno(err_file), 2);
}

static bool err_has(const char *text)
{
    fflush(stderr);
    static char buf[8192];
    rewind(err_file);
    size_t n = fread(buf, 1, sizeof buf - 1, err_file);
    buf[n] = '\0';
    return strstr(buf, text) != NULL;
}

static void err_release(void)
{
    fflush(stderr);
    dup2(saved_stderr, 2);
    close(saved_stderr);
    fclose(err_file);
}

// ---- Tree ------------------------------------------------------------------------

static void test_tree(void)
{
    start();
    ui_window *win = ui_window_new("Tree", 200, 100, 0);
    assert(win != NULL && fake_count("create 1 200x100 bg15 fixed \"Tree\"") == 1);
    assert(ui_window_id(win) == 1);
    ui_widget *a = probe_new(win, "a", 10, 10, 50, 50, 0);
    ui_widget *b = probe_new(win, "b", 70, 10, 50, 50, 0);
    ui_widget *a1 = probe_new(a, "a1", 5, 5, 10, 10, 0);
    assert(seen("a CREATE;b CREATE;a1 CREATE"));
    assert(ui_widget_parent(a1) == a && ui_widget_parent(a) == win);
    assert(ui_widget_parent(win) == NULL);
    assert(ui_widget_window(a1) == win && ui_widget_window(win) == win);
    int x, y, w, h;
    ui_widget_rect(a1, &x, &y, &w, &h);
    assert(x == 5 && y == 5 && w == 10 && h == 10);

    // Destroy outside a dispatch: at once, children first.
    msgs_clear();
    assert(ui_widget_destroy(a) == 0);
    assert(strcmp(msgs, "a1 DESTROY;a DESTROY;") == 0);
    (void)b;
    finish();
    assert(fake_count("destroy 1") == 1 && fake_count("disconnect") == 1);
}

// Deferred destroy, with a timer callback (a plain function).
static struct {
    ui_widget *v;
    int data_ok, move_r, move_err;
} deferred;

static void destroy_in_timer(int id, void *user)
{
    (void)id;
    (void)user;
    assert(ui_widget_destroy(deferred.v) == 0);
    deferred.data_ok = ui_widget_data(deferred.v) != NULL;   // still there
    errno = 0;
    deferred.move_r = ui_widget_move(deferred.v, 1, 1, 1, 1);
    deferred.move_err = errno;
    note("after destroy");
}

static void test_deferred_destroy(void)
{
    start();
    err_capture();
    ui_window *win = ui_window_new("D", 100, 100, 0);
    deferred.v = probe_new(win, "c", 10, 10, 20, 20, 0);
    probe_new(deferred.v, "c1", 0, 0, 5, 5, 0);
    assert(ui_dispatch() == 0);
    msgs_clear();
    assert(ui_timer(0, false, destroy_in_timer, NULL) > 0);
    assert(ui_dispatch() == 0);
    assert(deferred.data_ok && deferred.move_r == -1 && deferred.move_err == EINVAL);
    assert(err_has("ui: ui_widget_move: widget is being destroyed"));
    assert(strstr(msgs, "after destroy;c1 DESTROY;c DESTROY;") != NULL);
    err_release();
    finish();
}

// ---- Callbacks --------------------------------------------------------------------

static int cb_calls;
static void *cb_user;
static int cb_event;

static void cb_a(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)arg;
    cb_calls++;
    cb_user = user;
    cb_event = event;
}

static void cb_b(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)arg;
    (void)event;
    cb_calls += 100;
    cb_user = user;
}

static void test_callbacks(void)
{
    start();
    ui_window *win = ui_window_new("C", 100, 100, 0);
    ui_widget *a = probe_new(win, "a", 0, 0, 10, 10, 0);
    int u1, u2;
    assert(ui_emit(a, UI_EVENT_WIDGET, NULL) == 0 && cb_calls == 0);   // none set
    assert(ui_on(a, UI_EVENT_WIDGET, cb_a, &u1) == 0);
    assert(ui_emit(a, UI_EVENT_WIDGET, NULL) == 1 && cb_calls == 1 && cb_user == &u1);
    assert(cb_event == UI_EVENT_WIDGET);
    assert(ui_on(a, UI_EVENT_WIDGET, cb_b, &u2) == 0);   // replaced
    assert(ui_emit(a, UI_EVENT_WIDGET, NULL) == 1 && cb_calls == 101 && cb_user == &u2);
    assert(ui_emit(a, UI_EVENT_WIDGET + 1, NULL) == 0);   // another event
    assert(ui_on(a, UI_EVENT_WIDGET, NULL, NULL) == 0);   // removed
    assert(ui_emit(a, UI_EVENT_WIDGET, NULL) == 0 && cb_calls == 101);
    finish();
}

// ---- Paint ------------------------------------------------------------------------

static void test_paint(void)
{
    start();
    ui_window *win = ui_window_new("P", 200, 100, 0);
    ui_widget *a = probe_new(win, "a", 10, 10, 40, 20, 0);
    ui_widget *a1 = probe_new(a, "a1", 30, 10, 20, 20, 0);   // sticks out of a
    ui_widget *b = probe_new(win, "b", 100, 10, 40, 20, 0);
    probe_new(a, "gone", 50, 50, 5, 5, 0);                    // wholly outside a
    fake_clear();
    assert(ui_dispatch() == 0);
    assert(fake_batches() == 1);   // one batch per window per flush
    assert(fake_count("clip 0,0 200x100") == 1 && fake_count("rect 0,0 200x100 c15 fill") == 1);
    assert(fake_count("clip 10,10 40x20") == 1 && fake_count("rect 10,10 40x20 c7 fill") == 1);
    assert(fake_count("clip 40,20 10x10") == 1);   // a1 clipped to a
    assert(fake_count("clip 100,10 40x20") == 1);
    assert(!seen("gone PAINT"));
    // Each widget's drawing starts with its clip.
    const char *l = fake_log();
    assert(strstr(l, "clip 10,10 40x20\nrect 10,10 40x20 c7 fill\n") != NULL);

    // Nothing dirty: nothing sent.
    fake_clear();
    assert(ui_dispatch() == 0 && fake_batches() == 0);

    // Invalidate one widget: it and its children, not siblings, not the parent.
    msgs_clear();
    ui_widget_invalidate(a);
    assert(ui_dispatch() == 0);
    assert(seen("a PAINT 0,0 40x20") && seen("a1 PAINT 0,0 10x10"));
    assert(!seen("b PAINT") && !seen("? PAINT") && fake_count("rect 0,0 200x100") == 0);

    // An Expose: only the widgets it touches, only that area.
    msgs_clear();
    fake_clear();
    fake_expose(1, 105, 15, 10, 5);
    assert(ui_dispatch() == 0);
    assert(seen("b PAINT 5,5 10x5") && !seen("a PAINT") && !seen("a1 PAINT"));
    assert(fake_count("clip 105,15 10x5") == 2);   // the window's face, then b

    // Hidden widgets aren't painted; hiding repaints what was under.
    msgs_clear();
    assert(ui_widget_show(b, false) == 0 && !ui_widget_visible(b));
    assert(ui_dispatch() == 0);
    assert(!seen("b PAINT") && fake_count("clip 100,10 40x20") >= 1);
    assert(ui_widget_show(b, true) == 0);

    // Move: old and new places repainted; RESIZE when the size changed.
    msgs_clear();
    fake_clear();
    assert(ui_widget_move(a1, 0, 0, 5, 5) == 0 && seen("a1 RESIZE 5x5"));
    assert(ui_dispatch() == 0);
    // The bounding rectangle of the old and new places (one per widget).
    assert(fake_count("clip 10,10 40x20") == 2 && fake_count("clip 10,10 5x5") == 1);

    // Drawing outside PAINT is refused.
    err_capture();
    errno = 0;
    assert(ui_draw_rect(a, 0, 0, 1, 1, 0, true) == -1 && errno == EINVAL);
    assert(err_has("ui: ui_draw_rect: drawing outside the widget's UI_MSG_PAINT"));
    err_release();

    // Fonts and text sizes.
    assert(ui_text_width(a, "abc") == 21 && ui_font_height(a) == 14);
    assert(ui_text_width(a, "\xC3\xA9t\xC3\xA9") == 21);   // characters, not bytes
    assert(ui_widget_set_font(a, 4) == 0 && ui_text_width(a, "ab") == 12);
    err_capture();
    assert(ui_widget_set_font(a, 9) == -1 && errno == EINVAL);
    err_release();
    finish();
}

// The helpers' commands, translated to window coordinates.
static int helper_proc(ui_widget *w, int msg, void *arg)
{
    if (msg != UI_MSG_PAINT)
        return ui_default_proc(w, msg, arg);
    ui_draw_line(w, 0, 0, 9, 0, 3);
    ui_draw_text(w, 1, 2, "hi", 0, -1);
    ui_draw_text(w, 1, 2, "x", 1, 15);
    ui_draw_bevel(w, 0, 0, 10, 5, false);
    ui_draw_focus(w, 0, 0, 10, 5);
    ui_draw_image(w, 2, 2, 7);
    return 1;
}

static void test_draw_helpers(void)
{
    start();
    ui_window *win = ui_window_new("H", 100, 100, 0);
    ui_widget_new(win, helper_proc, 20, 30, 10, 5, 0);
    fake_clear();
    assert(ui_dispatch() == 0);
    assert(fake_count("line 20,30 29,30 c3") == 1);
    assert(fake_count("text 21,32 f0 c0 bg- \"hi\"") == 1);
    assert(fake_count("text 21,32 f0 c1 bg15 \"x\"") == 1);
    // Bevel: one command, light (5) top and left, dark (0) bottom and right; the
    // focus ring another. No point lists, no extra lines.
    assert(fake_count("bevel 20,30 10x5 c5 c0") == 1);
    assert(fake_count("dotbox 20,30 10x5 c0") == 1);
    assert(fake_count("pixels") == 0 && fake_count("line ") == 1);
    assert(fake_count("image 22,32 s7") == 1);
    assert(fake_count("op ") == 0);
    finish();
}

static int sunken_proc(ui_widget *w, int msg, void *arg)
{
    if (msg != UI_MSG_PAINT)
        return ui_default_proc(w, msg, arg);
    ui_draw_bevel(w, 0, 0, 10, 5, true);
    ui_draw_bevel(w, 0, 0, 0, 5, false);       // nothing
    err_capture();
    assert(ui_draw_bevel(w, 0, 0, 70000, 5, false) == -1 && errno == EINVAL);
    assert(ui_draw_focus(w, 0, 0, 10, 70000) == -1 && errno == EINVAL);
    assert(ui__draw_dots(w, 0, 0, 5, 5, 0) == -1 && errno == EINVAL);   // slanted
    err_release();
    return 1;
}

static void test_draw_helpers_edges(void)
{
    start();
    ui_window *win = ui_window_new("H", 100, 100, 0);
    ui_widget_new(win, sunken_proc, 20, 30, 10, 5, 0);
    fake_clear();
    assert(ui_dispatch() == 0);
    assert(fake_count("bevel 20,30 10x5 c0 c5") == 1 && fake_count("bevel") == 1);
    assert(fake_count("dotbox") == 0 && fake_count("dotline") == 0);
    finish();
}

// ---- Mouse --------------------------------------------------------------------------

static void test_mouse(void)
{
    start();
    ui_window *win = ui_window_new("M", 200, 100, 0);
    ui_widget *a = probe_new(win, "a", 10, 10, 40, 40, 0);
    ui_widget *a1 = probe_new(a, "a1", 0, 0, 10, 10, 0);
    ui_widget *b = probe_new(win, "b", 60, 10, 40, 40, 0);
    ui_widget *top = probe_new(win, "top", 60, 10, 10, 10, 0);   // over b
    ui_widget *off = probe_new(win, "off", 120, 10, 20, 20, 0);
    assert(ui_widget_enable(off, false) == 0 && seen("off ENABLE 0"));
    assert(ui_dispatch() == 0);
    (void)a1;
    (void)b;
    (void)top;

    // Press hits the topmost widget, in its coordinates.
    msgs_clear();
    fake_press(1, UI_BUTTON_LEFT, 62, 12, true);
    assert(ui_dispatch() == 0 && seen("top DOWN 2,2") && !seen("b DOWN"));
    // Move outside and release: MOVE and UP go to it, inside false.
    msgs_clear();
    fake_move(1, 150, 80, 1);
    fake_press(1, UI_BUTTON_LEFT, 150, 80, false);
    assert(ui_dispatch() == 0);
    assert(seen("top MOVE 90,70") && seen("top UP 90,70 out"));
    // A click inside: UP inside.
    msgs_clear();
    fake_press(1, UI_BUTTON_LEFT, 25, 25, true);
    fake_press(1, UI_BUTTON_LEFT, 26, 26, false);
    assert(ui_dispatch() == 0 && seen("a DOWN 15,15") && seen("a UP 16,16 in"));

    // ENTER and LEAVE between siblings.
    msgs_clear();
    fake_move(1, 80, 30, 0);
    fake_move(1, 30, 30, 0);
    assert(ui_dispatch() == 0);
    assert(seen("b ENTER") && seen("b LEAVE") && seen("a ENTER"));
    assert(strstr(msgs, "b LEAVE;a ENTER") != NULL);

    // A disabled widget gets no message.
    msgs_clear();
    fake_move(1, 125, 15, 0);
    fake_press(1, UI_BUTTON_LEFT, 125, 15, true);
    fake_press(1, UI_BUTTON_LEFT, 125, 15, false);
    assert(ui_dispatch() == 0 && !seen("off ") && seen("a LEAVE"));
    assert(!ui_widget_enabled(off));

    // Capture by hand: moves go to the captured widget.
    msgs_clear();
    assert(ui_widget_capture(b) == 0);
    fake_move(1, 5, 5, 0);
    assert(ui_dispatch() == 0 && seen("b MOVE -55,-5"));
    finish();
}

static void test_wheel_and_focus_click(void)
{
    start();
    ui_window *win = ui_window_new("W", 200, 100, 0);
    ui_widget *outer = probe_new(win, "outer", 0, 0, 100, 100, H(UI_MSG_WHEEL));
    ui_widget *mid = probe_new(outer, "mid", 10, 10, 50, 50, 0);
    ui_widget *inner = probe_new(mid, "inner", 0, 0, 10, 10, 0);
    assert(ui_widget_set_flags(inner, UI_FOCUSABLE) == 0);
    ui_widget *f2 = probe_new(win, "f2", 150, 0, 10, 10, 0);
    assert(ui_widget_set_flags(f2, UI_FOCUSABLE) == 0);
    assert(ui_dispatch() == 0);
    msgs_clear();
    fake_press(1, FC_BUTTON_WHEEL_DOWN, 5 + 10, 5 + 10, true);
    assert(ui_dispatch() == 0);
    assert(strstr(msgs, "inner WHEEL -1;mid WHEEL -1;outer WHEEL -1;") != NULL);
    // A press on a focusable widget focuses it.
    fake_wm(WM_EV_FOCUS, 1);   // focus_in false: no keyboard yet
    msgs_clear();
    fake_press(1, UI_BUTTON_LEFT, 155, 5, true);
    fake_press(1, UI_BUTTON_LEFT, 155, 5, false);
    assert(ui_dispatch() == 0 && seen("inner FOUT") && seen("f2 FIN"));
    assert(!ui_widget_has_focus(f2));   // the window doesn't have the keyboard
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_dispatch() == 0 && ui_widget_has_focus(f2) && !ui_widget_has_focus(inner));
    finish();
}

// ---- Keyboard -----------------------------------------------------------------------


static void key(int hid, uint32_t ch, unsigned mods)
{
    fake_key(1, hid, ch, mods, true);
    fake_key(1, hid, ch, mods, false);
    assert(ui_dispatch() == 0);
}

static void test_keyboard(void)
{
    start();
    ui_window *win = ui_window_new("K", 200, 100, 0);
    ui_widget *a = probe_new(win, "a", 0, 0, 10, 10, H(UI_MSG_CHAR));
    ui_widget *grp = probe_new(win, "grp", 20, 0, 100, 50, H(UI_MSG_CHAR));
    ui_widget *b = probe_new(grp, "b", 0, 0, 10, 10, 0);
    probe_new(win, "plain", 0, 20, 10, 10, 0);   // not focusable
    ui_widget *c = probe_new(win, "c", 0, 40, 10, 10, 0);
    ui_widget *d = probe_new(win, "d", 0, 60, 10, 10, 0);
    ui_widget *all[] = { a, b, c, d };
    for (int i = 0; i < 4; i++)
        assert(ui_widget_set_flags(all[i], UI_FOCUSABLE) == 0);
    assert(ui_dispatch() == 0);
    assert(!ui_widget_has_focus(a));   // no keyboard yet
    fake_push(&(wm_event){ .type = WM_EV_FOCUS, .window = 1, .focus_in = true });
    assert(ui_dispatch() == 0 && ui_widget_has_focus(a));   // the first focusable one

    // Keys go to the focused widget; unhandled ones bubble, then CHAR.
    msgs_clear();
    key(0x1B, 'x', 0);
    assert(strstr(msgs, "a KEYDOWN 27 x;a CHAR 27 x;a KEYUP 27 x;") != NULL);
    assert(ui_widget_focus(b) == 0 && ui_widget_has_focus(b));
    msgs_clear();
    key(0x1C, 'y', 0);
    assert(strstr(msgs, "b KEYDOWN 28 y;grp KEYDOWN 28 y;b CHAR 28 y;grp CHAR 28 y;") != NULL);
    // UTF-8 of the character.
    msgs_clear();
    key(0x1C, 0x20AC, 0);
    assert(seen("b CHAR 28 \xE2\x82\xAC"));

    // Tab and Shift+Tab: creation order, skipping non-focusable, wrapping.
    ui_widget_focus(a);
    key(HID_TAB, '\t', 0);
    assert(ui_widget_has_focus(b));
    key(HID_TAB, '\t', 0);
    assert(ui_widget_has_focus(c));
    key(HID_TAB, '\t', 0);
    assert(ui_widget_has_focus(d));
    msgs_clear();
    key(HID_TAB, '\t', 0);
    assert(ui_widget_has_focus(a) && seen("d FOUT;a FIN"));
    key(HID_TAB, '\t', UI_MOD_SHIFT);
    assert(ui_widget_has_focus(d));
    // A tab index changes the order: c first.
    assert(ui_widget_set_tab_index(c, 0) == 0);
    key(HID_TAB, '\t', 0);
    assert(ui_widget_has_focus(c));
    key(HID_TAB, '\t', 0);
    assert(ui_widget_has_focus(a));

    // Disabling, hiding, destroying the focused widget moves the focus on.
    ui_widget_focus(c);
    assert(ui_widget_enable(c, false) == 0 && ui_widget_has_focus(a));
    key(HID_TAB, '\t', UI_MOD_SHIFT);
    assert(ui_widget_has_focus(d));   // c skipped: disabled
    ui_widget_focus(a);
    assert(ui_widget_show(a, false) == 0 && ui_widget_has_focus(b));
    assert(ui_widget_destroy(b) == 0 && ui_widget_has_focus(d));
    assert(ui_widget_enable(grp, false) == 0);   // nothing focused in it: no change
    assert(ui_widget_has_focus(d));

    // Enter / Esc: DEFAULT_KEY to the default / cancel widget; none set: nothing.
    msgs_clear();
    key(HID_ENTER, '\r', 0);
    key(HID_ESC, 0x1B, 0);
    assert(!seen("DEFKEY"));
    assert(ui_widget_enable(c, true) == 0);
    assert(ui_window_set_default(win, d) == 0 && ui_window_set_cancel(win, c) == 0);
    msgs_clear();
    key(HID_ENTER, '\r', 0);
    key(HID_ESC, 0x1B, 0);
    assert(seen("d DEFKEY 40") && seen("c DEFKEY 41"));
    assert(ui_window_set_default(win, NULL) == 0);
    msgs_clear();
    key(HID_ENTER, '\r', 0);
    assert(!seen("DEFKEY"));
    finish();

    // A window with no focusable widget: Tab does nothing.
    start();
    win = ui_window_new("none", 100, 100, 0);
    probe_new(win, "p", 0, 0, 10, 10, 0);
    msgs_clear();
    key(HID_TAB, '\t', 0);
    assert(!seen("FIN"));
    finish();
}

// ---- Window events ---------------------------------------------------------------------

static int closes, resized_w, resized_h, menu_id, losts;

static void on_close(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)arg, (void)user;
    closes++;
}

static void on_resized(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)user;
    resized_w = ((ui_size *)arg)->w;
    resized_h = ((ui_size *)arg)->h;
}

static void on_menu(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)user;
    menu_id = *(int *)arg;
}

static void on_lost(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)arg, (void)user;
    losts++;
}

static void test_window_events(void)
{
    start();
    ui_window *w1 = ui_window_new("one", 100, 50, UI_RESIZABLE);
    assert(fake_count("create 1 100x50 bg15 \"one\"") == 1);   // resizable: not fixed
    ui_window *w2 = ui_window_new("two", 100, 50, 0);
    probe_new(w2, "x", 0, 0, 10, 10, 0);
    assert(ui_window_set_title(w1, "uno") == 0 && fake_count("title 1 \"uno\"") == 1);
    wm_menu_item items[] = { { .depth = 0, .label = "File" }, { .depth = 1, .id = 5, .label = "Quit" } };
    assert(ui_window_set_menu(w1, items, 2) == 0 && fake_count("menu 1 2") == 1);
    assert(ui_on(w1, UI_CLOSE, on_close, NULL) == 0);
    assert(ui_on(w1, UI_RESIZED, on_resized, NULL) == 0);
    assert(ui_on(w1, UI_MENU, on_menu, NULL) == 0);
    assert(ui_on(w1, UI_LOST, on_lost, NULL) == 0);
    assert(ui_dispatch() == 0);

    // Close box with a callback: the callback; without: destroyed.
    fake_wm(WM_EV_CLOSE_REQUESTED, 1);
    assert(ui_dispatch() == 0 && closes == 1 && fake_count("destroy 1") == 0);
    msgs_clear();
    fake_wm(WM_EV_CLOSE_REQUESTED, 2);
    assert(ui_dispatch() == 0 && fake_count("destroy 2") == 1 && seen("x DESTROY"));

    // Resized: the new size, everything repainted.
    fake_clear();
    fake_push(&(wm_event){ .type = WM_EV_GEOMETRY, .window = 1, .geometry = { 5, 5, 150, 80 } });
    assert(ui_dispatch() == 0 && resized_w == 150 && resized_h == 80);
    assert(fake_count("clip 0,0 150x80") == 1);
    int x, y, w, h;
    ui_widget_rect(w1, &x, &y, &w, &h);
    assert(w == 150 && h == 80);
    // A move alone: nothing.
    resized_w = 0;
    fake_push(&(wm_event){ .type = WM_EV_GEOMETRY, .window = 1, .geometry = { 9, 9, 150, 80 } });
    assert(ui_dispatch() == 0 && resized_w == 0);

    // ui_window_resize: CONFIGURE with the last GEOMETRY's corner; the size
    // counts only when the GEOMETRY comes.
    fake_clear();
    assert(ui_window_resize(w1, 200, 90) == 0 && fake_count("configure 1 9,9 200x90") == 1);
    assert(resized_w == 0);
    fake_push(&(wm_event){ .type = WM_EV_GEOMETRY, .window = 1, .geometry = { 9, 9, 200, 90 } });
    assert(ui_dispatch() == 0 && resized_w == 200 && resized_h == 90);

    // Menu: the item's id.
    fake_push(&(wm_event){ .type = WM_EV_MENU, .window = 1, .menu = { 1, 5 } });
    assert(ui_dispatch() == 0 && menu_id == 5);

    // Lost: UI_LOST, then everything repainted.
    fake_clear();
    fake_wm(WM_EV_LOST, 0);
    assert(ui_dispatch() == 0 && losts == 1 && fake_count("clip 0,0 200x90") == 1);

    // Events for a window that's gone are ignored.
    fake_expose(2, 0, 0, 10, 10);
    assert(ui_dispatch() == 0);
    finish();
}

// ---- Theme --------------------------------------------------------------------------------

static void test_theme(void)
{
    // The WM's table.
    fake_reset();
    uint8_t t[WM_COLOR_COUNT] = { 7, 1, 2, 3, 4, 5, 6, 8, 9, 10, 11 };
    fake_set_theme(t, WM_COLOR_COUNT);
    msgs_clear();
    assert(ui_init() == 0);
    for (int i = 0; i < UI_COLOR_COUNT; i++)
        assert(ui_color(i) == t[i]);
    ui_window *win = ui_window_new("T", 50, 50, 0);
    assert(fake_count("bg7") == 1);
    ui_widget *a = probe_new(win, "a", 0, 0, 10, 10, 0);
    probe_new(a, "a1", 0, 0, 5, 5, 0);
    assert(ui_dispatch() == 0);

    // THEME_CHANGED: fetched again, THEME to every widget, all repainted.
    // A shorter table (an older WM): defaults for the rest.
    uint8_t shorter[3] = { 12, 13, 14 };
    fake_set_theme(shorter, 3);
    msgs_clear();
    fake_clear();
    fake_wm(WM_EV_THEME_CHANGED, 0);
    assert(ui_dispatch() == 0);
    assert(ui_color(UI_COLOR_FACE) == 12 && ui_color(UI_COLOR_TEXT_DISABLED) == 14);
    assert(ui_color(UI_COLOR_EDGE) == 0 && ui_color(UI_COLOR_HIGHLIGHT) == 3);
    assert(seen("a THEME") && seen("a1 THEME"));
    assert(fake_count("rect 0,0 50x50 c12 fill") == 1 && seen("a1 PAINT"));
    err_capture();
    assert(ui_color(UI_COLOR_COUNT) == -1 && errno == EINVAL);
    assert(err_has("ui: ui_color: unknown color role"));
    err_release();
    finish();
}

// ---- Loop --------------------------------------------------------------------------------

static char order[64];
static int fired_a, cancel_id;

static void tm(int id, void *user)
{
    (void)id;
    strcat(order, user);
}

static void tm_cancel_self(int id, void *user)
{
    (void)user;
    fired_a++;
    assert(ui_timer_cancel(id) == 0);   // a repeating timer, cancelled from its own callback
}

static void tm_quit(int id, void *user)
{
    (void)id, (void)user;
    ui_quit();
}

static void tm_destroy(int id, void *user)
{
    (void)id;
    ui_widget_destroy(user);
}

static int pipe_hits;

static void on_pipe(int fd, short revents, void *user)
{
    (void)user;
    char c;
    if (revents & POLLIN)
        pipe_hits += read(fd, &c, 1) == 1;
}

static void test_loop(void)
{
    start();
    err_capture();
    assert(ui_next_timeout() == -1);
    order[0] = '\0';
    ui_timer(30, false, tm, "c");
    ui_timer(10, false, tm, "a");
    ui_timer(20, false, tm, "b");
    int t = ui_next_timeout();
    assert(t >= 0 && t <= 10);
    assert(ui_dispatch() == 0 && order[0] == '\0');   // none due
    fake_advance(100);
    assert(ui_next_timeout() == 0);
    assert(ui_dispatch() == 0 && strcmp(order, "abc") == 0);   // in due order
    assert(ui_next_timeout() == -1);

    // A repeating timer re-arms, once per dispatch.
    order[0] = '\0';
    int r = ui_timer(10, true, tm, "r");
    fake_advance(10);
    assert(ui_dispatch() == 0 && strcmp(order, "r") == 0);
    fake_advance(50);   // fell behind: runs once, no burst
    assert(ui_dispatch() == 0 && strcmp(order, "rr") == 0);
    assert(ui_next_timeout() > 0 && ui_next_timeout() <= 10);
    // Cancelled inside its own callback.
    assert(ui_timer_cancel(r) == 0);
    cancel_id = ui_timer(5, true, tm_cancel_self, NULL);
    fake_advance(5);
    assert(ui_dispatch() == 0 && fired_a == 1);
    fake_advance(5);
    assert(ui_dispatch() == 0 && fired_a == 1 && ui_next_timeout() == -1);
    assert(ui_timer_cancel(cancel_id) == -1 && errno == EINVAL);
    assert(ui_timer(-1, false, tm, NULL) == -1 && errno == EINVAL);

    // Watch and unwatch an fd.
    int p[2];
    assert(pipe(p) == 0);
    int wid = ui_watch_fd(p[0], POLLIN, on_pipe, NULL);
    assert(wid > 0);
    assert(ui_dispatch() == 0 && pipe_hits == 0);
    assert(write(p[1], "x", 1) == 1);
    assert(ui_dispatch() == 0 && pipe_hits == 1);
    assert(ui_unwatch_fd(wid) == 0);
    assert(write(p[1], "x", 1) == 1);
    assert(ui_dispatch() == 0 && pipe_hits == 1);
    assert(ui_unwatch_fd(wid) == -1);
    close(p[0]);
    close(p[1]);

    // ui_quit from a callback returns from ui_run.
    ui_window *win = ui_window_new("L", 50, 50, 0);
    ui_timer(1, false, tm_quit, NULL);
    assert(ui_run() == 0);
    // Destroying the last window ends ui_run.
    ui_timer(1, false, tm_destroy, win);
    assert(ui_run() == 0 && fake_count("destroy 1") == 1);
    assert(ui_run() == 0);   // no window: returns at once

    // The WM gone: ui_dispatch fails.
    fake_fail_next_event(ECONNRESET);
    assert(ui_dispatch() == -1 && errno == ECONNRESET);
    err_release();
    finish();
}

// ---- Errors -------------------------------------------------------------------------------

static void test_errors(void)
{
    err_capture();
    fake_reset();
    errno = 0;
    assert(ui_window_new("x", 10, 10, 0) == NULL && errno == ENOTCONN);
    assert(err_has("ui: ui_window_new: ui_init has not been called"));
    start();
    errno = 0;
    assert(ui_widget_new(NULL, probe_proc, 0, 0, 1, 1, 0) == NULL && errno == EINVAL);
    assert(err_has("ui: ui_widget_new: no widget (NULL)"));
    assert(ui_widget_move(NULL, 0, 0, 1, 1) == -1 && errno == EINVAL);
    assert(err_has("ui: ui_widget_move: no widget (NULL)"));
    assert(ui_on(NULL, UI_CLOSE, on_close, NULL) == -1);
    assert(ui_window_new("x", 0, 10, 0) == NULL && errno == EINVAL);
    assert(err_has("ui: ui_window_new: size 0x10"));
    ui_window *win = ui_window_new("x", 10, 10, 0);
    ui_widget *a = probe_new(win, "a", 0, 0, 1, 1, 0);
    assert(ui_widget_new(win, NULL, 0, 0, 1, 1, 0) == NULL && errno == EINVAL);
    assert(ui_widget_move(win, 0, 0, 1, 1) == -1 && errno == EINVAL);
    assert(ui_widget_show(win, false) == -1 && errno == EINVAL);
    assert(ui_widget_focus(a) == -1 && errno == EINVAL);   // not focusable
    assert(err_has("ui: ui_widget_focus:"));
    assert(ui_window_set_title(a, "t") == -1 && err_has("ui: ui_window_set_title: not a window"));
    assert(ui_window_resize(a, 10, 10) == -1 && errno == EINVAL && err_has("ui: ui_window_resize: not a window"));
    assert(ui_window_resize(win, 0, 10) == -1 && errno == EINVAL && err_has("ui: ui_window_resize: size 0x10"));
    assert(ui_widget_set_flags(a, 0x80) == -1 && errno == EINVAL);
    assert(ui_init() == -1 && errno == EISCONN);
    finish();
    err_release();
}

// UI_DESTROYED: after the proc's DESTROY, children first; also from a close
// box, ui_exit and a destroy inside a callback (which waits for the dispatch).
static void on_destroyed(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    assert(event == UI_DESTROYED && arg == NULL);
    note("%s DESTROYED", (const char *)user);
}

static void destroy_b_in_timer(int id, void *user)
{
    (void)id;
    assert(ui_widget_destroy(user) == 0);
    note("timer end");
}

static void test_destroyed_event(void)
{
    start();
    ui_window *win = ui_window_new("D", 200, 100, 0);
    ui_widget *a = probe_new(win, "a", 10, 10, 50, 50, 0);
    ui_widget *a1 = probe_new(a, "a1", 5, 5, 10, 10, 0);
    ui_widget *b = probe_new(win, "b", 70, 10, 50, 50, 0);
    assert(ui_on(a, UI_DESTROYED, on_destroyed, "a") == 0);
    assert(ui_on(a1, UI_DESTROYED, on_destroyed, "a1") == 0);
    assert(ui_on(b, UI_DESTROYED, on_destroyed, "b") == 0);
    assert(ui_on(win, UI_DESTROYED, on_destroyed, "win") == 0);

    msgs_clear();
    assert(ui_widget_destroy(a) == 0);
    assert(strcmp(msgs, "a1 DESTROY;a1 DESTROYED;a DESTROY;a DESTROYED;") == 0);

    // Inside a callback: the event comes after the dispatch.
    msgs_clear();
    assert(ui_timer(1, false, destroy_b_in_timer, b) >= 0);
    fake_advance(5);
    assert(ui_dispatch() == 0);
    assert(strcmp(msgs, "timer end;b DESTROY;b DESTROYED;") == 0);

    // The close box with no UI_CLOSE callback.
    msgs_clear();
    fake_wm(WM_EV_CLOSE_REQUESTED, 1);
    assert(ui_dispatch() == 0 && seen("win DESTROYED"));

    // ui_exit destroys what is left.
    ui_window *w2 = ui_window_new("E", 100, 50, 0);
    ui_widget *c = probe_new(w2, "c", 0, 0, 10, 10, 0);
    assert(ui_on(c, UI_DESTROYED, on_destroyed, "c") == 0);
    assert(ui_on(w2, UI_DESTROYED, on_destroyed, "w2") == 0);
    msgs_clear();
    finish();
    assert(seen("c DESTROY;c DESTROYED;") && seen("w2 DESTROYED"));
}

int main(void)
{
    test_tree();
    test_destroyed_event();
    test_deferred_destroy();
    test_callbacks();
    test_paint();
    test_draw_helpers();
    test_draw_helpers_edges();
    test_mouse();
    test_wheel_and_focus_click();
    test_keyboard();
    test_window_events();
    test_theme();
    test_loop();
    test_errors();
    printf("test_ui: all passed\n");
    return 0;
}
