// Color drop-down and swatch (ui.h, task 9.3c1): the palette's 16 colors
// picked by name, and a box showing one. Settings and the terminal's
// settings dialog use them.
#include "ui_internal.h"

#include <errno.h>
#include <stdio.h>

#define NCOLORS 16

// The card's palette names (card src/framebuffer/palette.c).
static const char *const names[NCOLORS] = {
    "Black", "Navy", "Dark green", "Blue", "Green", "Sky blue", "Lime", "Cyan",
    "Red", "Magenta", "Dark orange", "Violet", "Orange", "Pink", "Yellow", "White",
};

ui_widget *ui_color_dropdown_new(ui_widget *parent, int x, int y, int w, bool allow_none)
{
    ui_widget *dd = ui_dropdown_new(parent, x, y, w, 0);
    if (dd == NULL)
        return NULL;
    ui__dropdown_set_color(dd);
    if (allow_none)
        ui_list_add(dd, "none", -1);
    for (int i = 0; i < NCOLORS; i++) {
        char s[20];
        snprintf(s, sizeof s, "%d %s", i, names[i]);
        ui_list_add(dd, s, i);
    }
    ui_dropdown_set_rows(dd, 8);
    return dd;
}

int ui_color_dropdown_color(ui_widget *dd)
{
    if (!ui__alive(dd, "ui_color_dropdown_color"))
        return -2;
    if (!ui__dropdown_is_color(dd)) {
        ui__fail("ui_color_dropdown_color", EINVAL, "not a color drop-down");
        return -2;
    }
    int sel = ui_list_selected(dd);
    return sel < 0 ? -2 : (int)ui_list_data(dd, sel);
}

int ui_color_dropdown_select(ui_widget *dd, int color)
{
    const char *fn = "ui_color_dropdown_select";
    if (!ui__alive(dd, fn))
        return -1;
    if (!ui__dropdown_is_color(dd))
        return ui__fail(fn, EINVAL, "not a color drop-down");
    if (color == -2)
        return ui_list_select_none(dd);
    if (color < -1 || color >= NCOLORS)
        return ui__fail(fn, EINVAL, "color %d", color);
    int n = ui_list_count(dd);
    for (int i = 0; i < n; i++) {
        if (ui_list_data(dd, i) == color)
            return ui_list_select(dd, i, true);
    }
    return ui__fail(fn, EINVAL, "no \"none\" item in this drop-down");
}

// ---- Swatch ------------------------------------------------------------------------------------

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

ui_widget *ui_swatch_new(ui_widget *parent, int x, int y, int w, int h)
{
    return ui_widget_new(parent, swatch_proc, x, y, w, h, sizeof(swatch));
}

int ui_swatch_set(ui_widget *w, int color)
{
    const char *fn = "ui_swatch_set";
    if (!ui__alive(w, fn))
        return -1;
    if (w->proc != swatch_proc)
        return ui__fail(fn, EINVAL, "not a swatch");
    if (color < -2 || color >= NCOLORS)
        return ui__fail(fn, EINVAL, "color %d", color);
    ((swatch *)ui_widget_data(w))->color = color;
    ui_widget_invalidate(w);
    return 0;
}
