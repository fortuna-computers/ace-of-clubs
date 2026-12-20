// Host test of the Terminal Settings dialog (16.30): picking from its
// drop-downs must leave the dialog alive, so Cancel still ends it.
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "fake_backend.h"
#include "term_settings_ui.h"
#include "ui_internal.h"

#define DLG 2          // the dialog's window id (the owner is 1)

static void click(int win, int x, int y)
{
    fake_press(win, UI_BUTTON_LEFT, x, y, true);
    fake_press(win, UI_BUTTON_LEFT, x, y, false);
}

static int last_popup(void)
{
    int id = 0;
    for (const char *p = fake_log(); (p = strstr(p, "popup ")) != NULL; p += 6)
        sscanf(p + 6, "%d", &id);
    return id;
}

static void open_scheme(int id, void *user)
{
    (void)id, (void)user;
    click(DLG, 112 + 10, 10 + 8);   // the Scheme drop-down's box
}

static void pick_row(int id, void *user)
{
    (void)id, (void)user;
    int p = last_popup();
    assert(p > DLG);
    click(p, 20, 2 + 16 * 1 + 3);   // the second row ("Black on white")
}

static void open_color(int id, void *user)
{
    (void)id, (void)user;
    // The first popup is gone from the card by now, though the dialog runs
    // inside a callback (the real program: a menu pick), where dead windows
    // are not freed until the callback returns.
    assert(fake_count("destroy 3") == 1);
    click(DLG, 112 + 10, 78 + 8);   // the Foreground color drop-down
}

static void pick_color(int id, void *user)
{
    (void)id, (void)user;
    int p = last_popup();
    assert(p > DLG);
    click(p, 20, 20);
}

static void press_cancel(int id, void *user)
{
    (void)id, (void)user;
    click(DLG, 280 + 10, 338 + 10);
}

static int result = -1;

static void run_in_callback(int id, void *user)
{
    (void)id;
    ts_config cfg = { .font = "0", .fg = 15, .bg = 0, .cursor_color = 6, .scrollback = 1000 };
    result = term_settings_run(user, &cfg);
}

static void give_up(int id, void *user)
{
    (void)id, (void)user;
    if (fake_count("destroy 2") > 0)   // the Cancel click ended it in this very dispatch
        return;
    fprintf(stderr, "test_term_settings_ui: the dialog did not end; the card saw:\n%s\n", fake_log());
    _exit(1);
}

int main(void)
{
    fake_reset();
    assert(ui_init() == 0);
    ui_window *owner = ui_window_new("Terminal", 300, 200, 0);
    fake_geometry(1, 50, 40, 300, 200);
    assert(owner != NULL && ui_dispatch() == 0);
    fake_geometry(DLG, 60, 30, 370, 376);
    ui_timer(10, false, open_scheme, NULL);
    ui_timer(60, false, pick_row, NULL);
    ui_timer(110, false, open_color, NULL);
    ui_timer(160, false, pick_color, NULL);
    ui_timer(210, false, press_cancel, NULL);
    ui_timer(600000, false, give_up, NULL);   // the fake clock jumps to the next timer
    ui_timer(1, false, run_in_callback, owner);
    fake_advance(2);
    assert(ui_dispatch() == 0);   // runs the dialog inside a dispatch, as a menu pick does
    assert(result == UI_ID_CANCEL);
    ui_exit();
    printf("test_term_settings_ui: all passed\n");
    return 0;
}
