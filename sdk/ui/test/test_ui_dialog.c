// Host tests for dialogs (sdk/ui, task 9.2.12a) against the fake window
// manager: ui_dialog_new / ui_dialog_end / ui_dialog_run, UI_DIALOG_DONE,
// the close box and Esc, aborts. Run with `make test` in kernel/.
#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "ui.h"
#include "ui_internal.h"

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

// The owner: window 1.
static ui_window *setup(void)
{
    fake_reset();
    assert(ui_init() == 0);
    ui_window *win = ui_window_new("Owner", 300, 200, 0);
    assert(win != NULL && ui_dispatch() == 0);
    fake_clear();
    return win;
}

// UI_DIALOG_DONE's log: results (and errno when < 0) in order.
static struct {
    int n;
    int result[8], err[8];
    ui_widget *who[8];
} done;

static void on_done(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)user;
    int i = done.n++;
    assert(i < 8);
    done.result[i] = *(int *)arg;
    done.err[i] = *(int *)arg < 0 ? errno : 0;
    done.who[i] = w;
}

static ui_window *dialog(ui_window *owner)
{
    ui_window *d = ui_dialog_new(owner, "Dlg", 120, 60, 0);
    assert(d != NULL);
    assert(ui_on(d, UI_DIALOG_DONE, on_done, NULL) == 0);
    return d;
}

static void test_new(void)
{
    ui_window *win = setup();
    ui_window *d = ui_dialog_new(win, "Ask", 120, 60, 0);
    assert(d != NULL && ui_window_id(d) == 2);
    assert(fake_count("create 2 120x60 bg15 fixed owner 1 modal \"Ask\"") == 1);
    ui_window *free_dlg = ui_dialog_new(NULL, "Free", 80, 40, UI_RESIZABLE);
    assert(free_dlg != NULL);
    assert(fake_count("create 3 80x40 bg15 owner 0 modal \"Free\"") == 1);
    // A plain window's line has neither.
    assert(fake_count("create 1 300x200 bg15 fixed \"Owner\"") == 0);   // cleared before

    quiet(true);
    errno = 0;
    assert(ui_dialog_new(win, "x", 0, 60, 0) == NULL && errno == EINVAL);
    errno = 0;
    assert(ui_dialog_new(win, "x", 60, 0, 0) == NULL && errno == EINVAL);
    ui_widget *b = ui_button_new(win, 0, 0, 50, 20, "B");
    errno = 0;
    assert(ui_dialog_new(b, "x", 60, 60, 0) == NULL && errno == EINVAL);
    // Not a dialog: end and run refuse.
    errno = 0;
    assert(ui_dialog_end(win, 1) == -1 && errno == EINVAL);
    errno = 0;
    assert(ui_dialog_run(win) == -1 && errno == EINVAL);
    quiet(false);
    ui_exit();
}

static int again_err;
static void end_again(ui_widget *w, int event, void *arg, void *user)
{
    (void)event, (void)arg, (void)user;
    errno = 0;
    assert(ui_dialog_end(w, 1) == -1);
    again_err = errno;
}

static void test_end(void)
{
    ui_window *win = setup();
    done.n = 0;
    ui_window *d = dialog(win);
    assert(ui_dispatch() == 0);
    fake_clear();
    assert(ui_dialog_end(d, 7) == 0);
    assert(done.n == 1 && done.result[0] == 7 && done.who[0] == d);
    assert(fake_count("destroy 2") == 1);
    assert(ui_dispatch() == 0);
    assert(fake_count("destroy 2") == 1 && done.n == 1);   // once
    assert(ui_widget_destroy(win) == 0 && ui_dispatch() == 0);

    // A second end, a result < 0: EINVAL.
    win = ui_window_new("W", 100, 100, 0);
    d = dialog(win);
    quiet(true);
    errno = 0;
    assert(ui_dialog_end(d, -1) == -1 && errno == EINVAL);
    quiet(false);
    // A second end from its DONE callback (it has ended): EINVAL.
    done.n = 0;
    assert(ui_on(d, UI_DIALOG_DONE, end_again, NULL) == 0);
    quiet(true);
    assert(ui_dialog_end(d, UI_ID_OK) == 0 && again_err == EINVAL);
    quiet(false);
    ui_exit();
}

static int closes;
static void on_close(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)arg, (void)user;
    closes++;
}

static int clicks;
static void on_click(ui_widget *w, int event, void *arg, void *user)
{
    (void)w, (void)event, (void)arg, (void)user;
    clicks++;
}

static void test_close_and_esc(void)
{
    ui_window *win = setup();
    // The close box with no UI_CLOSE callback: UI_ID_CANCEL.
    done.n = 0;
    ui_window *d = dialog(win);
    assert(ui_dispatch() == 0);
    fake_wm(WM_EV_CLOSE_REQUESTED, ui_window_id(d));
    assert(ui_dispatch() == 0);
    assert(done.n == 1 && done.result[0] == UI_ID_CANCEL && fake_count("destroy 2") == 1);
    // With a callback: only the callback.
    done.n = 0;
    d = dialog(win);
    assert(ui_on(d, UI_CLOSE, on_close, NULL) == 0);
    assert(ui_dispatch() == 0);
    fake_wm(WM_EV_CLOSE_REQUESTED, ui_window_id(d));
    assert(ui_dispatch() == 0);
    assert(closes == 1 && done.n == 0);
    assert(ui_dialog_end(d, UI_ID_OK) == 0 && done.n == 1);

    // Esc with no cancel widget: UI_ID_CANCEL.
    done.n = 0;
    d = dialog(win);
    assert(ui_dispatch() == 0);
    int id = ui_window_id(d);
    fake_key(id, HID_ESC, 0x1B, 0, true);
    fake_key(id, HID_ESC, 0x1B, 0, false);
    assert(ui_dispatch() == 0);
    assert(done.n == 1 && done.result[0] == UI_ID_CANCEL);
    // With a cancel button: its click; the program decides.
    done.n = 0;
    d = dialog(win);
    ui_widget *cancel = ui_button_new(d, 10, 10, 60, 20, "Cancel");
    assert(ui_on(cancel, UI_CLICKED, on_click, NULL) == 0);
    assert(ui_window_set_cancel(d, cancel) == 0);
    assert(ui_dispatch() == 0);
    id = ui_window_id(d);
    fake_key(id, HID_ESC, 0x1B, 0, true);
    fake_key(id, HID_ESC, 0x1B, 0, false);
    assert(ui_dispatch() == 0);
    assert(clicks == 1 && done.n == 0);

    // ui_widget_destroy on a dialog: DONE with UI_ID_CANCEL.
    assert(ui_widget_destroy(d) == 0);
    assert(done.n == 1 && done.result[0] == UI_ID_CANCEL);
    ui_exit();
}

// ---- ui_dialog_run --------------------------------------------------------------

static ui_window *run_dlg[2];
static ui_window *run_owner, *run_main;
static int inner_result, inner_err;

static void end_with_3(int id, void *user)
{
    (void)id, (void)user;
    assert(ui_dialog_end(run_dlg[0], 3) == 0);
}

static void quit_now(int id, void *user)
{
    (void)id, (void)user;
    ui_quit();
}

static void end_outer_5(int id, void *user)
{
    (void)id, (void)user;
    assert(ui_dialog_end(run_dlg[0], 5) == 0);
}

static void end_inner_6(int id, void *user)
{
    (void)id, (void)user;
    assert(ui_dialog_end(run_dlg[1], 6) == 0);
}

// Opens the inner dialog over the outer one and runs it.
static void open_inner(int id, void *user)
{
    (void)id, (void)user;
    run_dlg[1] = dialog(run_main);   // ending the outer one doesn't end it
    ui_timer(10, false, end_outer_5, NULL);
    ui_timer(30, false, end_inner_6, NULL);
    inner_result = ui_dialog_run(run_dlg[1]);
    inner_err = errno;
    // The outer one ended first, its result kept for its own run.
    assert(done.n == 2 && done.result[0] == 5 && done.result[1] == 6);
}

static void destroy_owner(int id, void *user)
{
    (void)id, (void)user;
    assert(ui_widget_destroy(run_owner) == 0);
}

static void test_run(void)
{
    ui_window *win = setup();
    run_main = win;
    // A timer ends it with 3.
    done.n = 0;
    run_dlg[0] = dialog(win);
    ui_timer(10, false, end_with_3, NULL);
    assert(ui_dialog_run(run_dlg[0]) == 3 && done.n == 1 && done.result[0] == 3);

    // ui_quit: ECANCELED, and the next ui_run returns at once.
    done.n = 0;
    run_dlg[0] = dialog(win);
    ui_timer(10, false, quit_now, NULL);
    errno = 0;
    assert(ui_dialog_run(run_dlg[0]) == -1 && errno == ECANCELED);
    assert(done.n == 1 && done.result[0] == -1 && done.err[0] == ECANCELED);
    assert(ui_run() == 0);

    // Nested: the outer ends first; the inner still runs, then the outer
    // returns its own result.
    done.n = 0;
    run_dlg[0] = dialog(win);
    ui_timer(5, false, open_inner, NULL);
    assert(ui_dialog_run(run_dlg[0]) == 5);
    assert(inner_result == 6);

    // The owner destroyed inside a run: ECANCELED, DONE got -1.
    done.n = 0;
    run_owner = ui_window_new("O2", 100, 100, 0);
    run_dlg[0] = dialog(run_owner);
    ui_timer(10, false, destroy_owner, NULL);
    errno = 0;
    assert(ui_dialog_run(run_dlg[0]) == -1 && errno == ECANCELED);
    assert(done.n == 1 && done.result[0] == -1 && done.err[0] == ECANCELED);

    // The WM gone: ECONNRESET.
    done.n = 0;
    run_dlg[0] = dialog(win);
    assert(ui_dispatch() == 0);
    fake_fail_next_event(ECONNRESET);
    errno = 0;
    assert(ui_dialog_run(run_dlg[0]) == -1 && errno == ECONNRESET);
    assert(done.n == 1 && done.result[0] == -1 && done.err[0] == ECONNRESET);
    ui_exit();
}

// A dialog over a dialog: destroying the root owner ends both, newest first.
static void test_chain(void)
{
    ui_window *win = setup();
    done.n = 0;
    ui_window *a = dialog(win);
    ui_window *b = dialog(a);
    ui_window *other = dialog(NULL);   // no owner: not in win's chain
    assert(ui_dispatch() == 0);
    assert(fake_count("owner 2 modal") == 1);
    fake_clear();
    assert(ui_widget_destroy(win) == 0);
    assert(done.n == 2 && done.who[0] == b && done.who[1] == a);
    assert(done.err[0] == ECANCELED && done.err[1] == ECANCELED);
    assert(ui_dispatch() == 0);
    assert(fake_count("destroy 1") == 1 && fake_count("destroy 2") == 1
           && fake_count("destroy 3") == 1 && fake_count("destroy 4") == 0);
    // ui_exit ends what is left.
    done.n = 0;
    ui_exit();
    assert(done.n == 1 && done.who[0] == other && done.err[0] == ECANCELED);
}

int main(void)
{
    test_new();
    test_end();
    test_close_and_esc();
    test_run();
    test_chain();
    printf("test_ui_dialog: all passed\n");
    return 0;
}
