// Group box (task 9.2.10): an etched frame with a caption, and a real
// parent: its children are placed from its top-left corner, clipped to it,
// hidden and disabled with it. It handles no mouse or keys (they bubble).
#include "ui_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

static int group_proc(ui_widget *w, int msg, void *arg)
{
    if (msg != UI_MSG_PAINT)
        return ui_default_proc(w, msg, arg);
    int fh = ui_font_height(w), top = fh / 2;
    ui_draw_rect(w, 0, top, w->w - 1, w->h - 1 - top, ui_color(UI_COLOR_BEVEL_DARK), false);
    ui_draw_rect(w, 1, top + 1, w->w - 1, w->h - 1 - top, ui_color(UI_COLOR_BEVEL_LIGHT), false);
    // The caption (its first line) cuts the top edge.
    const char *text = ui_widget_text(w);
    size_t len = strcspn(text, "\n");
    if (len == 0)
        return 1;
    char *cap = malloc(len + 1);
    if (cap == NULL)
        return 1;
    memcpy(cap, text, len);
    cap[len] = '\0';
    int tw = ui_text_width(w, cap);
    ui_draw_rect(w, 6, 0, tw + 4, fh, ui_color(UI_COLOR_FACE), true);
    ui_draw_text(w, 8, 0, cap,
                 ui_color(ui_widget_enabled(w) ? UI_COLOR_TEXT : UI_COLOR_TEXT_DISABLED), -1);
    free(cap);
    return 1;
}

ui_widget *ui_group_new(ui_widget *parent, int x, int y, int w, int h, const char *text)
{
    if (w <= 0 || h <= 0) {
        ui__fail("ui_group_new", EINVAL, "size %dx%d: both are required", w, h);
        return NULL;
    }
    return ui__text_widget_new("ui_group_new", parent, group_proc, x, y, w, h, text, 0, 0);
}
