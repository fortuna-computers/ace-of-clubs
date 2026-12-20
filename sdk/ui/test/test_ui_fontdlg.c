// Host tests for the font dialog (sdk/ui, task 9.2.20) against the fake window
// manager. Run with `make test`.
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_font.h"
#include "ui_internal.h"

#define HID_ENTER 0x28
#define HID_ESC 0x29
#define HID_HOME 0x4A
#define HID_END 0x4D
#define HID_DOWN 0x51
#define HID_UP 0x52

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
    ui_window *win = ui_window_new("Owner", 300, 200, 0);
    assert(win != NULL && ui_dispatch() == 0);
    fake_clear();
    return win;
}

static void key(ui_window *dlg, int hid)
{
    int id = ui_window_id(dlg);
    fake_key(id, hid, 0, 0, true);
    fake_key(id, hid, 0, 0, false);
    assert(ui_dispatch() == 0);
}

static ui_widget *button(ui_widget *dlg, const char *label)
{
    for (ui_widget *c = dlg->first; c != NULL; c = c->next) {
        if ((c->flags & UI_FOCUSABLE) && strcmp(ui_widget_text(c), label) == 0)
            return c;
    }
    return NULL;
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

static struct {
    int n, result;
    char font[UI_FONT_NAME_MAX];
} got;

static void on_done(ui_widget *w, int event, void *arg, void *user)
{
    (void)event, (void)user;
    got.n++;
    got.result = *(int *)arg;
    snprintf(got.font, sizeof got.font, "%s", ui_font_dialog_font(w));   // readable in the callback
}

// The preview label: the only child of the group.
static ui_widget *preview_of(ui_widget *dlg)
{
    for (ui_widget *c = dlg->first; c != NULL; c = c->next) {
        if (strcmp(ui_widget_text(c), "Preview") == 0)
            return c->first;   // the group's only child
    }
    return NULL;
}

static ui_window *open_dialog(ui_window *owner, const char *initial)
{
    got.n = 0;
    ui_window *d = ui_font_dialog(owner, NULL, initial, on_done, NULL);
    assert(d != NULL && ui_dispatch() == 0);
    return d;
}

static void test_open_and_keys(void)
{
    ui_window *win = setup();
    ui_window *d = open_dialog(win, "2");
    assert(fake_count("owner 1 modal \"Font\"") == 1);
    assert(strcmp(ui_font_dialog_font(d), "2") == 0);
    ui_widget *label = preview_of(d);
    assert(label != NULL && ui_font_height(label) == 16);

    key(d, HID_DOWN);
    assert(strcmp(ui_font_dialog_font(d), "3") == 0);
    key(d, HID_END);
    assert(strcmp(ui_font_dialog_font(d), "4") == 0 && ui_font_height(label) == 9);
    key(d, HID_UP);
    assert(strcmp(ui_font_dialog_font(d), "3") == 0);
    key(d, HID_HOME);
    assert(strcmp(ui_font_dialog_font(d), "0") == 0 && ui_font_height(label) == 14);
    assert(got.n == 0);

    key(d, HID_END);
    key(d, HID_ENTER);   // the default button
    assert(got.n == 1 && got.result == UI_ID_OK && strcmp(got.font, "4") == 0);
    ui_exit();
}

static void test_ends(void)
{
    ui_window *win = setup();
    ui_window *d = open_dialog(win, "1");
    key(d, HID_ESC);
    assert(got.n == 1 && got.result == UI_ID_CANCEL && strcmp(got.font, "1") == 0);

    d = open_dialog(win, "1");
    click(button(d, "Cancel"));
    assert(got.n == 1 && got.result == UI_ID_CANCEL);

    d = open_dialog(win, "1");
    key(d, HID_DOWN);
    click(button(d, "OK"));
    assert(got.n == 1 && got.result == UI_ID_OK && strcmp(got.font, "2") == 0);

    // A titled dialog without an owner.
    got.n = 0;
    d = ui_font_dialog(NULL, "Pick", "0", on_done, NULL);
    assert(d != NULL && ui_dispatch() == 0);
    assert(fake_count("owner 0 modal \"Pick\"") == 1);
    key(d, HID_ENTER);
    assert(got.n == 1 && strcmp(got.font, "0") == 0);
    ui_exit();
}

static void test_errors(void)
{
    ui_window *win = setup();
    quiet(true);
    errno = 0;
    assert(ui_font_dialog(win, NULL, NULL, NULL, NULL) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_font_dialog(win, NULL, "5", NULL, NULL) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_font_dialog(win, NULL, "relative.fvf", NULL, NULL) == NULL && errno == EINVAL);
    char bad[8] = "7";
    errno = 0;
    assert(ui_font_dialog_run(win, NULL, bad, sizeof bad) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_font_dialog_run(win, NULL, NULL, 0) == -1 && errno == EINVAL);

    ui_window *mb = ui_message_box(win, "t", "x", 0, NULL, NULL);
    ui_window *ib = ui_input_box(win, "t", "p", "", 0, NULL, NULL);
    assert(mb != NULL && ib != NULL && ui_dispatch() == 0);
    errno = 0;
    assert(ui_font_dialog_font(mb) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_font_dialog_font(ib) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_font_dialog_font(win) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_font_dialog_font(NULL) == NULL);

    ui_window *fd = ui_font_dialog(win, NULL, "0", NULL, NULL);
    assert(fd != NULL && ui_dispatch() == 0);
    errno = 0;
    assert(ui_input_box_text(fd) == NULL && errno == EINVAL);
    quiet(false);
    ui_exit();
}

// ---- The blocking form -------------------------------------------------------------

static ui_window *timer_box;

static void find_box(void)
{
    timer_box = NULL;
    for (ui_widget *r = ui_g.windows; r != NULL; r = r->win->next) {
        if (r->win->dialog && !r->win->ended && !r->dying)
            timer_box = r;
    }
    assert(timer_box != NULL);
}

static void pick_and_ok(int id, void *user)
{
    (void)id, (void)user;
    find_box();
    key(timer_box, HID_END);
    click(button(timer_box, "OK"));
}

static void pick_and_cancel(int id, void *user)
{
    (void)id, (void)user;
    find_box();
    key(timer_box, HID_END);
    click(button(timer_box, "Cancel"));
}

static void destroy_owner(int id, void *user)
{
    (void)id;
    ui_widget_destroy(user);
}

static void test_run(void)
{
    ui_window *win = setup();
    char font[UI_FONT_NAME_MAX] = "1";
    ui_timer(10, false, pick_and_cancel, NULL);
    assert(ui_font_dialog_run(win, "F", font, sizeof font) == UI_ID_CANCEL);
    assert(strcmp(font, "1") == 0);

    ui_timer(10, false, pick_and_ok, NULL);
    assert(ui_font_dialog_run(win, "F", font, sizeof font) == UI_ID_OK);
    assert(strcmp(font, "4") == 0);

    // The owner destroyed while the dialog is open: aborted.
    ui_timer(10, false, destroy_owner, win);
    assert(ui_font_dialog_run(win, "F", font, sizeof font) == -1 && errno == ECANCELED);
    assert(strcmp(font, "4") == 0);
    ui_exit();
}

// An initial name that is not in the folders is the first row and is selected; the list
// keeps the built-in fonts after it. Its file loads (its slot is the preview's font).
static void test_unknown_initial(void)
{
    ui_window *win = setup();
    char path[] = "/tmp/fontdlgXXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    uint8_t b[13] = { 'F', 'F', 1, 0, 9, 17, 16, 0, 0, 0, '?', 0, 0 };
    assert(write(fd, b, sizeof b) == (ssize_t)sizeof b);
    close(fd);

    ui_window *d = open_dialog(win, path);
    assert(strcmp(ui_font_dialog_font(d), path) == 0);
    ui_widget *label = preview_of(d);
    assert(label != NULL && ui_font_height(label) == 17);
    key(d, HID_DOWN);
    assert(strcmp(ui_font_dialog_font(d), "0") == 0 && ui_font_height(label) == 14);
    key(d, HID_UP);
    key(d, HID_ENTER);
    assert(got.n == 1 && got.result == UI_ID_OK && strcmp(got.font, path) == 0);

    // A file that is not there is accepted too: first row, previewed in font 0.
    quiet(true);
    d = open_dialog(win, "/nowhere/x.fvf");
    quiet(false);
    assert(strcmp(ui_font_dialog_font(d), "/nowhere/x.fvf") == 0);
    assert(ui_font_height(preview_of(d)) == 14);
    key(d, HID_ESC);

    unlink(path);
    ui_exit();
}

int main(void)
{
    test_open_and_keys();
    test_ends();
    test_errors();
    test_run();
    test_unknown_initial();
    printf("test_ui_fontdlg: all passed\n");
    return 0;
}
