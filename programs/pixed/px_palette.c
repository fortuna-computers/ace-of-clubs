// px_palette.c: see px_palette.h.
#include "px_palette.h"

#include <stdlib.h>

#define CELL 14
#define COLS 2
#define PAIR_X (COLS * CELL + 12)
#define PAIR_SIZE 24

typedef struct {
    px_doc *doc;
    void (*changed)(void *user);
    void *user;
} palette;

static void swatch(ui_widget *w, const palette *p, int x, int y, int size, int color)
{
    ui_draw_rect(w, x, y, size, size, color, true);
    if (color == p->doc->im.transparent)
        ui_draw_text(w, x + size / 2 - 3, y + (size - ui_font_height(w)) / 2, "T",
                     color == 0 ? 15 : 0, -1);
}

static int palette_proc(ui_widget *w, int msg, void *arg)
{
    palette *p = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_PAINT: {
        ui_draw_rect(w, 0, 0, PX_PAL_WIDTH, PX_PAL_HEIGHT, ui_color(UI_COLOR_FACE), true);
        for (int i = 0; i < 16; i++)
            swatch(w, p, (i / 8) * CELL, (i % 8) * CELL, CELL, i);
        ui_draw_rect(w, 0, 0, COLS * CELL, 8 * CELL, ui_color(UI_COLOR_BEVEL_DARK), false);
        // The pair: the secondary square behind, the primary in front.
        swatch(w, p, PAIR_X + 10, 10, PAIR_SIZE, p->doc->secondary);
        ui_draw_rect(w, PAIR_X + 10, 10, PAIR_SIZE, PAIR_SIZE, ui_color(UI_COLOR_TEXT), false);
        ui_draw_rect(w, PAIR_X, 0, PAIR_SIZE, PAIR_SIZE, ui_color(UI_COLOR_FACE), true);
        swatch(w, p, PAIR_X + 1, 1, PAIR_SIZE - 2, p->doc->primary);
        ui_draw_rect(w, PAIR_X, 0, PAIR_SIZE, PAIR_SIZE, ui_color(UI_COLOR_TEXT), false);
        return 1; }
    case UI_MSG_MOUSE_DOWN: {
        ui_mouse *m = arg;
        if (m->x < 0 || m->y < 0 || m->x >= COLS * CELL || m->y >= 8 * CELL)
            return 1;
        int color = (m->x / CELL) * 8 + m->y / CELL;
        if (m->button == UI_BUTTON_LEFT)
            p->doc->primary = color;
        else if (m->button == UI_BUTTON_RIGHT)
            p->doc->secondary = color;
        else
            return 1;
        ui_widget_invalidate(w);
        if (p->changed != NULL)
            p->changed(p->user);
        return 1; }
    }
    return ui_default_proc(w, msg, arg);
}

ui_widget *px_palette_new(ui_widget *parent, int x, int y, px_doc *doc,
                          void (*changed)(void *user), void *user)
{
    ui_widget *w = ui_widget_new(parent, palette_proc, x, y, PX_PAL_WIDTH, PX_PAL_HEIGHT,
                                 sizeof(palette));
    if (w == NULL)
        return NULL;
    palette *p = ui_widget_data(w);
    p->doc = doc;
    p->changed = changed;
    p->user = user;
    return w;
}

void px_palette_refresh(ui_widget *w)
{
    ui_widget_invalidate(w);
}
