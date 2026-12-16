// Scrollbar (task 9.2.6): arrow buttons at both ends, a trough and a thumb,
// with Win32's model (min, max, page, value). Mouse only; held arrows and
// trough presses repeat on a timer. The user's changes emit UI_CHANGED, the
// program's calls (ui_scroll_set...) are silent.
#include "ui_internal.h"

#include <errno.h>

#define WHEEL_STEPS 3

enum { PART_NONE, PART_ARROW_BACK, PART_ARROW_FWD, PART_TROUGH_BACK, PART_TROUGH_FWD,
       PART_THUMB };

typedef struct {
    int min, max, page, value, step;
    bool vertical;
    int part;        // what the left button is holding (PART_*)
    bool on_part;    // an arrow: the pointer is on it
    int ptr;         // the pointer along the bar, from its start
    int grab;        // a thumb drag: where along the thumb it was grabbed
    int timer;       // the repeat timer's id; 0: none
    bool repeating;  // the timer is the 50 ms one, not the first delay
} scroll;

static int scroll_proc(ui_widget *w, int msg, void *arg);

// ---- Geometry ----------------------------------------------------------------

typedef struct {
    int len, thick;   // along the bar, across it
    int arrow;        // each arrow button's length along the bar
    int trough;       // the trough's length
    bool active;      // there is something to scroll, and the bar is enabled
    int thumb, pos;   // the thumb's length and start along the bar
} geom;

static geom geometry(ui_widget *w, const scroll *s)
{
    geom g = { .len = s->vertical ? w->h : w->w, .thick = s->vertical ? w->w : w->h };
    g.arrow = g.thick * 2 > g.len ? g.len / 2 : g.thick;
    g.trough = g.len - 2 * g.arrow;
    int range = s->max - s->min;
    g.active = ui_widget_enabled(w) && range > s->page;
    if (!g.active || g.trough <= 0) {
        g.thumb = 0;
        g.pos = g.arrow;
        return g;
    }
    long t = (long)g.trough * s->page / range;
    g.thumb = t < UI_THUMB_MIN ? UI_THUMB_MIN : (int)t;
    if (g.thumb > g.trough)
        g.thumb = g.trough;
    long free = g.trough - g.thumb;
    g.pos = g.arrow + (int)(free * (s->value - s->min) / (range - s->page));
    return g;
}

static int part_at(const geom *g, int a)
{
    if (!g->active)
        return PART_NONE;
    if (a < g->arrow)
        return PART_ARROW_BACK;
    if (a >= g->len - g->arrow)
        return PART_ARROW_FWD;
    if (g->thumb == 0)
        return PART_NONE;
    if (a < g->pos)
        return PART_TROUGH_BACK;
    return a >= g->pos + g->thumb ? PART_TROUGH_FWD : PART_THUMB;
}

static int along(const scroll *s, const ui_mouse *m)
{
    return s->vertical ? m->y : m->x;
}

// ---- Value -------------------------------------------------------------------

static int clamped(const scroll *s, int v)
{
    int top = s->max - s->page > s->min ? s->max - s->page : s->min;
    return v < s->min ? s->min : v > top ? top : v;
}

static void set_value_repaint(ui_widget *w, scroll *s, int v);

// The user moved the value: repaint and tell the program.
static void user_set(ui_widget *w, int v)
{
    scroll *s = ui_widget_data(w);
    v = clamped(s, v);
    if (v == s->value)
        return;
    set_value_repaint(w, s, v);
    ui_emit(w, UI_CHANGED, NULL);
}

// ---- Auto-repeat ---------------------------------------------------------------

static void stop(ui_widget *w)
{
    scroll *s = ui_widget_data(w);
    if (s->timer != 0)
        ui_timer_cancel(s->timer);
    s->timer = 0;
    s->repeating = false;
    if (s->part != PART_NONE && !w->dying)
        ui_widget_invalidate(w);
    s->part = PART_NONE;
    s->on_part = false;
}

static void arrow_look_changed(ui_widget *w, scroll *s, bool on)
{
    if (s->on_part != on)
        ui_widget_invalidate(w);
    s->on_part = on;
}

// One repeat or the first press: the step the held part asks for.
static void act(ui_widget *w)
{
    scroll *s = ui_widget_data(w);
    geom g = geometry(w, s);
    int page = s->page > 0 ? s->page : 1;
    switch (s->part) {
    case PART_ARROW_BACK:
        if (s->on_part)
            user_set(w, s->value - s->step);
        break;
    case PART_ARROW_FWD:
        if (s->on_part)
            user_set(w, s->value + s->step);
        break;
    case PART_TROUGH_BACK:
    case PART_TROUGH_FWD:
        // Until the thumb reaches the pointer.
        if (s->ptr < g.pos)
            user_set(w, s->value - page);
        else if (s->ptr >= g.pos + g.thumb)
            user_set(w, s->value + page);
        else if (s->timer != 0) {
            ui_timer_cancel(s->timer);
            s->timer = 0;
        }
        break;
    }
}

static void tick(int id, void *user)
{
    ui_widget *w = user;
    scroll *s = ui_widget_data(w);
    (void)id;
    if (!s->repeating)
        s->timer = 0;   // the one-shot is gone
    if (w->dying || !ui_widget_visible(w) || !ui_widget_enabled(w)
        || ui__root(w)->win->capture != w) {
        stop(w);
        return;
    }
    if (!s->repeating) {
        int t = ui_timer(UI_REPEAT_MS, true, tick, w);
        s->timer = t > 0 ? t : 0;
        s->repeating = true;
    }
    act(w);
}

static void start_repeat(ui_widget *w)
{
    scroll *s = ui_widget_data(w);
    int t = ui_timer(UI_REPEAT_DELAY_MS, false, tick, w);
    s->timer = t > 0 ? t : 0;
    s->repeating = false;
}

// ---- Painting --------------------------------------------------------------------

// A rectangle given along and across the bar, in widget coordinates.
static void put_rect(const scroll *s, int a, int alen, int c, int clen, int *x, int *y, int *w,
                     int *h)
{
    *x = s->vertical ? c : a;
    *y = s->vertical ? a : c;
    *w = s->vertical ? clen : alen;
    *h = s->vertical ? alen : clen;
}

// The value becomes v: repaint only the strip the thumb moves over (old and new
// place), not the whole bar (16.28c).
static void set_value_repaint(ui_widget *w, scroll *s, int v)
{
    geom g0 = geometry(w, s);
    s->value = v;
    geom g1 = geometry(w, s);
    if (g0.pos == g1.pos && g0.thumb == g1.thumb)
        return;
    int a0 = g0.pos < g1.pos ? g0.pos : g1.pos;
    int a1 = g0.pos + g0.thumb > g1.pos + g1.thumb ? g0.pos + g0.thumb : g1.pos + g1.thumb;
    int x, y, bw, bh;
    put_rect(s, a0, a1 - a0, 0, g1.thick, &x, &y, &bw, &bh);
    ui_widget_invalidate_rect(w, x, y, bw, bh);
}

// The triangle in an arrow button: dir 0 up, 1 down, 2 left, 3 right.
static void triangle(ui_widget *w, int x, int y, int bw, int bh, int dir, int color)
{
    int cx = x + bw / 2, cy = y + bh / 2;
    for (int k = 0; k < 4; k++) {
        switch (dir) {
        case 0: ui_draw_line(w, cx - k, cy - 2 + k, cx + k, cy - 2 + k, color); break;
        case 1: ui_draw_line(w, cx - k, cy + 2 - k, cx + k, cy + 2 - k, color); break;
        case 2: ui_draw_line(w, cx - 2 + k, cy - k, cx - 2 + k, cy + k, color); break;
        default: ui_draw_line(w, cx + 2 - k, cy - k, cx + 2 - k, cy + k, color); break;
        }
    }
}

void ui__draw_arrow(ui_widget *w, int x, int y, int bw, int bh, int dir, bool pressed,
                    bool active)
{
    ui_draw_rect(w, x, y, bw, bh, ui_color(UI_COLOR_FACE), true);
    ui_draw_bevel(w, x, y, bw, bh, pressed);
    int shift = pressed ? 1 : 0;
    triangle(w, x + shift, y + shift, bw, bh, dir,
             ui_color(active ? UI_COLOR_TEXT : UI_COLOR_TEXT_DISABLED));
}

static void paint_arrow(ui_widget *w, const scroll *s, const geom *g, bool fwd)
{
    int x, y, bw, bh;
    put_rect(s, fwd ? g->len - g->arrow : 0, g->arrow, 0, g->thick, &x, &y, &bw, &bh);
    int part = fwd ? PART_ARROW_FWD : PART_ARROW_BACK;
    bool pressed = g->active && s->part == part && s->on_part;
    int dir = s->vertical ? (fwd ? 1 : 0) : (fwd ? 3 : 2);
    ui__draw_arrow(w, x, y, bw, bh, dir, pressed, g->active);
}

static void paint(ui_widget *w, const scroll *s)
{
    geom g = geometry(w, s);
    int x, y, bw, bh;
    // The track on both sides of the thumb, then the thumb: it is never covered by a
    // fill and redrawn, so a dragged thumb does not flicker (16.28c).
    if (g.trough > 0) {
        int t0 = g.arrow, t1 = g.arrow + g.trough;
        int p0 = g.thumb > 0 ? g.pos : t1, p1 = g.thumb > 0 ? g.pos + g.thumb : t1;
        if (p0 > t0) {
            put_rect(s, t0, p0 - t0, 0, g.thick, &x, &y, &bw, &bh);
            ui_draw_rect(w, x, y, bw, bh, ui_color(UI_COLOR_BEVEL_LIGHT), true);
        }
        if (t1 > p1) {
            put_rect(s, p1, t1 - p1, 0, g.thick, &x, &y, &bw, &bh);
            ui_draw_rect(w, x, y, bw, bh, ui_color(UI_COLOR_BEVEL_LIGHT), true);
        }
    }
    if (g.thumb > 0) {
        put_rect(s, g.pos, g.thumb, 0, g.thick, &x, &y, &bw, &bh);
        ui_draw_rect(w, x, y, bw, bh, ui_color(UI_COLOR_FACE), true);
        ui_draw_bevel(w, x, y, bw, bh, false);
    }
    if (g.arrow > 0) {
        paint_arrow(w, s, &g, false);
        paint_arrow(w, s, &g, true);
    }
}

// ---- Mouse -------------------------------------------------------------------------

static void drag_to(ui_widget *w, scroll *s, int a)
{
    geom g = geometry(w, s);
    long free = g.trough - g.thumb;
    if (!g.active || free <= 0)
        return;
    long p = a - s->grab - g.arrow;
    p = p < 0 ? 0 : p > free ? free : p;
    long span = s->max - s->min - s->page;
    user_set(w, s->min + (int)((p * span + free / 2) / free));
}

static void focus_owner(ui_widget *w)
{
    // A scrollbar inside a list, say: the click goes to the list's keys.
    ui_widget *p = w->parent;
    if (p != NULL && p->parent != NULL && (p->flags & UI_FOCUSABLE) && ui_widget_enabled(p)
        && ui_widget_visible(p))
        ui_widget_focus(p);
}

static int mouse_down(ui_widget *w, scroll *s, const ui_mouse *m)
{
    if (m->button != UI_BUTTON_LEFT)
        return 0;
    focus_owner(w);
    geom g = geometry(w, s);
    s->ptr = along(s, m);
    stop(w);
    s->part = part_at(&g, s->ptr);
    if (s->part == PART_NONE)
        return 1;
    s->on_part = true;
    ui_widget_invalidate(w);
    if (s->part == PART_THUMB) {
        s->grab = s->ptr - g.pos;
        return 1;
    }
    act(w);
    if (!w->dying)
        start_repeat(w);
    return 1;
}

static int mouse_move(ui_widget *w, scroll *s, const ui_mouse *m)
{
    if (s->part == PART_NONE)
        return 1;
    s->ptr = along(s, m);
    geom g = geometry(w, s);
    if (s->part == PART_THUMB) {
        drag_to(w, s, s->ptr);
    } else if (s->part == PART_ARROW_BACK || s->part == PART_ARROW_FWD) {
        arrow_look_changed(w, s, part_at(&g, s->ptr) == s->part);
    }
    return 1;
}

// ---- The proc ------------------------------------------------------------------------

static int scroll_proc(ui_widget *w, int msg, void *arg)
{
    scroll *s = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_PAINT:
        paint(w, s);
        return 1;
    case UI_MSG_MOUSE_DOWN:
        return mouse_down(w, s, arg);
    case UI_MSG_MOUSE_MOVE:
        return mouse_move(w, s, arg);
    case UI_MSG_MOUSE_UP:
        if (((ui_mouse *)arg)->button != UI_BUTTON_LEFT)
            return 0;
        stop(w);
        return 1;
    case UI_MSG_WHEEL:
        if (geometry(w, s).active)
            user_set(w, s->value - ((ui_mouse *)arg)->wheel * WHEEL_STEPS * s->step);
        return 1;
    case UI_MSG_ENABLE:
        if (!*(bool *)arg)
            stop(w);
        return 1;
    case UI_MSG_DESTROY:
        stop(w);
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

// ---- The program's calls ------------------------------------------------------------

ui_widget *ui_scroll_new(ui_widget *parent, int x, int y, int w, int h, bool vertical)
{
    int *thick = vertical ? &w : &h, *len = vertical ? &h : &w;
    if (*thick == 0)
        *thick = UI_SCROLL_SIZE;
    if (*len <= 0) {
        ui__fail("ui_scroll_new", EINVAL, "a %s scrollbar needs a length, got %d",
                 vertical ? "vertical" : "horizontal", *len);
        return NULL;
    }
    ui_widget *n = ui_widget_new(parent, scroll_proc, x, y, w, h, sizeof(scroll));
    if (n == NULL)
        return NULL;
    scroll *s = ui_widget_data(n);
    *s = (scroll){ .min = 0, .max = 100, .page = 10, .step = 1, .vertical = vertical };
    return n;
}

static scroll *scroll_of(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return NULL;
    if (w->proc != scroll_proc) {
        ui__fail(fn, EINVAL, "not a scrollbar");
        return NULL;
    }
    return ui_widget_data(w);
}

int ui_scroll_set(ui_widget *w, int min, int max, int page, int value)
{
    scroll *s = scroll_of(w, "ui_scroll_set");
    if (s == NULL)
        return -1;
    if (max < min || page < 0)
        return ui__fail("ui_scroll_set", EINVAL, "min %d, max %d, page %d", min, max, page);
    s->min = min;
    s->max = max;
    s->page = page;
    s->value = clamped(s, value);
    ui_widget_invalidate(w);
    return 0;
}

int ui_scroll_set_value(ui_widget *w, int value)
{
    scroll *s = scroll_of(w, "ui_scroll_set_value");
    if (s == NULL)
        return -1;
    int v = clamped(s, value);
    if (v != s->value)
        set_value_repaint(w, s, v);
    return 0;
}

int ui_scroll_value(ui_widget *w)
{
    scroll *s = scroll_of(w, "ui_scroll_value");
    return s != NULL ? s->value : 0;
}

int ui_scroll_set_step(ui_widget *w, int step)
{
    scroll *s = scroll_of(w, "ui_scroll_set_step");
    if (s == NULL)
        return -1;
    if (step < 1)
        return ui__fail("ui_scroll_set_step", EINVAL, "step %d", step);
    s->step = step;
    return 0;
}

// ---- Row scrolling: what the list box and the tree view share (16.26d) ----------------

int ui__vscroll_reveal(int top, int vis, int i)
{
    if (i < 0)
        return top;
    if (i < top)
        return i;
    return i >= top + vis ? i - vis + 1 : top;
}

bool ui__vscroll_set_top(int *top, ui_widget *bar, int t, int max)
{
    t = t < 0 ? 0 : t > max ? max : t;
    if (t == *top)
        return false;
    *top = t;
    if (bar != NULL)
        ui_scroll_set_value(bar, t);
    return true;
}

bool ui__vscroll_layout(ui_widget *w, ui_widget *bar, bool *bar_shown, int border, int head, int n,
                        int vis, int *top)
{
    int max = n - vis > 0 ? n - vis : 0;
    bool clamped = *top > max;
    if (clamped)
        *top = max;
    bool show = n > vis && w->h > 2 * border && w->w > 2 * border + UI_SCROLL_SIZE;
    int bx = w->w - border - UI_SCROLL_SIZE, bh = w->h - 2 * border - head;
    int cx, cy, cw, ch;
    ui_widget_rect(bar, &cx, &cy, &cw, &ch);
    if (show && (cx != bx || cy != border + head || cw != UI_SCROLL_SIZE || ch != bh))
        ui_widget_move(bar, bx, border + head, UI_SCROLL_SIZE, bh);
    if (show != *bar_shown) {
        *bar_shown = show;
        ui_widget_show(bar, show);
        ui_widget_invalidate_rect(w, border, border + head, w->w - 2 * border,
                                  w->h - 2 * border - head);
    }
    ui_scroll_set(bar, 0, n, vis, *top);
    return clamped;
}
