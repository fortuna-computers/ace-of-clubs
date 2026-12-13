#include "settings_widgets.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void sw_number_items(ui_widget *dd, int max, bool allow_none)
{
    ui_list_clear(dd);
    if (allow_none)
        ui_list_add(dd, "none", -1);
    for (int i = 0; i <= max; i++) {
        char s[12];
        snprintf(s, sizeof s, "%d", i);
        ui_list_add(dd, s, i);
    }
}

ui_widget *sw_number_dropdown(ui_widget *parent, int x, int y, int w, int max)
{
    ui_widget *dd = ui_dropdown_new(parent, x, y, w, 0);
    if (dd != NULL)
        sw_number_items(dd, max, false);
    return dd;
}

ui_widget *sw_color_dropdown(ui_widget *parent, int x, int y, int w, bool allow_none)
{
    ui_widget *dd = ui_dropdown_new(parent, x, y, w, 0);
    if (dd != NULL) {
        sw_number_items(dd, 15, allow_none);
        ui_dropdown_set_rows(dd, 8);
    }
    return dd;
}

void sw_dropdown_value(ui_widget *dd, char *buf, size_t size)
{
    int sel = ui_list_selected(dd);
    const char *t = sel >= 0 ? ui_list_text(dd, sel) : NULL;
    snprintf(buf, size, "%s", t != NULL ? t : "");
}

void sw_dropdown_select(ui_widget *dd, const char *value)
{
    int n = ui_list_count(dd);
    for (int i = 0; i < n; i++) {
        if (strcmp(ui_list_text(dd, i), value) == 0) {
            ui_list_select(dd, i, true);
            return;
        }
    }
    ui_list_select_none(dd);
}

// ---- Swatch -----------------------------------------------------------------------------------

typedef struct {
    int color;   // 0-15, -1 none, -2 nothing
} swatch;

static int swatch_proc(ui_widget *w, int msg, void *arg)
{
    swatch *s = ui_widget_data(w);
    if (msg == UI_MSG_CREATE) {
        s->color = -2;
        return 1;
    }
    if (msg == UI_MSG_PAINT) {
        int x, y, cw, ch;
        ui_widget_rect(w, &x, &y, &cw, &ch);
        ui_draw_bevel(w, 0, 0, cw, ch, true);
        if (s->color >= 0) {
            ui_draw_rect(w, 2, 2, cw - 4, ch - 4, s->color, true);
        } else if (s->color == -1) {
            ui_draw_rect(w, 2, 2, cw - 4, ch - 4, ui_color(UI_COLOR_FACE), true);
            ui_draw_line(w, 2, 2, cw - 3, ch - 3, ui_color(UI_COLOR_TEXT));
            ui_draw_line(w, 2, ch - 3, cw - 3, 2, ui_color(UI_COLOR_TEXT));
        }
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

ui_widget *sw_swatch_new(ui_widget *parent, int x, int y, int w, int h)
{
    return ui_widget_new(parent, swatch_proc, x, y, w, h, sizeof(swatch));
}

static int color_of(const char *s)
{
    if (s == NULL)
        return -2;
    return strcmp(s, "none") == 0 ? -1 : atoi(s);
}

void sw_swatch_set(ui_widget *w, const char *color)
{
    swatch *s = ui_widget_data(w);
    s->color = color_of(color);
    ui_widget_invalidate(w);
}

// ---- Preview ----------------------------------------------------------------------------------

typedef struct {
    int bg, fg;
    int pattern;   // 0 none, 1 dots, 2 checker, -1 nothing
} preview;

static int preview_proc(ui_widget *w, int msg, void *arg)
{
    preview *p = ui_widget_data(w);
    if (msg == UI_MSG_CREATE) {
        p->pattern = -1;
        return 1;
    }
    if (msg == UI_MSG_PAINT) {
        int x, y, cw, ch;
        ui_widget_rect(w, &x, &y, &cw, &ch);
        ui_draw_rect(w, 0, 0, cw, ch, ui_color(UI_COLOR_EDGE), false);
        if (p->pattern < 0 || p->bg < 0)
            return 1;
        int iw = cw - 2, ih = ch - 2;
        ui_draw_rect(w, 1, 1, iw, ih, p->bg, true);
        if (p->pattern == 1) {            // one pixel every 4, rows offset (wm_windows.c)
            for (int py = 0; py < ih; py += 4)
                for (int px = (py / 4 % 2) * 2; px < iw; px += 4)
                    ui_draw_rect(w, 1 + px, 1 + py, 1, 1, p->fg, true);
        } else if (p->pattern == 2) {     // every other pixel: the diagonals x - y even
            ui_draw_clip(w, 1, 1, iw, ih);
            for (int k = -ih; k < iw; k += 2)
                ui_draw_line(w, 1 + k, 1, 1 + k + ih, 1 + ih, p->fg);
        }
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

ui_widget *sw_preview_new(ui_widget *parent, int x, int y, int w, int h)
{
    return ui_widget_new(parent, preview_proc, x, y, w, h, sizeof(preview));
}

void sw_preview_set(ui_widget *w, const char *color, const char *pattern, const char *pattern_color)
{
    preview *p = ui_widget_data(w);
    p->bg = color == NULL ? -1 : color_of(color);
    p->fg = color_of(pattern_color);
    p->pattern = pattern == NULL ? -1 : strcmp(pattern, "dots") == 0 ? 1
                 : strcmp(pattern, "checker") == 0 ? 2 : 0;
    if (p->fg < 0 && p->pattern > 0)
        p->pattern = 0;
    ui_widget_invalidate(w);
}
