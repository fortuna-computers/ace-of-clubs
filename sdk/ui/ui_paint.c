// Painting (ui_internal.h): dirty areas, the flush and the ui_draw_* helpers.
//
// Each widget keeps one dirty rectangle (window coordinates, the bounding
// rectangle of what was invalidated). The flush walks a window's tree in
// painter's order (parents first, later siblings on top); a widget paints
// its own dirty area plus whatever was painted before it that overlaps it
// (a parent or a sibling below drew over it), each time behind a card clip
// set to that area cut by its parents. A window's drawing goes out as one
// draw batch; the WM's set target in front of it clears the clip.
#include "ui_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

// ---- Dirty areas ---------------------------------------------------------------

void ui__dirty_add(ui_widget *w, ui_rect r)
{
    w->dirty = ui__bounds(w->dirty, r);
}

typedef struct {
    ui_rect r;
} area_ctx;

static void touch(ui_widget *w, void *ctx)
{
    ui_rect r = ui__intersect(((area_ctx *)ctx)->r, ui__abs_rect(w));
    if (!ui__empty(r))
        ui__dirty_add(w, r);
}

void ui__invalidate_area(ui_widget *root, ui_rect r)
{
    area_ctx c = { r };
    ui__visit(root, touch, &c);
}

void ui__scroll_area(ui_widget *w, ui_rect r, int dx, int dy, int fill)
{
    if (dx == 0 && dy == 0)
        return;
    ui_widget *root = ui__root(w);
    ui_win *win = root->win;
    ui_rect a = ui__abs_rect(w);
    ui_rect full = { a.x + r.x, a.y + r.y, r.w, r.h };
    ui_rect R = ui__intersect(full, ui__clip_rect(w));
    bool same = win->scroll.pending && memcmp(&win->scroll.r, &full, sizeof full) == 0;
    if (win->scroll.pending && !same) {   // one rectangle per window: the older one just repaints
        ui__invalidate_area(root, win->scroll.r);
        win->scroll.pending = false;
    }
    int sdx = (same ? win->scroll.dx : 0) + dx, sdy = (same ? win->scroll.dy : 0) + dy;
    if (memcmp(&R, &full, sizeof R) != 0 || !ui_widget_visible(w) || abs(sdx) >= full.w
        || abs(sdy) >= full.h) {
        win->scroll.pending = false;
        ui__invalidate_area(root, full);
        return;
    }
    // The dirty part inside moves with the contents; the strip scrolled in is new.
    ui_rect d = w->dirty, in = ui__intersect(d, full);
    if (!ui__empty(in)) {
        ui_rect moved = ui__intersect((ui_rect){ in.x - dx, in.y - dy, in.w, in.h }, full);
        bool inside = memcmp(&in, &d, sizeof in) == 0;
        w->dirty = inside ? moved : ui__bounds(d, moved);
    }
    if (dy != 0)
        ui__dirty_add(w, (ui_rect){ full.x, dy > 0 ? full.y + full.h - dy : full.y, full.w,
                                    abs(dy) });
    if (dx != 0)
        ui__dirty_add(w, (ui_rect){ dx > 0 ? full.x + full.w - dx : full.x, full.y, abs(dx),
                                    full.h });
    win->scroll.pending = sdx != 0 || sdy != 0;   // opposite scrolls cancel: nothing to move
    win->scroll.r = full;
    win->scroll.dx = sdx;
    win->scroll.dy = sdy;
    win->scroll.fill = fill;
}

void ui__invalidate_behind(ui_widget *w)
{
    if (ui_widget_visible(w))
        ui__invalidate_area(ui__root(w), ui__clip_rect(w));
}

static void whole(ui_widget *w, void *ctx)
{
    (void)ctx;
    ui__dirty_add(w, ui__abs_rect(w));
}

void ui__invalidate_all(ui_widget *root)
{
    ui__visit(root, whole, NULL);
}

void ui_widget_invalidate(ui_widget *w)
{
    if (ui__alive(w, "ui_widget_invalidate"))
        ui__dirty_add(w, ui__abs_rect(w));
}

void ui_widget_invalidate_rect(ui_widget *w, int x, int y, int width, int height)
{
    if (!ui__alive(w, "ui_widget_invalidate_rect"))
        return;
    ui_rect a = ui__abs_rect(w);
    ui_rect r = ui__intersect(a, (ui_rect){ a.x + x, a.y + y, width, height });
    if (!ui__empty(r))
        ui__dirty_add(w, r);
}

// ---- The batch --------------------------------------------------------------------

static struct {
    uint8_t *b;
    size_t n, cap;
    int win;            // the window it is for
    ui_rect clip;       // the clip set last in it
    bool failed;        // a send failed: drop the rest of this flush
    ui_rect own;        // the clip the painting widget started with
} batch;

static void batch_send(void)
{
    if (batch.n > 0 && !batch.failed && uib_draw(batch.win, batch.b, batch.n) < 0) {
        ui__fail("ui_dispatch", errno, "drawing in window %d: %s", batch.win, strerror(errno));
        batch.failed = true;
    }
    batch.n = 0;
}

static bool put_clip(void);

// Room for need more bytes; a batch about to pass the WM's limit is sent
// first and the next one starts with the clip again.
static bool reserve(size_t need)
{
    if (batch.n + need > WM_BATCH_MAX) {
        batch_send();
        if (need + 9 > WM_BATCH_MAX || !put_clip())
            return false;
    }
    if (batch.n + need <= batch.cap)
        return true;
    size_t cap = batch.cap ? batch.cap : 1024;
    while (cap < batch.n + need)
        cap *= 2;
    uint8_t *b = realloc(batch.b, cap);
    if (b == NULL)
        return false;
    batch.b = b;
    batch.cap = cap;
    return true;
}

// A command written by fc_*: its length k, or -1 when it didn't fit.
static int added(int k)
{
    if (k < 0)
        return -1;
    batch.n += (size_t)k;
    return 0;
}

static bool put_clip(void)
{
    if (!reserve(9))
        return false;
    ui_rect c = batch.clip;
    return added(fc_set_clip(batch.b + batch.n, batch.cap - batch.n, (int16_t)c.x, (int16_t)c.y,
                             (uint16_t)c.w, (uint16_t)c.h)) == 0;
}

void ui__paint_free(void)
{
    free(batch.b);
    batch = (typeof(batch)){ 0 };
}

// ---- The flush ----------------------------------------------------------------------

typedef struct {
    ui_rect *r;
    int n, cap;
} painted_list;

static void painted_add(painted_list *p, ui_rect r)
{
    if (p->n == p->cap) {
        int cap = p->cap ? p->cap * 2 : 16;
        ui_rect *n = realloc(p->r, (size_t)cap * sizeof *n);
        if (n == NULL)
            return;   // out of memory: only overlaps go unrepainted
        p->r = n;
        p->cap = cap;
    }
    p->r[p->n++] = r;
}

// Paint w's tree inside clip (window coordinates).
static void paint_tree(ui_widget *w, ui_rect clip, painted_list *painted)
{
    if (w->hidden || w->dying)
        return;
    ui_rect abs = ui__abs_rect(w);
    ui_rect c = ui__intersect(abs, clip);
    if (ui__empty(c))
        return;   // its children are clipped to it
    ui_rect d = ui__intersect(w->dirty, c);
    for (int i = 0; i < painted->n; i++)
        d = ui__bounds(d, ui__intersect(painted->r[i], c));
    if (!ui__empty(d)) {
        batch.clip = batch.own = d;
        if (put_clip()) {
            ui_paint p = { d.x - abs.x, d.y - abs.y, d.w, d.h };
            ui_g.painting = w;
            ui_g.paint_x = abs.x;
            ui_g.paint_y = abs.y;
            ui__send(w, UI_MSG_PAINT, &p);
            ui_g.painting = NULL;
        }
        painted_add(painted, d);
    }
    for (ui_widget *ch = w->first; ch != NULL; ch = ch->next)
        paint_tree(ch, c, painted);
}

static void clean(ui_widget *w, void *ctx)
{
    (void)ctx;
    w->dirty = (ui_rect){ 0, 0, 0, 0 };
}

static void any_dirty(ui_widget *w, void *ctx)
{
    if (!ui__empty(w->dirty) && !w->dying)
        *(bool *)ctx = true;
}

void ui__flush(void)
{
    for (ui_widget *r = ui_g.windows; r != NULL; r = r->win->next) {
        if (r->dying)
            continue;
        ui__focus_fix(r);
        bool dirty = false;
        ui__visit(r, any_dirty, &dirty);
        if (!dirty)
            continue;
        batch.win = r->win->id;
        batch.n = 0;
        batch.failed = false;
        if (r->win->scroll.pending) {
            r->win->scroll.pending = false;
            batch.clip = r->win->scroll.r;
            if (put_clip() && reserve(6))
                added(fc_scroll(batch.b + batch.n, batch.cap - batch.n,
                                (int16_t)r->win->scroll.dx, (int16_t)r->win->scroll.dy,
                                (uint8_t)r->win->scroll.fill));
        }
        painted_list painted = { 0 };
        paint_tree(r, ui__abs_rect(r), &painted);
        free(painted.r);
        ui__visit(r, clean, NULL);
        batch_send();
    }
}

// ---- Drawing helpers --------------------------------------------------------------------

// w may draw now (it is in its PAINT): false after logging.
static bool drawing(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return false;
    if (ui_g.painting != w) {
        ui__fail(fn, EINVAL, "drawing outside the widget's UI_MSG_PAINT");
        return false;
    }
    return true;
}

static bool color_ok(int c, const char *fn)
{
    if (c >= 0 && c <= 15)
        return true;
    ui__fail(fn, EINVAL, "color %d: not 0-15", c);
    return false;
}

static int16_t px(int x)
{
    x += ui_g.paint_x;
    return (int16_t)(x < -32768 ? -32768 : x > 32767 ? 32767 : x);
}

static int16_t py(int y)
{
    y += ui_g.paint_y;
    return (int16_t)(y < -32768 ? -32768 : y > 32767 ? 32767 : y);
}

static int out_of_memory(const char *fn)
{
    return ui__fail(fn, ENOMEM, "no room for the draw batch");
}

int ui_draw_clip(ui_widget *w, int x, int y, int width, int height)
{
    if (!drawing(w, "ui_draw_clip"))
        return -1;
    ui_rect r = { 0, 0, 0, 0 };
    if (width > 0 && height > 0) {
        r = ui__intersect((ui_rect){ ui_g.paint_x + x, ui_g.paint_y + y, width, height },
                          batch.own);   // empty: all zero
    }
    batch.clip = r;
    if (!put_clip())
        return out_of_memory("ui_draw_clip");
    return 0;
}

int ui_draw_rect(ui_widget *w, int x, int y, int width, int height, int color, bool fill)
{
    if (!drawing(w, "ui_draw_rect") || !color_ok(color, "ui_draw_rect"))
        return -1;
    if (width <= 0 || height <= 0)
        return 0;
    if (!reserve(11))
        return out_of_memory("ui_draw_rect");
    return added(fc_rect(batch.b + batch.n, batch.cap - batch.n, px(x), py(y),
                         (uint16_t)(width > 65535 ? 65535 : width),
                         (uint16_t)(height > 65535 ? 65535 : height), (uint8_t)color, fill));
}

int ui_draw_line(ui_widget *w, int x1, int y1, int x2, int y2, int color)
{
    if (!drawing(w, "ui_draw_line") || !color_ok(color, "ui_draw_line"))
        return -1;
    if (!reserve(10))
        return out_of_memory("ui_draw_line");
    return added(fc_line(batch.b + batch.n, batch.cap - batch.n, px(x1), py(y1), px(x2), py(y2),
                         (uint8_t)color));
}

int ui_draw_circle(ui_widget *w, int cx, int cy, int r, int color, bool fill)
{
    if (!drawing(w, "ui_draw_circle") || !color_ok(color, "ui_draw_circle"))
        return -1;
    if (r < 0)
        return ui__fail("ui_draw_circle", EINVAL, "radius %d", r);
    if (!reserve(9))
        return out_of_memory("ui_draw_circle");
    return added(fc_circle(batch.b + batch.n, batch.cap - batch.n, px(cx), py(cy),
                           (uint16_t)(r > 65535 ? 65535 : r), (uint8_t)color, fill));
}

int ui__draw_polygon(ui_widget *w, const int (*pts)[2], int n, int color, bool fill)
{
    if (!drawing(w, "ui_draw_polygon") || !color_ok(color, "ui_draw_polygon"))
        return -1;
    if (n < 3 || n > 256)
        return ui__fail("ui_draw_polygon", EINVAL, "%d points", n);
    FcPoint p[257];
    for (int i = 0; i < n; i++)
        p[i] = (FcPoint){ px(pts[i][0]), py(pts[i][1]) };
    if (!fill)
        p[n++] = p[0];   // the card leaves an open polyline open
    if (!reserve(5 + 4 * (size_t)n))
        return out_of_memory("ui_draw_polygon");
    return added(fc_polyline(batch.b + batch.n, batch.cap - batch.n, p, (uint16_t)n,
                             (uint8_t)color, fill));
}

int ui_draw_text(ui_widget *w, int x, int y, const char *utf8, int fg, int bg)
{
    if (!drawing(w, "ui_draw_text") || !color_ok(fg, "ui_draw_text"))
        return -1;
    if (bg != -1 && !color_ok(bg, "ui_draw_text"))
        return -1;
    if (utf8 == NULL)
        return ui__fail("ui_draw_text", EINVAL, "no text (NULL)");
    size_t len = strlen(utf8);
    if (len > 65535)
        return ui__fail("ui_draw_text", EINVAL, "text of %zu bytes", len);
    if (!reserve(11 + len))
        return out_of_memory("ui_draw_text");
    return added(fc_text(batch.b + batch.n, batch.cap - batch.n, px(x), py(y), (uint16_t)w->font,
                         (uint8_t)fg, bg < 0 ? FC_TRANSPARENT : (uint8_t)bg, utf8,
                         (uint16_t)len));
}

int ui_draw_bevel(ui_widget *w, int x, int y, int width, int height, bool sunken)
{
    if (!drawing(w, "ui_draw_bevel"))
        return -1;
    if (width <= 0 || height <= 0)
        return 0;
    int light = ui_color(UI_COLOR_BEVEL_LIGHT), dark = ui_color(UI_COLOR_BEVEL_DARK);
    int tl = sunken ? dark : light, br = sunken ? light : dark;
    int x2 = x + width - 1, y2 = y + height - 1;
    if (ui_draw_line(w, x, y, x2, y, tl) < 0 || ui_draw_line(w, x, y, x, y2, tl) < 0
        || ui_draw_line(w, x, y2, x2, y2, br) < 0 || ui_draw_line(w, x2, y, x2, y2, br) < 0)
        return -1;
    return 0;
}

int ui_draw_focus(ui_widget *w, int x, int y, int width, int height)
{
    if (!drawing(w, "ui_draw_focus"))
        return -1;
    if (width <= 0 || height <= 0)
        return 0;
    // Every other pixel around the rectangle.
    size_t max = (size_t)width + (size_t)height + 4;
    if (max > 16000)
        return ui__fail("ui_draw_focus", EINVAL, "rectangle %dx%d too big", width, height);
    FcPoint *pts = malloc(max * sizeof *pts);
    if (pts == NULL)
        return out_of_memory("ui_draw_focus");
    size_t n = 0;
    int x2 = x + width - 1, y2 = y + height - 1;
    for (int i = x; i <= x2; i += 2) {
        pts[n++] = (FcPoint){ px(i), py(y) };
        if (y2 != y)
            pts[n++] = (FcPoint){ px(i), py(y2) };
    }
    for (int j = y + 2; j < y2; j += 2) {
        pts[n++] = (FcPoint){ px(x), py(j) };
        if (x2 != x)
            pts[n++] = (FcPoint){ px(x2), py(j) };
    }
    int r = -1;
    if (reserve(4 + 4 * n))
        r = added(fc_pixels(batch.b + batch.n, batch.cap - batch.n, pts, (uint16_t)n,
                            (uint8_t)ui_color(UI_COLOR_FOCUS)));
    free(pts);
    return r < 0 ? out_of_memory("ui_draw_focus") : 0;
}

// A dotted horizontal or vertical line (one pixel in two, on even widget
// coordinates, so neighbouring lines and rows line up). Private: the tree
// view's connecting lines.
int ui__draw_dots(ui_widget *w, int x1, int y1, int x2, int y2, int color)
{
    if (!drawing(w, "ui__draw_dots"))
        return -1;
    if (x1 != x2 && y1 != y2)
        return ui__fail("ui__draw_dots", EINVAL, "(%d,%d)-(%d,%d) is not horizontal or vertical",
                        x1, y1, x2, y2);
    if (!color_ok(color, "ui__draw_dots"))
        return -1;
    bool horiz = y1 == y2;
    int a = horiz ? x1 : y1, b = horiz ? x2 : y2;
    if (a > b) {
        int t = a;
        a = b;
        b = t;
    }
    a += a & 1;   // the first even coordinate
    if (a > b)
        return 0;
    size_t n = (size_t)(b - a) / 2 + 1;
    if (n > 8000)
        return ui__fail("ui__draw_dots", EINVAL, "line of %d pixels too long", b - a + 1);
    FcPoint *pts = malloc(n * sizeof *pts);
    if (pts == NULL)
        return out_of_memory("ui__draw_dots");
    size_t i = 0;
    for (int c = a; c <= b; c += 2)
        pts[i++] = horiz ? (FcPoint){ px(c), py(y1) } : (FcPoint){ px(x1), py(c) };
    int r = -1;
    if (reserve(4 + 4 * n))
        r = added(fc_pixels(batch.b + batch.n, batch.cap - batch.n, pts, (uint16_t)n,
                            (uint8_t)color));
    free(pts);
    return r < 0 ? out_of_memory("ui__draw_dots") : 0;
}

int ui_draw_image(ui_widget *w, int x, int y, int slot)
{
    if (!drawing(w, "ui_draw_image"))
        return -1;
    if (slot < 0 || slot > 65535)
        return ui__fail("ui_draw_image", EINVAL, "slot %d", slot);
    if (!reserve(7))
        return out_of_memory("ui_draw_image");
    return added(fc_image(batch.b + batch.n, batch.cap - batch.n, px(x), py(y), (uint16_t)slot));
}

// The built-in fonts' cells (as the card's: 7x14, 8x15, 8x16, 8x16, 6x9).
static const uint8_t cells[5][2] = { { 7, 14 }, { 8, 15 }, { 8, 16 }, { 8, 16 }, { 6, 9 } };

bool ui__font_cell(int slot, int *cell_w, int *cell_h)
{
    if (slot < 0 || slot > 4)
        return false;
    *cell_w = cells[slot][0];
    *cell_h = cells[slot][1];
    return true;
}

int ui_text_width(ui_widget *w, const char *utf8)
{
    if (!ui__valid(w, "ui_text_width"))
        return -1;
    if (utf8 == NULL)
        return ui__fail("ui_text_width", EINVAL, "no text (NULL)");
    int chars = 0;
    for (const char *p = utf8; *p != '\0'; p++)
        chars += ((unsigned char)*p & 0xC0) != 0x80;
    return chars * cells[w->font][0];
}

int ui_font_height(ui_widget *w)
{
    return ui__valid(w, "ui_font_height") ? cells[w->font][1] : -1;
}
