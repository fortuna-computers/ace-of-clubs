// Host tests for the message box, the input box and the text wrap (sdk/ui,
// task 9.2.12b) against the fake window manager. Run with `make test`.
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
#define HID_ESC 0x29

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

// ---- Wrap: 7 px per code point -------------------------------------------------

static int seven(void *ctx, const char *s, size_t n)
{
    (void)ctx;
    int chars = 0;
    for (size_t i = 0; i < n; i++)
        chars += ((unsigned char)s[i] & 0xC0) != 0x80;
    return chars * 7;
}

static void wraps(const char *in, int cells, const char *want)
{
    char *out = ui__wrap(in, cells * 7, seven, NULL);
    assert(out != NULL);
    if (strcmp(out, want) != 0)
        fprintf(stderr, "wrap \"%s\" at %d: got \"%s\", want \"%s\"\n", in, cells, out, want);
    assert(strcmp(out, want) == 0);
    free(out);
}

static void test_wrap(void)
{
    wraps("hello", 10, "hello");
    wraps("hello world", 11, "hello world");
    wraps("hello world", 10, "hello\nworld");
    wraps("aa bb cc dd", 5, "aa bb\ncc dd");
    wraps("aa bb cc", 7, "aa bb\ncc");
    wraps("one\ntwo", 20, "one\ntwo");          // the program's \n kept
    wraps("one\n\ntwo", 20, "one\n\ntwo");      // an empty line
    wraps("abcdefghij", 4, "abcd\nefgh\nij");   // a long word cut
    wraps("ab abcdefghij", 4, "ab\nabcd\nefgh\nij");
    wraps("a\xc3\xa9\xc3\xa9\xc3\xa9", 2, "a\xc3\xa9\n\xc3\xa9\xc3\xa9");   // UTF-8 not split
    wraps("aa  bb", 2, "aa\nbb");               // doubled spaces at a break
    wraps("aa   ", 2, "aa   ");                 // nothing to break
    wraps("", 5, "");
    wraps("abc", 0, "a\nb\nc");                 // narrower than a character
    wraps("a b", 0, "a\nb");
    wraps("  ab", 5, "  ab");                   // leading spaces kept
}

// ---- Helpers ---------------------------------------------------------------------

static ui_window *setup(void)
{
    fake_reset();
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("Owner", 300, 200, 0);
    assert(win != NULL && ui_dispatch() == 0);
    fake_clear();
    return win;
}

// The widget holds the box's focus (the WM's keyboard focus aside).
static bool focused(ui_widget *w)
{
    return ui__root(w)->win->focus == w;
}

static ui_widget *button(ui_widget *box, const char *label)
{
    for (ui_widget *c = box->first; c != NULL; c = c->next) {
        if (strcmp(ui_widget_text(c), label) == 0 && c->proc != NULL && ui_widget_data(c) != NULL
            && c->flags & UI_FOCUSABLE)
            return c;
    }
    return NULL;
}

static int buttons(ui_widget *box, const char **labels)
{
    int n = 0;
    for (ui_widget *c = box->first; c != NULL; c = c->next) {
        if (c->flags & UI_FOCUSABLE && c->proc != NULL && *ui_widget_text(c) != '\0') {
            if (labels != NULL)
                labels[n] = ui_widget_text(c);
            n++;
        }
    }
    return n;
}

static void click(ui_widget *w)
{
    int x, y, cw, ch;
    ui_widget_rect(w, &x, &y, &cw, &ch);
    int id = ui_window_id(ui__root(w));
    fake_press(id, UI_BUTTON_LEFT, x + cw / 2, y + ch / 2, true);
    fake_press(id, UI_BUTTON_LEFT, x + cw / 2, y + ch / 2, false);
    assert(ui_dispatch() == 0);
}

static void key(ui_window *box, int hid, uint32_t ch)
{
    int id = ui_window_id(box);
    fake_key(id, hid, ch, 0, true);
    fake_key(id, hid, ch, 0, false);
    assert(ui_dispatch() == 0);
}

static struct {
    int n, result;
    char text[300];
} got;

static void on_done(ui_widget *w, int event, void *arg, void *user)
{
    (void)event, (void)user;
    got.n++;
    got.result = *(int *)arg;
    ui_widget *f = ui__box_tag_field(w);
    const char *t = f != NULL ? ui_widget_text(f) : NULL;
    snprintf(got.text, sizeof got.text, "%s", t != NULL ? t : "");
}

static ui_window *mbox(ui_window *owner, const char *text, unsigned flags)
{
    got.n = 0;
    ui_window *b = ui_message_box(owner, "Title", text, flags, on_done, NULL);
    assert(b != NULL && ui_dispatch() == 0);
    return b;
}

// ---- Message box -----------------------------------------------------------------

static void test_sets_and_results(void)
{
    static const struct {
        unsigned flags;
        int n;
        const char *l[3];
        int ids[3];
        int esc;
    } t[] = {
        { UI_MB_OK, 1, { "OK" }, { UI_ID_OK }, UI_ID_OK },
        { UI_MB_OK_CANCEL, 2, { "OK", "Cancel" }, { UI_ID_OK, UI_ID_CANCEL }, UI_ID_CANCEL },
        { UI_MB_YES_NO, 2, { "Yes", "No" }, { UI_ID_YES, UI_ID_NO }, UI_ID_NO },
        { UI_MB_YES_NO_CANCEL, 3, { "Yes", "No", "Cancel" },
          { UI_ID_YES, UI_ID_NO, UI_ID_CANCEL }, UI_ID_CANCEL },
    };
    ui_window *win = setup();
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) {
        ui_window *b = mbox(win, "Sure?", t[i].flags);
        const char *labels[3];
        assert(buttons(b, labels) == t[i].n);
        for (int k = 0; k < t[i].n; k++)
            assert(strcmp(labels[k], t[i].l[k]) == 0);
        // The buttons sit in a row, left to right, inside the box.
        int last = -1;
        for (int k = 0; k < t[i].n; k++) {
            int x, y, w, h;
            ui_widget_rect(button(b, t[i].l[k]), &x, &y, &w, &h);
            assert(x > last && x + w <= b->w);
            last = x + w;
        }
        // Each button's click gives its result.
        for (int k = 0; k < t[i].n; k++) {
            if (k > 0)
                b = mbox(win, "Sure?", t[i].flags);
            click(button(b, t[i].l[k]));
            assert(got.n == 1 && got.result == t[i].ids[k]);
        }
        // Esc and the close box.
        b = mbox(win, "Sure?", t[i].flags);
        key(b, HID_ESC, 0x1B);
        assert(got.n == 1 && got.result == t[i].esc);
        b = mbox(win, "Sure?", t[i].flags);
        fake_wm(WM_EV_CLOSE_REQUESTED, ui_window_id(b));
        assert(ui_dispatch() == 0);
        assert(got.n == 1 && got.result == t[i].esc);
        // Enter: the first button (the default).
        b = mbox(win, "Sure?", t[i].flags);
        key(b, HID_ENTER, '\r');
        assert(got.n == 1 && got.result == t[i].ids[0]);
    }
    ui_exit();
}

static void test_default_button(void)
{
    ui_window *win = setup();
    ui_window *b = mbox(win, "x", UI_MB_YES_NO_CANCEL | UI_MB_DEFAULT2);
    assert(ui_window_default(b) == button(b, "No") && focused(button(b, "No")));
    key(b, HID_ENTER, '\r');
    assert(got.result == UI_ID_NO);
    b = mbox(win, "x", UI_MB_YES_NO_CANCEL | UI_MB_DEFAULT3);
    assert(ui_window_default(b) == button(b, "Cancel"));
    key(b, HID_ENTER, '\r');
    assert(got.result == UI_ID_CANCEL);
    b = mbox(win, "x", UI_MB_YES_NO);
    assert(ui_window_default(b) == button(b, "Yes") && focused(button(b, "Yes")));
    ui_dialog_end(b, UI_ID_OK);

    quiet(true);
    errno = 0;
    assert(ui_message_box(win, "t", "x", UI_MB_OK_CANCEL | UI_MB_DEFAULT3, NULL, NULL) == NULL
           && errno == EINVAL);
    errno = 0;
    assert(ui_message_box(win, "t", "x", UI_MB_OK | UI_MB_DEFAULT2, NULL, NULL) == NULL
           && errno == EINVAL);
    errno = 0;
    assert(ui_message_box(win, "t", "x", 0x1000, NULL, NULL) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_message_box(win, "t", "x", 0x50, NULL, NULL) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_message_box(win, "t", "x", 0x300, NULL, NULL) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_message_box(win, "t", NULL, 0, NULL, NULL) == NULL && errno == EINVAL);
    quiet(false);
    ui_exit();
}

static void test_size(void)
{
    ui_window *win = setup();
    fake_set_screen(640, 480);
    ui_window *a = mbox(win, "Hi", UI_MB_OK);
    int aw = a->w, ah = a->h;
    ui_window *b = mbox(win, "A much longer message than before, it needs more room", UI_MB_OK);
    assert(b->w > aw && b->h == ah);
    // A long text stops at 2/3 of the screen (less margins) and wraps.
    char big[400];
    memset(big, 0, sizeof big);
    for (int i = 0; i < 60; i++)
        strcat(big, "word ");
    ui_window *c = mbox(win, big, UI_MB_OK);
    assert(c->w <= 2 * 640 / 3 && c->w > 300 && c->h > ah);
    // \n makes lines; the icon adds its width and a taller box.
    ui_window *d = mbox(win, "one\ntwo\nthree", UI_MB_OK);
    ui_window *e = mbox(win, "Hello world, enough text to pass buttons", UI_MB_OK);
    ui_window *f = mbox(win, "Hello world, enough text to pass buttons",
                        UI_MB_OK | UI_MB_INFO);
    assert(d->h > ah && f->w == e->w + 32 + 12 && f->h >= e->h);
    for (unsigned ic = UI_MB_INFO; ic <= UI_MB_QUESTION; ic += 0x10) {
        fake_clear();
        assert(mbox(win, "x", ic) != NULL);
        assert(fake_count("image 18,12 s") == 1);   // its art image
    }
    // A smaller screen narrows the limit.
    fake_set_screen(320, 240);
    ui_window *g = mbox(win, big, UI_MB_OK);
    assert(g->w <= 2 * 320 / 3);
    ui_exit();
}

static void test_no_owner(void)
{
    ui_window *win = setup();
    (void)win;
    ui_window *b = ui_message_box(NULL, "Free", "x", 0, NULL, NULL);
    assert(b != NULL && ui_dispatch() == 0);
    assert(fake_count("owner 0 modal \"Free\"") == 1);
    ui_exit();
}

// ---- Input box -------------------------------------------------------------------

static ui_widget *field_of(ui_window *b)
{
    return ui__box_tag_field(b);
}

static ui_window *ibox(ui_window *owner, const char *prompt, const char *initial, unsigned flags)
{
    got.n = 0;
    ui_window *b = ui_input_box(owner, "Ask", prompt, initial, flags, on_done, NULL);
    assert(b != NULL && ui_dispatch() == 0);
    return b;
}

static void test_input_box(void)
{
    ui_window *win = setup();
    ui_window *b = ibox(win, "Your name:", "Ada", 0);
    ui_widget *f = field_of(b);
    assert(f != NULL && strcmp(ui_widget_text(f), "Ada") == 0 && focused(f));
    size_t s, e;
    assert(ui_field_selection(f, &s, &e) == 0 && s == 0 && e == 3);
    assert(strcmp(ui_input_box_text(b), "Ada") == 0);
    // Typing replaces the selection; Enter is OK and the text is readable in DONE.
    key(b, 0x04, 'x');
    key(b, 0x05, 'y');
    key(b, HID_ENTER, '\r');
    assert(got.n == 1 && got.result == UI_ID_OK && strcmp(got.text, "xy") == 0);

    // Esc: cancel (the text is still there for the callback).
    b = ibox(win, "Your name:", "Ada", 0);
    key(b, HID_ESC, 0x1B);
    assert(got.n == 1 && got.result == UI_ID_CANCEL);
    b = ibox(win, "Your name:", "Ada", 0);
    click(button(b, "Cancel"));
    assert(got.result == UI_ID_CANCEL);
    b = ibox(win, "p", "Ada", 0);
    click(button(b, "OK"));
    assert(got.result == UI_ID_OK && strcmp(got.text, "Ada") == 0);
    b = ibox(win, "p", "Ada", 0);
    fake_wm(WM_EV_CLOSE_REQUESTED, ui_window_id(b));
    assert(ui_dispatch() == 0 && got.result == UI_ID_CANCEL);

    // No prompt, no initial text; the box is smaller without the prompt.
    ui_window *with = ibox(win, "A prompt", NULL, 0);
    ui_window *without = ibox(win, NULL, NULL, 0);
    assert(strcmp(ui_widget_text(field_of(without)), "") == 0 && without->h < with->h);
    // The field is at least 30 cells wide.
    int fx, fy, fw, fh;
    ui_widget_rect(field_of(with), &fx, &fy, &fw, &fh);
    assert(fw >= 30 * 7 && with->w >= fw + 24);

    // The password flag.
    ui_window *pw = ibox(win, "Pass:", NULL, UI_IB_PASSWORD);
    ui_widget *pf = field_of(pw);
    fake_clear();
    ui_widget_invalidate(pf);
    key(pw, 0x04, 'a');
    key(pw, 0x05, 'b');
    assert(strcmp(ui_input_box_text(pw), "ab") == 0);
    assert(fake_count("text") > 0 && strstr(fake_log(), "\"ab\"") == NULL);

    // A message box is not an input box.
    ui_window *mb = mbox(win, "x", 0);
    quiet(true);
    errno = 0;
    assert(ui_input_box_text(mb) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_input_box(win, "t", "p", "\xff", 0, NULL, NULL) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_input_box(win, "t", "p", "", 0x10, NULL, NULL) == NULL && errno == EINVAL);
    quiet(false);
    ui_exit();
}

// ---- The blocking forms -----------------------------------------------------------

static ui_window *timer_box;
static int timer_step;

static void find_box(void)
{
    timer_box = NULL;
    for (ui_widget *r = ui_g.windows; r != NULL; r = r->win->next) {
        if (r->win->dialog && !r->win->ended && !r->dying)
            timer_box = r;
    }
    assert(timer_box != NULL);
}

static void type_and_ok(int id, void *user)
{
    (void)id, (void)user;
    find_box();
    ui_widget *f = field_of(timer_box);
    assert(ui_widget_set_text(f, "typed") == 0);
    click(button(timer_box, "OK"));
}

static void type_long(int id, void *user)
{
    (void)id, (void)user;
    find_box();
    for (const char *p = "abcdef"; *p != '\0'; p++) {
        int id2 = ui_window_id(timer_box);
        fake_key(id2, 0x04, (uint32_t)*p, 0, true);
        fake_key(id2, 0x04, (uint32_t)*p, 0, false);
        assert(ui_dispatch() == 0);
    }
    click(button(timer_box, "OK"));
}

static void click_cancel(int id, void *user)
{
    (void)id, (void)user;
    find_box();
    ui_widget_set_text(field_of(timer_box), "changed");
    click(button(timer_box, "Cancel"));
}

static void end_yes(int id, void *user)
{
    (void)id, (void)user;
    find_box();
    assert(ui_dialog_end(timer_box, UI_ID_YES) == 0);
    timer_step++;
}

static void test_run(void)
{
    ui_window *win = setup();
    ui_timer(10, false, end_yes, NULL);
    assert(ui_message_box_run(win, "Q", "Sure?", UI_MB_YES_NO | UI_MB_QUESTION) == UI_ID_YES);
    assert(timer_step == 1);

    char buf[32] = "untouched";
    ui_timer(10, false, end_yes, NULL);
    assert(ui_input_box_run(win, "Q", "Name", "init", 0, buf, sizeof buf) == UI_ID_YES);
    assert(strcmp(buf, "untouched") == 0);   // not OK: untouched

    ui_timer(10, false, type_and_ok, NULL);
    assert(ui_input_box_run(win, "Q", "Name", "init", 0, buf, sizeof buf) == UI_ID_OK);
    assert(strcmp(buf, "typed") == 0);

    strcpy(buf, "untouched");
    ui_timer(10, false, click_cancel, NULL);
    assert(ui_input_box_run(win, "Q", "Name", "init", 0, buf, sizeof buf) == UI_ID_CANCEL);
    assert(strcmp(buf, "untouched") == 0);

    quiet(true);
    errno = 0;
    assert(ui_input_box_run(win, "Q", "Name", "init", 0, buf, 1) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_input_box_run(win, "Q", "Name", "toolong", 0, buf, 4) == -1 && errno == EINVAL);
    quiet(false);

    // The field's limit is size - 1: typing past it is cut.
    ui_timer(10, false, type_long, NULL);
    char tiny[4];
    assert(ui_input_box_run(win, "Q", NULL, NULL, 0, tiny, sizeof tiny) == UI_ID_OK);
    assert(strcmp(tiny, "abc") == 0);
    ui_exit();
}

int main(void)
{
    test_wrap();
    test_sets_and_results();
    test_default_button();
    test_size();
    test_no_owner();
    test_input_box();
    test_run();
    printf("test_ui_msgbox: all passed\n");
    return 0;
}
