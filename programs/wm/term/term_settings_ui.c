// The Terminal Settings dialog: cursor and scrollback (the text look is a text theme).
// It only edits a ts_config; term.c applies and saves it.
#include "term_settings_ui.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>



static struct {
    ui_window *dlg;
    ts_config cfg;            // the edit in progress
    ui_widget *color, *swatch;   // the cursor color
    ui_widget *shape[3];      // radios
    ui_widget *blink, *scrollback;
} d;

static void on_color(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    (void)user;
    int c = ui_color_dropdown_color(w);
    if (c < 0)
        return;
    d.cfg.cursor_color = c;
    ui_swatch_set(d.swatch, c);
}

static void on_ok(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    int lines;
    if (ts_parse_scrollback(ui_widget_text(d.scrollback), &lines) < 0) {
        char msg[96];
        snprintf(msg, sizeof msg, "Scrollback must be a number of lines from 0 to %d.", TS_SCROLLBACK_MAX);
        ui_message_box_run(d.dlg, "Terminal Settings", msg, UI_MB_ERROR);
        ui_widget_focus(d.scrollback);
        return;
    }
    d.cfg.scrollback = lines;
    for (int i = 0; i < 3; i++)
        if (ui_radio_get(d.shape[i]))
            d.cfg.cursor_shape = i;
    d.cfg.cursor_blink = ui_check_get(d.blink);
    ui_dialog_end(d.dlg, UI_ID_OK);
}

static void on_cancel(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    ui_dialog_end(d.dlg, UI_ID_CANCEL);
}

static bool build(void)
{
    static const char *const shapes[3] = { "Block", "Underline", "Bar" };
    ui_label_new(d.dlg, 10, 14, 96, 16, "Cursor color:");
    d.color = ui_color_dropdown_new(d.dlg, 112, 10, 150, false);
    d.swatch = ui_swatch_new(d.dlg, 272, 10, 32, 22);
    ui_label_new(d.dlg, 10, 46, 96, 16, "Cursor shape:");
    for (int i = 0; i < 3; i++)
        d.shape[i] = ui_radio_new(d.dlg, i == 0 ? 112 : i == 1 ? 184 : 290, 44, 0, 20, shapes[i]);
    d.blink = ui_check_new(d.dlg, 112, 72, 0, 20, "Blink");
    ui_label_new(d.dlg, 10, 106, 96, 16, "Scrollback:");
    d.scrollback = ui_field_new(d.dlg, 112, 102, 80, 0);
    ui_label_new(d.dlg, 200, 106, 80, 16, "lines");
    ui_widget *ok = ui_button_new(d.dlg, 190, 142, 80, 26, "OK");
    ui_widget *cancel = ui_button_new(d.dlg, 280, 142, 80, 26, "Cancel");
    for (int i = 0; i < 3; i++)
        if (d.shape[i] == NULL)
            return false;
    if (d.color == NULL || d.swatch == NULL || d.blink == NULL || d.scrollback == NULL
        || ok == NULL || cancel == NULL)
        return false;
    ui_field_set_max_length(d.scrollback, 6);

    char buf[12];
    ts_format_int(d.cfg.scrollback, buf, sizeof buf);
    ui_widget_set_text(d.scrollback, buf);
    ui_radio_set(d.shape[d.cfg.cursor_shape]);
    ui_check_set(d.blink, d.cfg.cursor_blink);
    ui_color_dropdown_select(d.color, d.cfg.cursor_color);
    ui_swatch_set(d.swatch, d.cfg.cursor_color);

    ui_on(d.color, UI_CHANGED, on_color, NULL);
    ui_on(ok, UI_CLICKED, on_ok, NULL);
    ui_on(cancel, UI_CLICKED, on_cancel, NULL);
    ui_window_set_default(d.dlg, ok);
    ui_window_set_cancel(d.dlg, cancel);
    return true;
}

int term_settings_run(ui_window *owner, ts_config *cfg)
{
    memset(&d, 0, sizeof d);
    d.cfg = *cfg;
    d.dlg = ui_dialog_new(owner, "Terminal Settings", 370, 180, 0);
    if (d.dlg == NULL)
        return -1;
    if (!build()) {
        int err = errno;
        fprintf(stderr, "term: settings dialog: can't make the widgets: %s\n", strerror(err));
        ui_widget_destroy(d.dlg);
        errno = err;
        return -1;
    }
    int r = ui_dialog_run(d.dlg);
    if (r == UI_ID_OK)
        *cfg = d.cfg;
    return r;
}
