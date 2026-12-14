// Split (task 9.5b): two panes (plain container widgets) with a 4-px bar between
// them that the user drags. The library has absolute positions only, so after
// every change of the panes' sizes the widget emits UI_SPLIT_LAYOUT and the
// program lays out their children. The user's drag ends with UI_CHANGED; the
// program's calls are silent (except UI_SPLIT_LAYOUT).
#include "ui_internal.h"

#include <errno.h>
#include <string.h>

typedef struct {
    ui_split_dir dir;
    int fixed;            // the pane that keeps its size on a resize
    int size;             // what the fixed pane was asked to be (clamped when laid out)
    int min[2];
    bool shown[2];
    ui_widget *pane[2];
    ui_split_geom last;   // the layout the panes have now
    bool drag;
    int grab;             // a drag: where along the bar the press was
    int start;            // a drag: the size at the press
} split;

static int split_proc(ui_widget *w, int msg, void *arg);

// ---- The pure layout -----------------------------------------------------------

ui_split_geom ui__split_layout(int total, int fixed, int size, const int min[2],
                               const bool shown[2])
{
    ui_split_geom g = { .bar = -1 };
    if (total < 0)
        total = 0;
    if (!shown[0] || !shown[1]) {
        int only = shown[0] ? 0 : 1;
        g.len[only] = total;
        g.pos[1 - only] = only == 0 ? total : 0;
        g.size = size;
        return g;
    }
    int avail = total - UI_SPLIT_BAR;
    if (avail < 0)
        avail = 0;
    int hi = avail - min[1 - fixed];
    if (hi < 0)
        hi = 0;
    int sz = size < min[fixed] ? min[fixed] : size;
    if (sz > hi)
        sz = hi;
    g.size = sz;
    g.len[fixed] = sz;
    g.len[1 - fixed] = avail - sz;
    g.pos[0] = 0;
    g.bar = g.len[0];
    g.pos[1] = g.len[0] + UI_SPLIT_BAR;
    return g;
}

// ---- Layout of the real panes ---------------------------------------------------

static bool vertical_bar(const split *s)
{
    return s->dir == UI_SPLIT_LEFT_RIGHT;
}

static ui_split_geom compute(ui_widget *w, const split *s)
{
    return ui__split_layout(vertical_bar(s) ? w->w : w->h, s->fixed, s->size, s->min, s->shown);
}

// Move the panes to the layout; tell the program when something changed.
static void apply(ui_widget *w, split *s, bool force)
{
    ui_split_geom g = compute(w, s);
    bool changed = force || memcmp(&g, &s->last, sizeof g) != 0;
    s->last = g;
    for (int i = 0; i < 2; i++) {
        if (!s->shown[i])
            continue;
        if (vertical_bar(s))
            ui_widget_move(s->pane[i], g.pos[i], 0, g.len[i], w->h);
        else
            ui_widget_move(s->pane[i], 0, g.pos[i], w->w, g.len[i]);
    }
    ui_widget_invalidate(w);
    if (changed)
        ui_emit(w, UI_SPLIT_LAYOUT, NULL);
}

// ---- Painting and mouse -----------------------------------------------------------

static int pane_proc(ui_widget *w, int msg, void *arg)
{
    if (msg == UI_MSG_PAINT) {
        ui_draw_rect(w, 0, 0, w->w, w->h, ui_color(UI_COLOR_FACE), true);
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

static void paint(ui_widget *w, const split *s)
{
    if (s->last.bar < 0)
        return;
    int edge = ui_color(UI_COLOR_EDGE);
    ui_draw_rect(w, vertical_bar(s) ? s->last.bar : 0, vertical_bar(s) ? 0 : s->last.bar,
                 vertical_bar(s) ? UI_SPLIT_BAR : w->w, vertical_bar(s) ? w->h : UI_SPLIT_BAR,
                 ui_color(UI_COLOR_FACE), true);
    int b = s->last.bar, e = b + UI_SPLIT_BAR - 1;
    if (vertical_bar(s)) {
        ui_draw_line(w, b, 0, b, w->h - 1, edge);
        ui_draw_line(w, e, 0, e, w->h - 1, edge);
    } else {
        ui_draw_line(w, 0, b, w->w - 1, b, edge);
        ui_draw_line(w, 0, e, w->w - 1, e, edge);
    }
}

static int along(const split *s, const ui_mouse *m)
{
    return vertical_bar(s) ? m->x : m->y;
}

static void drag_to(ui_widget *w, split *s, const ui_mouse *m)
{
    int total = vertical_bar(s) ? w->w : w->h;
    int bar = along(s, m) - s->grab;   // where the bar's start wants to be
    int size = s->fixed == 0 ? bar : total - UI_SPLIT_BAR - bar;
    ui_split_geom now = compute(w, s);
    ui_split_geom want = ui__split_layout(total, s->fixed, size, s->min, s->shown);
    s->size = want.size;
    if (want.size != now.size)
        apply(w, s, false);
}

static int mouse_down(split *s, const ui_mouse *m)
{
    if (m->button != UI_BUTTON_LEFT || s->last.bar < 0)
        return 0;
    int a = along(s, m);
    if (a < s->last.bar || a >= s->last.bar + UI_SPLIT_BAR)
        return 0;
    s->drag = true;
    s->grab = a - s->last.bar;
    s->start = s->last.size;
    s->size = s->last.size;
    return 1;
}

static int mouse_up(ui_widget *w, split *s, const ui_mouse *m)
{
    if (m->button != UI_BUTTON_LEFT || !s->drag)
        return 0;
    s->drag = false;
    if (s->last.size != s->start)
        ui_emit(w, UI_CHANGED, NULL);
    return 1;
}

static int split_proc(ui_widget *w, int msg, void *arg)
{
    split *s = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_PAINT:
        paint(w, s);
        return 1;
    case UI_MSG_MOUSE_DOWN:
        return mouse_down(s, arg);
    case UI_MSG_MOUSE_MOVE:
        if (s->drag)
            drag_to(w, s, arg);
        return 1;
    case UI_MSG_MOUSE_UP:
        return mouse_up(w, s, arg);
    case UI_MSG_RESIZE:
        apply(w, s, true);
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

// ---- The program's calls ------------------------------------------------------------

ui_widget *ui_split_new(ui_widget *parent, int x, int y, int w, int h, ui_split_dir dir)
{
    if (w <= 0 || h <= 0 || (dir != UI_SPLIT_LEFT_RIGHT && dir != UI_SPLIT_TOP_BOTTOM)) {
        ui__fail("ui_split_new", EINVAL, "size %dx%d, direction %d", w, h, (int)dir);
        return NULL;
    }
    ui_widget *n = ui_widget_new(parent, split_proc, x, y, w, h, sizeof(split));
    if (n == NULL)
        return NULL;
    split *s = ui_widget_data(n);
    *s = (split){ .dir = dir, .min = { 16, 16 }, .shown = { true, true },
                  .size = ((dir == UI_SPLIT_LEFT_RIGHT ? w : h) - UI_SPLIT_BAR) / 2 };
    for (int i = 0; i < 2; i++) {
        s->pane[i] = ui_widget_new(n, pane_proc, 0, 0, 1, 1, 0);
        if (s->pane[i] == NULL) {
            ui_widget_destroy(n);
            return NULL;
        }
    }
    apply(n, s, false);
    return n;
}

static split *split_of(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return NULL;
    if (w->proc != split_proc) {
        ui__fail(fn, EINVAL, "not a split");
        return NULL;
    }
    return ui_widget_data(w);
}

ui_widget *ui_split_pane(ui_widget *w, int pane)
{
    split *s = split_of(w, "ui_split_pane");
    if (s == NULL)
        return NULL;
    if (pane != 0 && pane != 1) {
        ui__fail("ui_split_pane", EINVAL, "pane %d: 0 or 1", pane);
        return NULL;
    }
    return s->pane[pane];
}

int ui_split_set_fixed(ui_widget *w, int pane)
{
    split *s = split_of(w, "ui_split_set_fixed");
    if (s == NULL)
        return -1;
    if (pane != 0 && pane != 1)
        return ui__fail("ui_split_set_fixed", EINVAL, "pane %d: 0 or 1", pane);
    if (pane != s->fixed) {
        // The new fixed pane keeps the size it has now, so nothing jumps.
        s->size = s->shown[0] && s->shown[1] ? s->last.len[pane] : s->size;
        s->fixed = pane;
        apply(w, s, false);
    }
    return 0;
}

int ui_split_set_size(ui_widget *w, int px)
{
    split *s = split_of(w, "ui_split_set_size");
    if (s == NULL)
        return -1;
    s->size = px;
    s->size = compute(w, s).size;
    apply(w, s, false);
    return 0;
}

int ui_split_size(ui_widget *w)
{
    split *s = split_of(w, "ui_split_size");
    return s != NULL ? compute(w, s).size : -1;
}

int ui_split_set_min(ui_widget *w, int min0, int min1)
{
    split *s = split_of(w, "ui_split_set_min");
    if (s == NULL)
        return -1;
    if (min0 < 0 || min1 < 0)
        return ui__fail("ui_split_set_min", EINVAL, "minimums %d and %d", min0, min1);
    s->min[0] = min0;
    s->min[1] = min1;
    apply(w, s, false);
    return 0;
}

int ui_split_show(ui_widget *w, int pane, bool on)
{
    split *s = split_of(w, "ui_split_show");
    if (s == NULL)
        return -1;
    if (pane != 0 && pane != 1)
        return ui__fail("ui_split_show", EINVAL, "pane %d: 0 or 1", pane);
    if (!on && !s->shown[1 - pane])
        return ui__fail("ui_split_show", EINVAL, "both panes would be hidden");
    s->shown[pane] = on;
    ui_widget_show(s->pane[pane], on);
    apply(w, s, false);
    return 0;
}
