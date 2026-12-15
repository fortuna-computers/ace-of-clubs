// List box (task 9.2.7): rows from ui_items.c, a ui_scroll child for the
// rows that don't fit, single and extended-multi selection, a current row
// (the keyboard cursor) and an anchor for range selection.
#include "ui_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define HID_ENTER 0x28
#define HID_SPACE 0x2C
#define HID_HOME 0x4A
#define HID_PGUP 0x4B
#define HID_END 0x4D
#define HID_PGDN 0x4E
#define HID_DOWN 0x51
#define HID_UP 0x52
#define HID_KP_ENTER 0x58

#define BORDER 2          // the sunken bevel and a pixel inside it
#define PAD 2             // between the border and the text
#define WHEEL_ROWS 3
#define FIT_CELLS 20
#define FIT_ROWS 8

typedef struct {
    ui_items own;         // the rows, unless the list shows a drop-down's
    ui_items *it;         // the rows it shows
    bool popup;           // a drop-down's list (ui__list_new_popup)
    unsigned flags;
    int top;              // the first visible row
    int cur;              // the current row, -1 when empty
    int anchor;           // where a Shift range starts, -1: none
    bool captured;        // the left button is held, from this list's press
    int pending;          // a press on a selected row waits for a drag or the release (-1: none)
    int drop;             // the drop row (ui_list_set_drop_row), -1: none
    bool bar_shown;
    ui_widget *bar;
} list;

static int list_proc(ui_widget *w, int msg, void *arg);

// ---- Geometry ------------------------------------------------------------------

static int row_h(ui_widget *w)
{
    return ui_font_height(w) + 2;
}

static int visible_rows(ui_widget *w)
{
    int n = (w->h - 2 * BORDER) / row_h(w);
    return n < 1 ? 1 : n;
}

// The width rows are drawn in: inside the border, left of the scrollbar.
static int text_w(ui_widget *w, const list *l)
{
    int tw = w->w - 2 * BORDER - (l->bar_shown ? UI_SCROLL_SIZE : 0);
    return tw < 0 ? 0 : tw;
}

static int top_max(ui_widget *w, const list *l)
{
    int n = l->it->n - visible_rows(w);
    return n > 0 ? n : 0;
}

static void inv_text(ui_widget *w, const list *l)
{
    ui_widget_invalidate_rect(w, BORDER, BORDER, text_w(w, l), w->h - 2 * BORDER);
}

static void inv_row(ui_widget *w, const list *l, int i)
{
    if (i < l->top || i >= l->top + visible_rows(w))
        return;
    int rh = row_h(w);
    ui_widget_invalidate_rect(w, BORDER, BORDER + (i - l->top) * rh, text_w(w, l), rh);
}

// Show or hide the scrollbar and keep its range and the top row in line
// with the rows and the size.
static void layout(ui_widget *w, list *l)
{
    if (l->bar == NULL)
        return;
    int vis = visible_rows(w);
    if (l->top > top_max(w, l)) {
        l->top = top_max(w, l);
        inv_text(w, l);
    }
    bool show = l->it->n > vis && w->h > 2 * BORDER && w->w > 2 * BORDER + UI_SCROLL_SIZE;
    int bx = w->w - BORDER - UI_SCROLL_SIZE, bh = w->h - 2 * BORDER;
    int cx, cy, cw, ch;
    ui_widget_rect(l->bar, &cx, &cy, &cw, &ch);
    if (show && (cx != bx || cy != BORDER || cw != UI_SCROLL_SIZE || ch != bh))
        ui_widget_move(l->bar, bx, BORDER, UI_SCROLL_SIZE, bh);
    if (show != l->bar_shown) {
        l->bar_shown = show;
        ui_widget_show(l->bar, show);
        ui_widget_invalidate_rect(w, BORDER, BORDER, w->w - 2 * BORDER, w->h - 2 * BORDER);
    }
    ui_scroll_set(l->bar, 0, l->it->n, vis, l->top);
}

// Scroll to row t (clamped): true when the view moved.
static bool set_top(ui_widget *w, list *l, int t)
{
    int max = top_max(w, l);
    t = t < 0 ? 0 : t > max ? max : t;
    if (t == l->top)
        return false;
    l->top = t;
    if (l->bar != NULL)
        ui_scroll_set_value(l->bar, t);
    inv_text(w, l);
    return true;
}

static void ensure_visible(ui_widget *w, list *l, int i)
{
    if (i < 0)
        return;
    int vis = visible_rows(w);
    if (i < l->top)
        set_top(w, l, i);
    else if (i >= l->top + vis)
        set_top(w, l, i - vis + 1);
}

// ---- Selection ---------------------------------------------------------------------

static void set_cur(ui_widget *w, list *l, int i)
{
    if (i == l->cur)
        return;
    inv_row(w, l, l->cur);
    l->cur = i;
    inv_row(w, l, i);
}

// Set row i's selected flag; true when it changed.
static bool set_sel(ui_widget *w, list *l, int i, bool on)
{
    if (l->it->v[i].selected == on)
        return false;
    l->it->v[i].selected = on;
    inv_row(w, l, i);
    return true;
}

static bool select_only(ui_widget *w, list *l, int i)
{
    bool changed = false;
    for (int j = 0; j < l->it->n; j++)
        changed |= set_sel(w, l, j, j == i);
    return changed;
}

// Select a..b (either order); clear the rest when clear_others.
static bool select_range(ui_widget *w, list *l, int a, int b, bool clear_others)
{
    int lo = a < b ? a : b, hi = a < b ? b : a;
    bool changed = false;
    for (int j = 0; j < l->it->n; j++) {
        if (j >= lo && j <= hi)
            changed |= set_sel(w, l, j, true);
        else if (clear_others)
            changed |= set_sel(w, l, j, false);
    }
    return changed;
}

// What a click on row r does (the keys use it too). True: the selection changed.
static bool click_row(ui_widget *w, list *l, int r, unsigned mods)
{
    bool multi = l->flags & UI_LIST_MULTI, ctrl = mods & UI_MOD_CTRL, shift = mods & UI_MOD_SHIFT;
    bool changed;
    if (multi && shift) {
        changed = select_range(w, l, l->anchor < 0 ? r : l->anchor, r, !ctrl);
        if (l->anchor < 0)
            l->anchor = r;
    } else if (multi && ctrl) {
        changed = set_sel(w, l, r, !l->it->v[r].selected);
        l->anchor = r;
    } else {
        changed = select_only(w, l, r);
        l->anchor = r;
    }
    set_cur(w, l, r);
    ensure_visible(w, l, r);
    return changed;
}

static void changed_event(ui_widget *w, bool changed)
{
    if (changed)
        ui_emit(w, UI_CHANGED, NULL);
}

// ---- Painting -----------------------------------------------------------------------

// Draw text cut to what fits (a cell per character).
void ui__draw_cut(ui_widget *w, const char *text, int x, int y, int room, int color)
{
    int cw = ui_text_width(w, "0");
    int max = cw > 0 && room > 0 ? room / cw : 0;
    if ((int)ui__utf8_count(text) <= max) {
        ui_draw_text(w, x, y, text, color, -1);
        return;
    }
    size_t end = 0;
    for (int k = 0; k < max; k++)
        end = ui__utf8_next(text, end);
    char *cut = malloc(end + 1);
    if (cut == NULL)
        return;
    memcpy(cut, text, end);
    cut[end] = '\0';
    ui_draw_text(w, x, y, cut, color, -1);
    free(cut);
}

static void paint(ui_widget *w, const list *l, const ui_paint *p)
{
    bool en = ui_widget_enabled(w);
    int bg = ui_color(en ? UI_COLOR_FIELD : UI_COLOR_FACE);
    int fg = ui_color(en ? UI_COLOR_FIELD_TEXT : UI_COLOR_TEXT_DISABLED);
    int sel_bg = ui_color(en ? UI_COLOR_HIGHLIGHT : UI_COLOR_TEXT_DISABLED);
    int sel_fg = ui_color(en ? UI_COLOR_HIGHLIGHT_TEXT : UI_COLOR_FACE);
    int tw = text_w(w, l), rh = row_h(w), vis = visible_rows(w);
    int x0 = p->x > BORDER ? p->x : BORDER, y0 = p->y > BORDER ? p->y : BORDER;
    int x1 = p->x + p->w < BORDER + tw ? p->x + p->w : BORDER + tw;
    int y1 = p->y + p->h < w->h - BORDER ? p->y + p->h : w->h - BORDER;
    if (x1 > x0 && y1 > y0)
        ui_draw_rect(w, x0, y0, x1 - x0, y1 - y0, bg, true);
    for (int i = l->top; i < l->it->n && i < l->top + vis; i++) {
        int ry = BORDER + (i - l->top) * rh;
        if (ry + rh <= p->y || ry >= p->y + p->h)
            continue;
        const ui_item *item = &l->it->v[i];
        bool on = l->popup ? i == l->cur : item->selected;
        if (on)
            ui_draw_rect(w, BORDER, ry, tw, rh, sel_bg, true);
        ui__draw_cut(w, item->text, BORDER + PAD, ry + 1, tw - 2 * PAD, on ? sel_fg : fg);
    }
    if (l->drop >= l->top && l->drop < l->it->n && l->drop < l->top + vis)
        ui_draw_rect(w, BORDER, BORDER + (l->drop - l->top) * rh, tw, rh, sel_bg, false);
    if (en && !l->popup && ui_widget_has_focus(w)) {
        int row = l->cur >= 0 ? l->cur : 0;
        if (row >= l->top && row < l->top + vis)
            ui_draw_focus(w, BORDER, BORDER + (row - l->top) * rh, tw, rh);
    }
    if (l->popup)
        ui_draw_rect(w, 0, 0, w->w, w->h, ui_color(UI_COLOR_EDGE), false);
    else
        ui_draw_bevel(w, 0, 0, w->w, w->h, true);
}

// ---- Mouse ----------------------------------------------------------------------------

// The row under y (widget coordinates), -1 when none.
static int row_at(ui_widget *w, const list *l, int y)
{
    if (y < BORDER)
        return -1;
    int r = l->top + (y - BORDER) / row_h(w);
    return r < l->it->n && r < l->top + visible_rows(w) ? r : -1;
}

// The row under the pointer in a drop-down's list, -1 over the scrollbar or outside.
static int popup_row(ui_widget *w, const list *l, const ui_mouse *m)
{
    if (m->x < BORDER || m->x >= BORDER + text_w(w, l) || m->y >= w->h - BORDER)
        return -1;
    return row_at(w, l, m->y);
}

// A drop-down's list: the row under the pointer is the current one; a
// release over a row picks it (ui__list_new_popup).
static int popup_mouse(ui_widget *w, list *l, int msg, const ui_mouse *m)
{
    if (msg != UI_MSG_MOUSE_MOVE && m->button != UI_BUTTON_LEFT)
        return 0;
    int r = popup_row(w, l, m);
    if (r >= 0)
        set_cur(w, l, r);
    if (msg == UI_MSG_MOUSE_UP && r >= 0)
        ui_emit(w, UI_ACTIVATE, NULL);
    return 1;
}

// A right press (task 9.2.9): a row that isn't selected is selected as by
// a plain click; on a selected row the selection stays (the context menu
// is for it). UI_MSG_CONTEXT follows.
static int right_down(ui_widget *w, list *l, const ui_mouse *m)
{
    int r = row_at(w, l, m->y);
    if (r < 0 || m->x >= text_w(w, l) + BORDER)
        return 1;
    if (l->it->v[r].selected)
        set_cur(w, l, r);
    else
        changed_event(w, click_row(w, l, r, 0));
    return 1;
}

// UI_MSG_CONTEXT from the keyboard: at the current row's bottom-left.
static void context_at_row(ui_widget *w, const list *l, ui_context *c)
{
    if (!c->keyboard || l->cur < 0)
        return;
    int row = l->cur - l->top;
    if (row < 0 || row >= visible_rows(w))
        return;   // scrolled away: the widget's bottom-left
    c->x = BORDER;
    c->y = BORDER + (row + 1) * row_h(w);
}

// During a drag over this list: the edge bands scroll (ui_drag.c).
static int drag_scroll(ui_widget *w, list *l, ui_drag_scroll *s)
{
    if (l->popup)
        return 0;
    if (s->step) {
        set_top(w, l, l->top + s->dir);
        return 1;
    }
    int rh = row_h(w);
    s->dir = 0;
    if (s->y < rh && l->top > 0)
        s->dir = -1;
    else if (s->y >= w->h - rh && l->top < top_max(w, l))
        s->dir = 1;
    return 1;
}

static int mouse_down(ui_widget *w, list *l, const ui_mouse *m)
{
    if (m->button == UI_BUTTON_RIGHT)
        return right_down(w, l, m);
    if (m->button != UI_BUTTON_LEFT)
        return 0;
    int r = row_at(w, l, m->y);
    if (r < 0 || m->x >= text_w(w, l) + BORDER)
        return 1;
    l->captured = true;
    // A plain press on a selected row may start a drag: the click (select
    // only this row) then waits for the release, or for the drag to be refused.
    if (!l->popup && !m->double_click && l->it->v[r].selected
        && !(m->mods & (UI_MOD_SHIFT | UI_MOD_CTRL)) && ui__drag_arm(w, m->x, m->y)) {
        l->pending = r;
        return 1;
    }
    changed_event(w, click_row(w, l, r, m->mods));
    // The first click of a double-click selected the row: the second
    // activates it, as Enter does (with no callback, on to the window's
    // default widget).
    if (m->double_click && !(m->mods & (UI_MOD_SHIFT | UI_MOD_CTRL))
        && ui_emit(w, UI_ACTIVATE, NULL) == 0 && !w->dying) {
        ui_key enter = { .hid = HID_ENTER };
        ui__window_default_key(w, &enter);
    }
    return 1;
}

static int mouse_move(ui_widget *w, list *l, const ui_mouse *m)
{
    if (!l->captured || l->it->n == 0)
        return 1;
    int vis = visible_rows(w), r;
    bool scrolled = false;
    if (m->y < BORDER) {
        scrolled = set_top(w, l, l->top - 1);
        r = l->top;
    } else if (m->y >= BORDER + vis * row_h(w)) {
        scrolled = set_top(w, l, l->top + 1);
        r = l->top + vis - 1;
    } else {
        r = l->top + (m->y - BORDER) / row_h(w);
    }
    r = r >= l->it->n ? l->it->n - 1 : r;
    if (r == l->cur && !scrolled)
        return 1;
    bool changed = l->flags & UI_LIST_MULTI ? select_range(w, l, l->anchor < 0 ? r : l->anchor, r, true)
                                            : select_only(w, l, r);
    set_cur(w, l, r);
    changed_event(w, changed);
    return 1;
}

// ---- Keys -------------------------------------------------------------------------------

static int key_down(ui_widget *w, list *l, const ui_key *k)
{
    unsigned mods = k->mods;
    if (mods & ~(unsigned)(UI_MOD_SHIFT | UI_MOD_CTRL))
        return 0;
    if (k->hid == HID_ENTER || k->hid == HID_KP_ENTER)
        return mods == 0 && ui_emit(w, UI_ACTIVATE, NULL) == 1;
    int n = l->it->n, vis = visible_rows(w), page = vis > 1 ? vis - 1 : 1;
    int to;
    switch (k->hid) {
    case HID_UP: to = l->cur - 1; break;
    case HID_DOWN: to = l->cur + 1; break;
    case HID_PGUP: to = l->cur - page; break;
    case HID_PGDN: to = l->cur + page; break;
    case HID_HOME: to = 0; break;
    case HID_END: to = n - 1; break;
    case HID_SPACE: to = l->cur; break;
    default: return 0;
    }
    if (n == 0)
        return 1;
    to = to < 0 ? 0 : to >= n ? n - 1 : to;
    if (l->popup) {   // only the highlight moves; the drop-down picks
        set_cur(w, l, to);
        ensure_visible(w, l, to);
        return 1;
    }
    bool multi = l->flags & UI_LIST_MULTI, ctrl = mods & UI_MOD_CTRL;
    if (k->hid == HID_SPACE) {
        // Ctrl+Space toggles in multi mode; Space selects the current row
        // unless it is selected already (the others stay).
        if (multi && !ctrl && l->it->v[to].selected)
            return 1;
        changed_event(w, click_row(w, l, to, multi ? mods & UI_MOD_CTRL : 0));
    } else if (multi && ctrl) {
        set_cur(w, l, to);   // Ctrl+arrows: the current row only
        ensure_visible(w, l, to);
    } else {
        changed_event(w, click_row(w, l, to, multi ? mods : 0));
    }
    return 1;
}

// ---- The proc ---------------------------------------------------------------------------

static void bar_changed(ui_widget *bar, int event, void *arg, void *user)
{
    ui_widget *w = user;
    list *l = ui_widget_data(w);
    (void)event;
    (void)arg;
    l->top = ui_scroll_value(bar);
    inv_text(w, l);
}

static int list_proc(ui_widget *w, int msg, void *arg)
{
    list *l = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_CREATE:
        l->it = &l->own;
        return 1;
    case UI_MSG_FIT: {
        ui_size *s = arg;
        s->w = FIT_CELLS * ui_text_width(w, "0") + 2 * BORDER + UI_SCROLL_SIZE;
        s->h = FIT_ROWS * row_h(w) + 2 * BORDER;
        return 1;
    }
    case UI_MSG_RESIZE:
        layout(w, l);
        return 1;
    case UI_MSG_PAINT:
        paint(w, l, arg);
        return 1;
    case UI_MSG_MOUSE_DOWN:
    case UI_MSG_MOUSE_MOVE:
    case UI_MSG_MOUSE_UP:
        if (l->popup)
            return popup_mouse(w, l, msg, arg);
        if (msg == UI_MSG_MOUSE_DOWN)
            return mouse_down(w, l, arg);
        if (msg == UI_MSG_MOUSE_MOVE)
            return mouse_move(w, l, arg);
        if (((ui_mouse *)arg)->button != UI_BUTTON_LEFT)
            return 0;
        l->captured = false;
        if (l->pending >= 0) {   // released without a drag: the click
            int r = l->pending;
            l->pending = -1;
            changed_event(w, click_row(w, l, r, 0));
        }
        return 1;
    case UI_MSG_DRAG_BEGUN:
        if (l->pending >= 0 && !*(bool *)arg) {   // refused: the press selects, the drag goes on as always
            int r = l->pending;
            l->pending = -1;
            changed_event(w, click_row(w, l, r, 0));
        }
        l->pending = -1;
        return 1;
    case UI_MSG_DRAG_SCROLL:
        return drag_scroll(w, l, arg);
    case UI_MSG_WHEEL:
        set_top(w, l, l->top - ((ui_mouse *)arg)->wheel * WHEEL_ROWS);
        return 1;
    case UI_MSG_KEY_DOWN:
        return key_down(w, l, arg);
    case UI_MSG_CONTEXT:
        if (!l->popup)
            context_at_row(w, l, arg);
        return ui_default_proc(w, msg, arg);
    case UI_MSG_ENABLE:
        if (!*(bool *)arg)
            l->captured = false, l->pending = -1;
        return 1;
    case UI_MSG_DESTROY:
        ui__items_clear(&l->own);
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

// ---- The program's calls -------------------------------------------------------------

static ui_widget *list_create(ui_widget *parent, int x, int y, int w, int h, unsigned flags,
                              ui_items *shared)
{
    ui_widget *n = ui_widget_new(parent, list_proc, x, y, w, h, sizeof(list));
    if (n == NULL)
        return NULL;
    list *l = ui_widget_data(n);
    l->flags = flags;
    l->cur = l->anchor = l->pending = l->drop = -1;
    if (shared != NULL) {
        l->it = shared;
        l->popup = true;
        l->cur = shared->n > 0 ? 0 : -1;
    }
    n->flags = UI_FOCUSABLE;
    n->auto_w = w == 0;
    n->auto_h = h == 0;
    ui__refit(n);
    l->bar = ui_scroll_new(n, n->w - BORDER - UI_SCROLL_SIZE, BORDER, UI_SCROLL_SIZE,
                           n->h > 2 * BORDER ? n->h - 2 * BORDER : 1, true);
    if (l->bar == NULL) {
        ui_widget_destroy(n);
        return NULL;
    }
    ui_on(l->bar, UI_CHANGED, bar_changed, n);
    ui_widget_show(l->bar, false);
    layout(n, l);
    return n;
}

ui_widget *ui_list_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags)
{
    if (flags & ~(unsigned)UI_LIST_MULTI) {
        ui__fail("ui_list_new", EINVAL, "unknown flags 0x%x", flags);
        return NULL;
    }
    return list_create(parent, x, y, w, h, flags, NULL);
}

ui_widget *ui__list_new_popup(ui_widget *parent, int x, int y, int w, int h, ui_items *shared)
{
    return list_create(parent, x, y, w, h, 0, shared);
}

void ui__list_refresh(ui_widget *w)
{
    list *l = ui_widget_data(w);
    if (l->cur >= l->it->n)
        l->cur = l->it->n - 1;
    layout(w, l);
    ui_widget_invalidate(w);
}

void ui__list_set_current(ui_widget *w, int index)
{
    list *l = ui_widget_data(w);
    if (index < 0 || index >= l->it->n)
        return;
    set_cur(w, l, index);
    ensure_visible(w, l, index);
}

// The rows of a list box or a drop-down. *l is the list box's state, NULL
// for a drop-down (whose widget the caller then updates). NULL after
// logging when w is neither.
static ui_items *store_of(ui_widget *w, const char *fn, list **l)
{
    *l = NULL;
    if (!ui__alive(w, fn))
        return NULL;
    if (w->proc == list_proc) {
        *l = ui_widget_data(w);
        return (*l)->it;
    }
    ui_items *it = ui__dropdown_items(w);
    if (it == NULL)
        ui__fail(fn, EINVAL, "not a list box or drop-down");
    return it;
}

static bool index_ok(const ui_items *it, int index, const char *fn)
{
    if (index >= 0 && index < it->n)
        return true;
    ui__fail(fn, EINVAL, "row %d of %d", index, it->n);
    return false;
}

int ui_list_insert(ui_widget *w, int index, const char *utf8, intptr_t data)
{
    list *l;
    ui_items *it = store_of(w, "ui_list_insert", &l);
    if (it == NULL)
        return -1;
    int err = ui__items_insert(it, index, utf8, data);
    if (err != 0)
        return ui__fail("ui_list_insert", err, "row %d of %d: %s", index, it->n,
                        err == ENOMEM ? "out of memory" : "bad index or text (NULL, invalid UTF-8)");
    if (l == NULL) {
        ui__dropdown_changed(w);
        return index;
    }
    if (it->n == 1) {
        l->cur = 0;
    } else {
        if (l->cur >= index)
            l->cur++;
        if (l->anchor >= index)
            l->anchor++;
        if (l->drop >= index)
            l->drop++;
        if (l->pending >= index)
            l->pending++;   // the row a press waits to click keeps its text
    }
    layout(w, l);
    inv_text(w, l);
    return index;
}

int ui_list_add(ui_widget *w, const char *utf8, intptr_t data)
{
    list *l;
    ui_items *it = store_of(w, "ui_list_add", &l);
    return it == NULL ? -1 : ui_list_insert(w, it->n, utf8, data);
}

// Where a row index (current row, anchor) goes when row `index` is removed.
static int after_remove(int p, int index, int n)
{
    if (p > index)
        return p - 1;
    if (p == index)
        return index < n ? index : n - 1;
    return p;
}

int ui_list_remove(ui_widget *w, int index)
{
    list *l;
    ui_items *it = store_of(w, "ui_list_remove", &l);
    if (it == NULL || !index_ok(it, index, "ui_list_remove"))
        return -1;
    ui__items_remove(it, index);
    if (l == NULL) {
        ui__dropdown_changed(w);
        return 0;
    }
    l->cur = after_remove(l->cur, index, it->n);
    l->anchor = l->anchor < 0 ? -1 : after_remove(l->anchor, index, it->n);
    l->drop = l->drop == index ? -1 : l->drop > index ? l->drop - 1 : l->drop;
    l->pending = -1;
    layout(w, l);
    inv_text(w, l);
    return 0;
}

int ui_list_clear(ui_widget *w)
{
    list *l;
    ui_items *it = store_of(w, "ui_list_clear", &l);
    if (it == NULL)
        return -1;
    ui__items_clear(it);
    if (l == NULL) {
        ui__dropdown_changed(w);
        return 0;
    }
    l->cur = l->anchor = l->pending = l->drop = -1;
    l->top = 0;
    layout(w, l);
    inv_text(w, l);
    return 0;
}

int ui_list_count(ui_widget *w)
{
    list *l;
    ui_items *it = store_of(w, "ui_list_count", &l);
    return it != NULL ? it->n : -1;
}

const char *ui_list_text(ui_widget *w, int index)
{
    list *l;
    ui_items *it = store_of(w, "ui_list_text", &l);
    return it != NULL && index_ok(it, index, "ui_list_text") ? it->v[index].text : NULL;
}

intptr_t ui_list_data(ui_widget *w, int index)
{
    list *l;
    ui_items *it = store_of(w, "ui_list_data", &l);
    return it != NULL && index_ok(it, index, "ui_list_data") ? it->v[index].data : 0;
}

int ui_list_set_text(ui_widget *w, int index, const char *utf8)
{
    list *l;
    ui_items *it = store_of(w, "ui_list_set_text", &l);
    if (it == NULL || !index_ok(it, index, "ui_list_set_text"))
        return -1;
    int err = ui__items_set_text(it, index, utf8);
    if (err != 0)
        return ui__fail("ui_list_set_text", err, "row %d: %s", index,
                        err == ENOMEM ? "out of memory" : "bad text (NULL, invalid UTF-8)");
    if (l == NULL)
        ui__dropdown_changed(w);
    else
        inv_row(w, l, index);
    return 0;
}

int ui_list_set_data(ui_widget *w, int index, intptr_t data)
{
    list *l;
    ui_items *it = store_of(w, "ui_list_set_data", &l);
    if (it == NULL || !index_ok(it, index, "ui_list_set_data"))
        return -1;
    it->v[index].data = data;
    return 0;
}

int ui_list_selected(ui_widget *w)
{
    list *l;
    ui_items *it = store_of(w, "ui_list_selected", &l);
    if (it == NULL)
        return -1;
    for (int i = 0; i < it->n; i++) {
        if (it->v[i].selected)
            return i;
    }
    return -1;
}

bool ui_list_is_selected(ui_widget *w, int index)
{
    list *l;
    ui_items *it = store_of(w, "ui_list_is_selected", &l);
    return it != NULL && index_ok(it, index, "ui_list_is_selected") && it->v[index].selected;
}

int ui_list_select(ui_widget *w, int index, bool on)
{
    list *l;
    ui_items *it = store_of(w, "ui_list_select", &l);
    if (it == NULL || !index_ok(it, index, "ui_list_select"))
        return -1;
    if (l == NULL) {   // a drop-down: one selected at most
        for (int j = 0; j < it->n; j++)
            it->v[j].selected = on && j == index;
        ui__dropdown_changed(w);
    } else if (l->flags & UI_LIST_MULTI) {
        set_sel(w, l, index, on);
    } else if (on) {
        select_only(w, l, index);
        l->anchor = index;
        set_cur(w, l, index);
    } else {
        set_sel(w, l, index, false);
    }
    return 0;
}

int ui_list_select_none(ui_widget *w)
{
    list *l;
    ui_items *it = store_of(w, "ui_list_select_none", &l);
    if (it == NULL)
        return -1;
    if (l == NULL) {
        for (int j = 0; j < it->n; j++)
            it->v[j].selected = false;
        ui__dropdown_changed(w);
    } else {
        select_only(w, l, -1);
    }
    return 0;
}

int ui_list_current(ui_widget *w)
{
    list *l;
    ui_items *it = store_of(w, "ui_list_current", &l);
    if (it == NULL)
        return -1;
    return l != NULL ? l->cur : ui_list_selected(w);
}

int ui_list_show(ui_widget *w, int index)
{
    list *l;
    ui_items *it = store_of(w, "ui_list_show", &l);
    if (it == NULL || !index_ok(it, index, "ui_list_show"))
        return -1;
    if (l != NULL)
        ensure_visible(w, l, index);
    return 0;
}

int ui_list_row_at(ui_widget *w, int x, int y)
{
    if (!ui__alive(w, "ui_list_row_at") || w->proc != list_proc)
        return -1;
    list *l = ui_widget_data(w);
    if (x < BORDER || x >= BORDER + text_w(w, l) || y >= w->h - BORDER)
        return -1;
    return row_at(w, l, y);
}

int ui_list_set_drop_row(ui_widget *w, int index)
{
    if (!ui__alive(w, "ui_list_set_drop_row"))
        return -1;
    if (w->proc != list_proc)
        return ui__fail("ui_list_set_drop_row", EINVAL, "not a list box");
    list *l = ui_widget_data(w);
    if (index < -1 || index >= l->it->n)
        return ui__fail("ui_list_set_drop_row", EINVAL, "row %d of %d", index, l->it->n);
    if (index != l->drop) {
        inv_row(w, l, l->drop);
        l->drop = index;
        inv_row(w, l, index);
    }
    return 0;
}
