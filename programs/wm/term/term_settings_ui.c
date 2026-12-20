// The Terminal Settings dialog: scheme, font, colors, cursor, scrollback, insets.
// It only edits a ts_config; term.c applies and saves it.
#include "term_settings_ui.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "ui_font.h"


static struct {
    ui_window *dlg;
    ts_config cfg;            // the edit in progress
    ui_widget *scheme, *font_name;
    ui_widget *color[3];      // fg, bg, cursor
    ui_widget *swatch[3];
    ui_widget *shape[3];      // radios
    ui_widget *blink, *scrollback;
    ui_widget *inset_h, *inset_v;
} d;

static int *color_slot(int i)
{
    return i == 0 ? &d.cfg.fg : i == 1 ? &d.cfg.bg : &d.cfg.cursor_color;
}

static void show_colors(void)
{
    for (int i = 0; i < 3; i++) {
        ui_color_dropdown_select(d.color[i], *color_slot(i));
        ui_swatch_set(d.swatch[i], *color_slot(i));
    }
}

// The scheme drop-down follows the colors: their scheme, or "Custom" (the last item).
static void show_scheme(void)
{
    ui_list_select(d.scheme, ts_scheme_find(d.cfg.fg, d.cfg.bg, d.cfg.cursor_color), true);
}

static void on_scheme(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    int i = ui_list_selected(d.scheme);
    if (i < 0 || i >= TS_SCHEMES)
        return;   // "Custom": the colors stay as they are
    d.cfg.fg = ts_schemes[i].fg;
    d.cfg.bg = ts_schemes[i].bg;
    d.cfg.cursor_color = ts_schemes[i].cursor;
    show_colors();
}

static void on_color(ui_widget *w, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    int i = (int)(intptr_t)user;
    int c = ui_color_dropdown_color(w);
    if (c < 0)
        return;
    *color_slot(i) = c;
    ui_swatch_set(d.swatch[i], c);
    show_scheme();
}

// The font label shows the font's short name.
static void show_font(void)
{
    char text[TS_FONT_MAX + 16];
    ui_font_display_name(d.cfg.font, text, sizeof text);
    ui_widget_set_text(d.font_name, text);
}

static void on_font(ui_widget *w, int event, void *arg, void *user)
{
    (void)w;
    (void)event;
    (void)arg;
    (void)user;
    char font[TS_FONT_MAX];
    snprintf(font, sizeof font, "%s", d.cfg.font);
    if (ui_font_dialog_run(d.dlg, "Terminal Font", font, sizeof font) == UI_ID_OK) {
        snprintf(d.cfg.font, sizeof d.cfg.font, "%s", font);
        show_font();
    }
}

static void inset_error(ui_widget *field, const char *what)
{
    char msg[96];
    snprintf(msg, sizeof msg, "%s must be a number from 0 to %d.", what, TS_INSET_MAX);
    ui_message_box_run(d.dlg, "Terminal Settings", msg, UI_MB_ERROR);
    ui_widget_focus(field);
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
    int inset_h, inset_v;
    if (ts_parse_inset(ui_widget_text(d.inset_h), &inset_h) < 0) {
        inset_error(d.inset_h, "Side inset");
        return;
    }
    if (ts_parse_inset(ui_widget_text(d.inset_v), &inset_v) < 0) {
        inset_error(d.inset_v, "Top inset");
        return;
    }
    d.cfg.scrollback = lines;
    d.cfg.inset_h = inset_h;
    d.cfg.inset_v = inset_v;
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
    static const char *const labels[3] = { "Foreground:", "Background:", "Cursor color:" };
    static const char *const shapes[3] = { "Block", "Underline", "Bar" };
    ui_label_new(d.dlg, 10, 14, 96, 16, "Scheme:");
    d.scheme = ui_dropdown_new(d.dlg, 112, 10, 200, 0);
    ui_label_new(d.dlg, 10, 46, 96, 16, "Font:");
    d.font_name = ui_label_new(d.dlg, 112, 46, 130, 16, "");
    if (d.font_name != NULL)
        show_font();
    ui_widget *change = ui_button_new(d.dlg, 250, 42, 96, 24, "Change...");
    for (int i = 0; i < 3; i++) {
        int y = 78 + 32 * i;
        ui_label_new(d.dlg, 10, y + 4, 96, 16, labels[i]);
        d.color[i] = ui_color_dropdown_new(d.dlg, 112, y, 150, false);
        d.swatch[i] = ui_swatch_new(d.dlg, 272, y, 32, 22);
    }
    ui_label_new(d.dlg, 10, 178, 96, 16, "Cursor shape:");
    for (int i = 0; i < 3; i++)
        d.shape[i] = ui_radio_new(d.dlg, i == 0 ? 112 : i == 1 ? 184 : 290, 176, 0, 20, shapes[i]);
    d.blink = ui_check_new(d.dlg, 112, 204, 0, 20, "Blink");
    ui_label_new(d.dlg, 10, 238, 96, 16, "Scrollback:");
    d.scrollback = ui_field_new(d.dlg, 112, 234, 80, 0);
    ui_label_new(d.dlg, 200, 238, 80, 16, "lines");
    ui_label_new(d.dlg, 10, 270, 96, 16, "Side inset:");
    d.inset_h = ui_field_new(d.dlg, 112, 266, 80, 0);
    ui_label_new(d.dlg, 200, 270, 150, 16, "chars, each side");
    ui_label_new(d.dlg, 10, 302, 96, 16, "Top inset:");
    d.inset_v = ui_field_new(d.dlg, 112, 298, 80, 0);
    ui_label_new(d.dlg, 200, 302, 150, 16, "lines, top and bottom");
    ui_widget *ok = ui_button_new(d.dlg, 190, 338, 80, 26, "OK");
    ui_widget *cancel = ui_button_new(d.dlg, 280, 338, 80, 26, "Cancel");
    for (int i = 0; i < 3; i++)
        if (d.color[i] == NULL || d.swatch[i] == NULL || d.shape[i] == NULL)
            return false;
    if (d.scheme == NULL || d.font_name == NULL || change == NULL || d.blink == NULL || d.scrollback == NULL
        || d.inset_h == NULL || d.inset_v == NULL
        || ok == NULL || cancel == NULL)
        return false;
    for (int i = 0; i < TS_SCHEMES; i++)
        ui_list_add(d.scheme, ts_schemes[i].name, i);
    ui_list_add(d.scheme, "Custom", TS_CUSTOM);
    ui_dropdown_set_rows(d.scheme, 5);
    ui_field_set_max_length(d.scrollback, 6);
    ui_field_set_max_length(d.inset_h, 2);
    ui_field_set_max_length(d.inset_v, 2);

    char buf[12];
    ts_format_int(d.cfg.scrollback, buf, sizeof buf);
    ui_widget_set_text(d.scrollback, buf);
    ts_format_int(d.cfg.inset_h, buf, sizeof buf);
    ui_widget_set_text(d.inset_h, buf);
    ts_format_int(d.cfg.inset_v, buf, sizeof buf);
    ui_widget_set_text(d.inset_v, buf);
    ui_radio_set(d.shape[d.cfg.cursor_shape]);
    ui_check_set(d.blink, d.cfg.cursor_blink);
    show_colors();
    show_scheme();

    ui_on(d.scheme, UI_CHANGED, on_scheme, NULL);
    for (int i = 0; i < 3; i++)
        ui_on(d.color[i], UI_CHANGED, on_color, (void *)(intptr_t)i);
    ui_on(change, UI_CLICKED, on_font, NULL);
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
    d.dlg = ui_dialog_new(owner, "Terminal Settings", 370, 376, 0);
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
