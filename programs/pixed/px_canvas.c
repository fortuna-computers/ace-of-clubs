// px_canvas.c: see px_canvas.h.
#include "px_canvas.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "px_image.h"
#include "px_runs.h"
#include "px_tools.h"
#include "px_undo.h"

typedef struct {
    px_doc *doc;
    px_canvas_hooks hooks;
    void *user;
    int ox, oy;              // first visible cell
    // The stroke in progress.
    bool active;
    int button;
    px_image base;           // the image as it was at the press
    int sx, sy;              // the press cell
    int lx, ly;              // the last cell
    px_rect shape;           // Line/Rect: what the current shape drew
    px_rect bounds;          // everything the stroke touched
} canvas;

static px_rect rect_union(px_rect a, px_rect b)
{
    if (a.w == 0)
        return b;
    if (b.w == 0)
        return a;
    int x0 = a.x < b.x ? a.x : b.x, y0 = a.y < b.y ? a.y : b.y;
    int x1 = a.x + a.w > b.x + b.w ? a.x + a.w : b.x + b.w;
    int y1 = a.y + a.h > b.y + b.h ? a.y + a.h : b.y + b.h;
    return (px_rect){ x0, y0, x1 - x0, y1 - y0 };
}

// ---- Painting -------------------------------------------------------------------

typedef struct {
    ui_widget *w;
    const canvas *c;
    int y;                  // the cell row being drawn
    int first;              // the first cell of the row that is drawn
} row_ctx;

// Transparent cells: a checkerboard. From 4x each cell holds 2x2 squares;
// below, whole cells alternate.
static void draw_transparent(row_ctx *r, int x, int len)
{
    int z = r->c->doc->zoom;
    int field = ui_color(UI_COLOR_FIELD), face = ui_color(UI_COLOR_FACE);
    for (int i = x; i < x + len; i++) {
        int px = (i - r->c->ox) * z, py = (r->y - r->c->oy) * z;
        if (z >= 4) {
            int h = z / 2;
            for (int q = 0; q < 4; q++)
                ui_draw_rect(r->w, px + (q & 1) * h, py + (q >> 1) * h, h, h,
                             ((q ^ (q >> 1)) & 1) ? face : field, true);
        } else {
            ui_draw_rect(r->w, px, py, z, z, ((i + r->y) & 1) ? face : field, true);
        }
    }
}

static void on_run(void *user, int x, int len, int color)
{
    row_ctx *r = user;
    x += r->first;
    if (color < 0) {
        draw_transparent(r, x, len);
        return;
    }
    int z = r->c->doc->zoom;
    ui_draw_rect(r->w, (x - r->c->ox) * z, (r->y - r->c->oy) * z, len * z, z, color, true);
}

static void paint(ui_widget *w, canvas *c, ui_paint *p)
{
    const px_image *im = &c->doc->im;
    int z = c->doc->zoom, wx, wy, ww, wh;
    ui_widget_rect(w, &wx, &wy, &ww, &wh);
    ui_draw_rect(w, p->x, p->y, p->w, p->h, ui_color(UI_COLOR_FACE), true);
    int cx0 = c->ox + p->x / z, cx1 = c->ox + (p->x + p->w + z - 1) / z;   // cells [cx0, cx1)
    int cy0 = c->oy + p->y / z, cy1 = c->oy + (p->y + p->h + z - 1) / z;
    if (cx0 < 0) cx0 = 0;
    if (cy0 < 0) cy0 = 0;
    if (cx1 > im->w) cx1 = im->w;
    if (cy1 > im->h) cy1 = im->h;
    row_ctx r = { w, c, 0, cx0 };
    for (int y = cy0; y < cy1; y++) {
        r.y = y;
        px_row_runs(im->pix + (size_t)y * im->w + cx0, cx1 - cx0, im->transparent, on_run, &r);
    }
    if (c->doc->grid && z >= 4 && cx1 > cx0 && cy1 > cy0) {
        int line = ui_color(UI_COLOR_BEVEL_DARK);
        int x0 = (cx0 - c->ox) * z, x1 = (cx1 - c->ox) * z;
        int y0 = (cy0 - c->oy) * z, y1 = (cy1 - c->oy) * z;
        for (int x = cx0; x <= cx1; x++)
            ui_draw_line(w, (x - c->ox) * z, y0, (x - c->ox) * z, y1 - 1, line);
        for (int y = cy0; y <= cy1; y++)
            ui_draw_line(w, x0, (y - c->oy) * z, x1 - 1, (y - c->oy) * z, line);
    }
}

static void invalidate_cells(ui_widget *w, const canvas *c, px_rect r)
{
    if (r.w == 0)
        return;
    int z = c->doc->zoom;
    ui_widget_invalidate_rect(w, (r.x - c->ox) * z, (r.y - c->oy) * z, r.w * z + 1, r.h * z + 1);
}

// ---- Strokes --------------------------------------------------------------------

static int floor_div(int a, int b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

static void to_cell(const canvas *c, const ui_mouse *m, int *x, int *y)
{
    *x = c->ox + floor_div(m->x, c->doc->zoom);
    *y = c->oy + floor_div(m->y, c->doc->zoom);
}

static void report_pointer(const canvas *c, int x, int y)
{
    bool in = x >= 0 && y >= 0 && x < c->doc->im.w && y < c->doc->im.h;
    if (c->hooks.pointer != NULL)
        c->hooks.pointer(c->user, in ? x : -1, in ? y : -1);
}

// Put the base's pixels back inside r.
static void restore(px_image *im, const px_image *base, px_rect r)
{
    for (int y = r.y; y < r.y + r.h; y++)
        memcpy(im->pix + (size_t)y * im->w + r.x, base->pix + (size_t)y * im->w + r.x, r.w);
}

static void end_stroke(ui_widget *w, canvas *c, bool record)
{
    if (!c->active)
        return;
    c->active = false;
    if (record && c->bounds.w > 0) {
        if (px_undo_pixels(c->doc->undo, &c->base, c->bounds) != 0)
            fprintf(stderr, "pixed: can't record the undo step: out of memory\n");
        if (c->hooks.edited != NULL)
            c->hooks.edited(c->user);
    }
    px_image_free(&c->base);
    (void)w;
}

static void draw_shape(ui_widget *w, canvas *c, int x, int y, int color)
{
    px_image *im = &c->doc->im;
    px_rect old = c->shape, now;
    if (old.w > 0)
        restore(im, &c->base, old);
    switch (c->doc->tool) {
    case PX_LINE:
        now = px_line(im, c->sx, c->sy, x, y, color);
        break;
    default:
        now = px_rectangle(im, c->sx, c->sy, x, y, color, c->doc->tool == PX_FILLED);
        break;
    }
    c->shape = now;
    c->bounds = rect_union(c->bounds, now);
    invalidate_cells(w, c, rect_union(old, now));
}

static void mouse_down(ui_widget *w, canvas *c, const ui_mouse *m)
{
    if (c->active || (m->button != UI_BUTTON_LEFT && m->button != UI_BUTTON_RIGHT))
        return;
    px_doc *d = c->doc;
    int x, y;
    to_cell(c, m, &x, &y);
    int color = m->button == UI_BUTTON_LEFT ? d->primary : d->secondary;
    if (d->tool == PX_PICK) {
        int got = px_get(&d->im, x, y);
        if (got >= 0 && c->hooks.picked != NULL)
            c->hooks.picked(c->user, m->button, got);
        return;
    }
    if (x < 0 || y < 0 || x >= d->im.w || y >= d->im.h) {
        if (d->tool == PX_PENCIL || d->tool == PX_FILL)
            return;                         // nothing to start from
    }
    if (px_image_init(&c->base, d->im.w, d->im.h, 0) != 0) {
        fprintf(stderr, "pixed: can't start a stroke: out of memory\n");
        return;
    }
    memcpy(c->base.pix, d->im.pix, (size_t)d->im.w * d->im.h);
    c->active = true;
    c->button = m->button;
    c->sx = c->lx = x;
    c->sy = c->ly = y;
    c->shape = c->bounds = (px_rect){ 0, 0, 0, 0 };
    if (d->tool == PX_FILL) {
        c->bounds = px_fill(&d->im, x, y, color);
        invalidate_cells(w, c, c->bounds);
        end_stroke(w, c, true);
        return;
    }
    if (d->tool == PX_PENCIL) {
        c->bounds = px_line(&d->im, x, y, x, y, color);
        invalidate_cells(w, c, c->bounds);
    } else {
        draw_shape(w, c, x, y, color);
    }
}

static void mouse_move(ui_widget *w, canvas *c, const ui_mouse *m)
{
    int x, y;
    to_cell(c, m, &x, &y);
    report_pointer(c, x, y);
    if (!c->active || (x == c->lx && y == c->ly))
        return;
    int color = c->button == UI_BUTTON_LEFT ? c->doc->primary : c->doc->secondary;
    if (c->doc->tool == PX_PENCIL) {
        px_rect r = px_line(&c->doc->im, c->lx, c->ly, x, y, color);
        c->bounds = rect_union(c->bounds, r);
        invalidate_cells(w, c, r);
    } else {
        draw_shape(w, c, x, y, color);
    }
    c->lx = x;
    c->ly = y;
}

// ---- The widget -----------------------------------------------------------------

static int canvas_proc(ui_widget *w, int msg, void *arg)
{
    canvas *c = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_PAINT:
        paint(w, c, arg);
        return 1;
    case UI_MSG_MOUSE_DOWN:
        mouse_down(w, c, arg);
        return 1;
    case UI_MSG_MOUSE_MOVE:
        mouse_move(w, c, arg);
        return 1;
    case UI_MSG_MOUSE_UP: {
        const ui_mouse *m = arg;
        if (c->active && m->button == c->button)
            end_stroke(w, c, true);
        return 1; }
    case UI_MSG_LEAVE:
        if (!c->active && c->hooks.pointer != NULL)
            c->hooks.pointer(c->user, -1, -1);
        return 1;
    case UI_MSG_WHEEL: {
        const ui_mouse *m = arg;
        if (c->hooks.scrolled != NULL) {
            int step = -m->wheel * 3;
            if (m->mods & UI_MOD_SHIFT)
                c->hooks.scrolled(c->user, step, 0);
            else
                c->hooks.scrolled(c->user, 0, step);
        }
        return 1; }
    case UI_MSG_DESTROY:
        if (c->active)
            px_image_free(&c->base);
        break;
    }
    return ui_default_proc(w, msg, arg);
}

ui_widget *px_canvas_new(ui_widget *parent, int x, int y, int w, int h, px_doc *doc,
                         const px_canvas_hooks *hooks, void *user)
{
    ui_widget *cw = ui_widget_new(parent, canvas_proc, x, y, w, h, sizeof(canvas));
    if (cw == NULL)
        return NULL;
    canvas *c = ui_widget_data(cw);
    c->doc = doc;
    c->hooks = *hooks;
    c->user = user;
    return cw;
}

void px_canvas_set_origin(ui_widget *w, int ox, int oy)
{
    canvas *c = ui_widget_data(w);
    if (c->ox == ox && c->oy == oy)
        return;
    c->ox = ox;
    c->oy = oy;
    ui_widget_invalidate(w);
}

void px_canvas_view_cells(ui_widget *w, int *cols, int *rows)
{
    canvas *c = ui_widget_data(w);
    int x, y, ww, wh;
    ui_widget_rect(w, &x, &y, &ww, &wh);
    *cols = ww / c->doc->zoom > 0 ? ww / c->doc->zoom : 1;
    *rows = wh / c->doc->zoom > 0 ? wh / c->doc->zoom : 1;
}

void px_canvas_refresh(ui_widget *w)
{
    ui_widget_invalidate(w);
}

void px_canvas_refresh_rect(ui_widget *w, px_rect r)
{
    invalidate_cells(w, ui_widget_data(w), r);
}

bool px_canvas_busy(ui_widget *w)
{
    return ((canvas *)ui_widget_data(w))->active;
}
