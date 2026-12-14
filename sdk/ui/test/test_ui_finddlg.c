// Host tests for the find dialog (sdk/ui, task 9.4d2) against the fake window
// manager. Run with `make test`.
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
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

static void click(ui_widget *w)
{
    int x, y, cw, ch;
    ui_widget_rect(w, &x, &y, &cw, &ch);
    for (ui_widget *p = w->parent; p != NULL && p->parent != NULL; p = p->parent) {   // to the window
        int px, py, pw, ph;
        ui_widget_rect(p, &px, &py, &pw, &ph);
        x += px, y += py;
    }
    int id = ui_window_id(ui__root(w));
    fake_press(id, UI_BUTTON_LEFT, x + cw / 2, y + ch / 2, true);
    fake_press(id, UI_BUTTON_LEFT, x + cw / 2, y + ch / 2, false);
    assert(ui_dispatch() == 0);
}


static struct {
    int nfind, ndone, result;
    ui_find_req last;
} got;

static void on_event(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)user;
    if (event == UI_FIND) {
        got.nfind++;
        got.last = *(ui_find_req *)arg;
    } else if (event == UI_DIALOG_DONE) {
        got.ndone++;
        got.result = *(int *)arg;
    }
}

static ui_widget *nth_field(ui_widget *dlg, int n)
{
    size_t s, e;
    ui_widget *found = NULL;
    quiet(true);   // ui_field_selection complains about every other widget
    for (ui_widget *c = dlg->first; c != NULL && found == NULL; c = c->next) {
        if (ui_field_selection(c, &s, &e) == 0 && n-- == 0)
            found = c;
    }
    quiet(false);
    return found;
}

static ui_widget *by_text(ui_widget *dlg, const char *text)
{
    for (ui_widget *c = dlg->first; c != NULL; c = c->next) {
        if (strcmp(ui_widget_text(c), text) == 0 && (c->flags & UI_FOCUSABLE))
            return c;
        for (ui_widget *g = c->first; g != NULL; g = g->next) {
            if (strcmp(ui_widget_text(g), text) == 0 && (g->flags & UI_FOCUSABLE))
                return g;
        }
    }
    return NULL;
}

static void type(ui_window *dlg, const char *s)
{
    int id = ui_window_id(dlg);
    for (; *s != '\0'; s++) {
        fake_key(id, 0x04, (uint32_t)*s, 0, true);
        fake_key(id, 0x04, (uint32_t)*s, 0, false);
        assert(ui_dispatch() == 0);
    }
}

static ui_window *open_dialog(ui_window *owner, bool replace, const ui_find_req *init)
{
    memset(&got, 0, sizeof got);
    ui_window *d = ui_find_dialog(owner, replace, init, on_event, NULL);
    assert(d != NULL && ui_dispatch() == 0);
    return d;
}

static void test_find_mode(void)
{
    ui_window *win = setup();
    ui_find_req init = { .flags = UI_FIND_CASE };
    strcpy(init.what, "abc");
    ui_window *d = open_dialog(win, false, &init);
    assert(fake_count("owner 1 modal \"Find\"") == 1);
    assert(strcmp(ui_widget_text(nth_field(d, 0)), "abc") == 0 && nth_field(d, 1) == NULL);
    assert(by_text(d, "Replace") == NULL && by_text(d, "Up") != NULL);
    assert(ui_check_get(by_text(d, "Match case")) && !ui_check_get(by_text(d, "Whole word")));
    assert(ui_radio_get(by_text(d, "Down")));
    click(by_text(d, "Find Next"));
    assert(got.nfind == 1 && got.last.action == UI_FIND_NEXT && got.last.flags == UI_FIND_CASE);
    assert(strcmp(got.last.what, "abc") == 0 && got.last.with[0] == '\0');
    assert(got.ndone == 1 && got.result == UI_ID_OK);

    // Up, Whole word and Wrap around.
    d = open_dialog(win, false, NULL);
    type(d, "x");
    click(by_text(d, "Up"));
    click(by_text(d, "Whole word"));
    click(by_text(d, "Wrap around"));
    key(d, HID_ENTER);
    assert(got.nfind == 1 && got.last.flags == (UI_FIND_UP | UI_FIND_WORD | UI_FIND_WRAP));
    assert(strcmp(got.last.what, "x") == 0 && got.result == UI_ID_OK);

    // Cancel and Esc emit nothing.
    d = open_dialog(win, false, NULL);
    click(by_text(d, "Cancel"));
    assert(got.nfind == 0 && got.ndone == 1 && got.result == UI_ID_CANCEL);
    d = open_dialog(win, false, NULL);
    key(d, HID_ESC);
    assert(got.nfind == 0 && got.result == UI_ID_CANCEL);
    ui_exit();
}

static void test_empty_what(void)
{
    ui_window *win = setup();
    ui_window *d = open_dialog(win, true, NULL);
    assert(!ui_widget_enabled(by_text(d, "Find Next")) && !ui_widget_enabled(by_text(d, "Replace")));
    assert(!ui_widget_enabled(by_text(d, "Replace All")) && ui_widget_enabled(by_text(d, "Cancel")));
    key(d, HID_ENTER);
    click(by_text(d, "Find Next"));
    assert(got.nfind == 0 && got.ndone == 0);
    type(d, "q");
    assert(ui_widget_enabled(by_text(d, "Find Next")) && ui_widget_enabled(by_text(d, "Replace")));
    assert(ui_widget_enabled(by_text(d, "Replace All")));
    key(d, 0x2A);   // Backspace
    assert(!ui_widget_enabled(by_text(d, "Find Next")));
    key(d, HID_ESC);
    ui_exit();
}

static void test_replace_mode(void)
{
    ui_window *win = setup();
    ui_find_req init = { .flags = UI_FIND_UP | UI_FIND_WRAP };
    strcpy(init.what, "old");
    strcpy(init.with, "new");
    ui_window *d = open_dialog(win, true, &init);
    assert(fake_count("owner 1 modal \"Replace\"") == 1);
    assert(by_text(d, "Up") == NULL && by_text(d, "Down") == NULL);
    assert(strcmp(ui_widget_text(nth_field(d, 1)), "new") == 0);

    click(by_text(d, "Find Next"));
    assert(got.nfind == 1 && got.last.action == UI_FIND_NEXT && got.last.flags == UI_FIND_WRAP);
    assert(strcmp(got.last.what, "old") == 0 && strcmp(got.last.with, "new") == 0);
    click(by_text(d, "Replace"));
    assert(got.nfind == 2 && got.last.action == UI_FIND_REPLACE_ONE);
    click(by_text(d, "Replace All"));
    assert(got.nfind == 3 && got.last.action == UI_FIND_REPLACE_ALL && got.ndone == 0);
    click(by_text(d, "Cancel"));
    assert(got.ndone == 1 && got.result == UI_ID_CANCEL);
    ui_exit();
}

// A message box from the callback, over the dialog.
static int box_result;
static void on_find_box(ui_widget *w, int event, void *arg, void *user)
{
    (void)arg, (void)user;
    if (event == UI_FIND)
        box_result = ui_message_box_run(w, "Find", "Not found", 0);
}

static void close_box(int id, void *user)
{
    (void)id, (void)user;
    for (ui_widget *r = ui_g.windows; r != NULL; r = r->win->next) {
        if (r->win->dialog && !r->win->ended && !r->dying && by_text(r, "OK") != NULL) {
            click(by_text(r, "OK"));
            return;
        }
    }
    assert(!"message box not found");
}

static void test_message_box_from_callback(void)
{
    ui_window *win = setup();
    ui_find_req init = { 0 };
    strcpy(init.what, "zz");
    ui_window *d = ui_find_dialog(win, true, &init, on_find_box, NULL);
    assert(d != NULL && ui_dispatch() == 0);
    ui_timer(10, false, close_box, NULL);
    click(by_text(d, "Find Next"));
    assert(box_result == UI_ID_OK);
    click(by_text(d, "Cancel"));
    ui_exit();
}

static void test_limits_and_errors(void)
{
    ui_window *win = setup();
    ui_window *d = open_dialog(win, true, NULL);
    char big[200];
    memset(big, 'a', sizeof big - 1);
    big[sizeof big - 1] = '\0';
    type(d, big);
    click(by_text(d, "Find Next"));
    assert(got.nfind == 1 && strlen(got.last.what) == UI_FIND_TEXT_MAX - 1);
    key(d, HID_ESC);

    quiet(true);
    errno = 0;
    assert(ui_find_dialog_run(win, false, NULL, NULL, NULL) == -1 && errno == EINVAL);
    ui_find_req bad = { .flags = 0x100 };
    errno = 0;
    assert(ui_find_dialog(win, false, &bad, NULL, NULL) == NULL && errno == EINVAL);
    memset(&bad, 'a', sizeof bad);
    bad.flags = 0;
    errno = 0;
    assert(ui_find_dialog(win, false, &bad, NULL, NULL) == NULL && errno == EINVAL);
    errno = 0;
    ui_find_req ok = { 0 };
    assert(ui_find_dialog(NULL, false, &ok, NULL, NULL) != NULL);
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

static void edit_and_replace_all(int id, void *user)
{
    (void)id, (void)user;
    find_box();
    type(timer_box, "!");
    click(by_text(timer_box, "Replace All"));
    type(timer_box, "?");   // typed after the last request: not kept
    click(by_text(timer_box, "Cancel"));
}

static void find_next_down(int id, void *user)
{
    (void)id, (void)user;
    find_box();
    click(by_text(timer_box, "Up"));
    click(by_text(timer_box, "Find Next"));
}

static void destroy_owner(int id, void *user)
{
    (void)id;
    ui_widget_destroy(user);
}

static void test_run(void)
{
    ui_window *win = setup();
    ui_find_req req = { .flags = UI_FIND_CASE };
    strcpy(req.what, "ab");
    strcpy(req.with, "cd");
    ui_timer(10, false, edit_and_replace_all, NULL);
    assert(ui_find_dialog_run(win, true, &req, NULL, NULL) == UI_ID_CANCEL);
    assert(req.action == UI_FIND_REPLACE_ALL && req.flags == UI_FIND_CASE);
    assert(strcmp(req.what, "!") == 0);   // the typed text replaced the selected "ab"
    assert(strcmp(req.with, "cd") == 0);

    ui_find_req r2 = { 0 };
    strcpy(r2.what, "k");
    ui_timer(10, false, find_next_down, NULL);
    assert(ui_find_dialog_run(win, false, &r2, NULL, NULL) == UI_ID_OK);
    assert(r2.action == UI_FIND_NEXT && r2.flags == UI_FIND_UP && strcmp(r2.what, "k") == 0);

    ui_timer(10, false, destroy_owner, win);
    assert(ui_find_dialog_run(win, false, &r2, NULL, NULL) == -1 && errno == ECANCELED);
    ui_exit();
}

int main(void)
{
    test_find_mode();
    test_empty_what();
    test_replace_mode();
    test_message_box_from_callback();
    test_limits_and_errors();
    test_run();
    printf("test_ui_finddlg: all passed\n");
    return 0;
}
