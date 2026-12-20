// List box (task 9.2.7): rows from ui_items.c, a ui_scroll child for the
// rows that don't fit, single and extended-multi selection, a current row
// (the keyboard cursor) and an anchor for range selection.
#include "ui_internal.h"
#include "ui_hid.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>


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
    int icon_w, icon_h;   // one size for every row's icon; 0: no icons
    int ncols;            // 0: no columns, no header
    int hdown, hover;     // the header cell pressed (-1: none) and the one under the mouse
    int sort_col;         // the column showing the sort arrow, -1: none
    bool sort_desc;
    struct { char *title; int width; int align; } col[UI_LIST_MAX_COLUMNS];
} list;

static int list_proc(ui_widget *w, int msg, void *arg);

// ---- Geometry ------------------------------------------------------------------

static int row_h(ui_widget *w)
{
    const list *l = ui_widget_data(w);
    int fh = ui_font_height(w);
    return (l->icon_h > fh ? l->icon_h : fh) + 2;
}

// The header is one row high; the rows start below it.
static int head_h(ui_widget *w)
{
    const list *l = ui_widget_data(w);
    return l->ncols > 0 ? row_h(w) : 0;
}

static int rows_y(ui_widget *w)
{
    return BORDER + head_h(w);
}

static int visible_rows(ui_widget *w)
{
    int n = (w->h - 2 * BORDER - head_h(w)) / row_h(w);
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
    ui_widget_invalidate_rect(w, BORDER, rows_y(w), text_w(w, l), w->h - rows_y(w) - BORDER);
}

static void inv_row(ui_widget *w, const list *l, int i)
{
    if (i < l->top || i >= l->top + visible_rows(w))
        return;
    int rh = row_h(w);
    ui_widget_invalidate_rect(w, BORDER, rows_y(w) + (i - l->top) * rh, text_w(w, l), rh);
}

// Show or hide the scrollbar and keep its range and the top row in line
// with the rows and the size.
static void layout(ui_widget *w, list *l)
{
    if (l->bar == NULL)
        return;
    if (ui__vscroll_layout(w, l->bar, &l->bar_shown, BORDER, head_h(w), l->it->n, visible_rows(w), &l->top))
        inv_text(w, l);
}

// Scroll to row t (clamped): true when the view moved.
// The rows moved from old_top: the card moves their pixels, only the rows scrolled in are
// painted (16.28e).
static void scrolled(ui_widget *w, const list *l, int old_top)
{
    int rh = row_h(w);
    ui__scroll_area(w, (ui_rect){ BORDER, rows_y(w), text_w(w, l), visible_rows(w) * rh }, 0,
                    (l->top - old_top) * rh,
                    ui_color(ui_widget_enabled(w) ? UI_COLOR_FIELD : UI_COLOR_FACE));
}

static bool set_top(ui_widget *w, list *l, int t)
{
    int old = l->top;
    if (!ui__vscroll_set_top(&l->top, l->bar, t, top_max(w, l)))
        return false;
    scrolled(w, l, old);
    return true;
}

static void ensure_visible(ui_widget *w, list *l, int i)
{
    set_top(w, l, ui__vscroll_reveal(l->top, visible_rows(w), i));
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

// The columns' x and width inside the text area: the width-0 column takes what the others leave.
static void col_layout(ui_widget *w, const list *l, int *x, int *cw)
{
    int fixed = 0, pos = 0;
    for (int i = 0; i < l->ncols; i++)
        fixed += l->col[i].width;
    int flex = text_w(w, l) - fixed;
    flex = flex < 0 ? 0 : flex;
    for (int i = 0; i < l->ncols; i++) {
        cw[i] = l->col[i].width != 0 ? l->col[i].width : flex;
        x[i] = pos;
        pos += cw[i];
    }
}

// Cell k of a row's text (cells are split on '\t'): its start, and its length in *len
// (NULL and 0 when the row has fewer cells).
static const char *cell_of(const char *t, int k, size_t *len)
{
    for (; k > 0; k--) {
        t = strchr(t, '\t');
        if (t == NULL) {
            *len = 0;
            return NULL;
        }
        t++;
    }
    const char *e = strchr(t, '\t');
    *len = e != NULL ? (size_t)(e - t) : strlen(t);
    return t;
}

// Draw len bytes of s in a cell room pixels wide at x, aligned (a cut one starts at the left).
static void draw_cell(ui_widget *w, const char *s, size_t len, int x, int y, int room, int align,
                      int color)
{
    if (s == NULL || len == 0 || room <= 0)
        return;
    char *c = malloc(len + 1);
    if (c == NULL)
        return;
    memcpy(c, s, len);
    c[len] = '\0';
    int tw = ui_text_width(w, c), dx = 0;
    if (tw <= room && align != UI_ALIGN_LEFT)
        dx = align == UI_ALIGN_RIGHT ? room - tw : (room - tw) / 2;
    ui__draw_cut(w, c, x + dx, y, room - dx, color);
    free(c);
}

#define ARROW_W 7
#define ARROW_H 4

// A small triangle in the header cell at x: pointing up when ascending, down when descending.
static void draw_arrow(ui_widget *w, int x, int y, bool desc, int color)
{
    for (int k = 0; k < ARROW_H; k++) {
        int in = desc ? k : ARROW_H - 1 - k;
        ui_draw_line(w, x + in, y + k, x + ARROW_W - 1 - in, y + k, color);
    }
}

// The header cell under x (widget coordinates), -1 outside the columns.
static int head_col_at(ui_widget *w, const list *l, int x)
{
    int cx[UI_LIST_MAX_COLUMNS], cw[UI_LIST_MAX_COLUMNS];
    col_layout(w, l, cx, cw);
    for (int i = 0; i < l->ncols; i++)
        if (x >= BORDER + cx[i] && x < BORDER + cx[i] + cw[i])
            return i;
    return -1;
}

static void inv_header(ui_widget *w)
{
    ui_widget_invalidate_rect(w, BORDER, BORDER, w->w - 2 * BORDER, head_h(w));
}

static void paint_header(ui_widget *w, const list *l, bool en)
{
    int x[UI_LIST_MAX_COLUMNS], cw[UI_LIST_MAX_COLUMNS], hh = head_h(w);
    ui_draw_rect(w, BORDER, BORDER, w->w - 2 * BORDER, hh, ui_color(UI_COLOR_FACE), true);
    col_layout(w, l, x, cw);
    int fg = ui_color(en ? UI_COLOR_TEXT : UI_COLOR_TEXT_DISABLED), ty = BORDER + (hh - ui_font_height(w)) / 2;
    for (int i = 0; i < l->ncols; i++) {
        bool down = en && l->hdown == i && l->hover == i;
        int tx = BORDER + x[i] + PAD + down, room = cw[i] - 2 * PAD;
        ui_draw_bevel(w, BORDER + x[i], BORDER, cw[i], hh, down);
        if (i == l->sort_col && room > ARROW_W + PAD) {
            int ay = BORDER + (hh - ARROW_H) / 2 + down;
            room -= ARROW_W + PAD;
            if (l->col[i].align == UI_ALIGN_RIGHT) {   // the arrow goes left, the text keeps the right
                draw_arrow(w, tx, ay, l->sort_desc, fg);
                tx += ARROW_W + PAD;
            } else {
                draw_arrow(w, tx + room + PAD, ay, l->sort_desc, fg);
            }
        }
        draw_cell(w, l->col[i].title, strlen(l->col[i].title), tx, ty + down, room, l->col[i].align, fg);
    }
}

static void paint_row(ui_widget *w, const list *l, const ui_item *item, int ry, int rh, int tw,
                      int color)
{
    int ty = ry + (rh - ui_font_height(w)) / 2, iy = ry + (rh - l->icon_h) / 2;
    int room = l->icon_w > 0 ? l->icon_w + 3 : 0;
    if (l->ncols == 0) {
        if (room > 0 && item->icon >= 0)
            ui_draw_image(w, BORDER + PAD, iy, item->icon);
        ui__draw_cut(w, item->text, BORDER + PAD + room, ty, tw - 2 * PAD - room, color);
        return;
    }
    int x[UI_LIST_MAX_COLUMNS], cw[UI_LIST_MAX_COLUMNS];
    col_layout(w, l, x, cw);
    for (int i = 0; i < l->ncols; i++) {
        int cx = BORDER + x[i] + PAD, croom = cw[i] - 2 * PAD;
        if (i == 0 && room > 0) {
            if (item->icon >= 0)
                ui_draw_image(w, cx, iy, item->icon);
            cx += room;
            croom -= room;
        }
        size_t len;
        const char *c = cell_of(item->text, i, &len);
        draw_cell(w, c, len, cx, ty, croom, l->col[i].align, color);
    }
}

static void paint(ui_widget *w, const list *l, const ui_paint *p)
{
    bool en = ui_widget_enabled(w);
    int bg = ui_color(en ? UI_COLOR_FIELD : UI_COLOR_FACE);
    int fg = ui_color(en ? UI_COLOR_FIELD_TEXT : UI_COLOR_TEXT_DISABLED);
    int sel_bg = ui_color(en ? UI_COLOR_HIGHLIGHT : UI_COLOR_TEXT_DISABLED);
    int sel_fg = ui_color(en ? UI_COLOR_HIGHLIGHT_TEXT : UI_COLOR_FACE);
    int tw = text_w(w, l), rh = row_h(w), vis = visible_rows(w), ry0 = rows_y(w);
    int x0 = p->x > BORDER ? p->x : BORDER, y0 = p->y > ry0 ? p->y : ry0;
    int x1 = p->x + p->w < BORDER + tw ? p->x + p->w : BORDER + tw;
    int y1 = p->y + p->h < w->h - BORDER ? p->y + p->h : w->h - BORDER;
    if (x1 > x0 && y1 > y0)
        ui_draw_rect(w, x0, y0, x1 - x0, y1 - y0, bg, true);
    if (l->ncols > 0 && p->y < ry0)
        paint_header(w, l, en);
    for (int i = l->top; i < l->it->n && i < l->top + vis; i++) {
        int ry = ry0 + (i - l->top) * rh;
        if (ry + rh <= p->y || ry >= p->y + p->h)
            continue;
        const ui_item *item = &l->it->v[i];
        bool on = l->popup ? i == l->cur : item->selected;
        if (on)
            ui_draw_rect(w, BORDER, ry, tw, rh, sel_bg, true);
        paint_row(w, l, item, ry, rh, tw, on ? sel_fg : fg);
    }
    if (l->drop >= l->top && l->drop < l->it->n && l->drop < l->top + vis)
        ui_draw_rect(w, BORDER, ry0 + (l->drop - l->top) * rh, tw, rh, sel_bg, false);
    if (en && !l->popup && ui_widget_has_focus(w)) {
        int row = l->cur >= 0 ? l->cur : 0;
        if (row >= l->top && row < l->top + vis)
            ui_draw_focus(w, BORDER, ry0 + (row - l->top) * rh, tw, rh);
    }
    if (l->popup)
        ui_draw_rect(w, 0, 0, w->w, w->h, ui_color(UI_COLOR_EDGE), false);
    else
        ui_draw_bevel(w, 0, 0, w->w, w->h, true);
}

// The row under y (widget coordinates), -1 when none.
static int row_at(ui_widget *w, const list *l, int y)
{
    if (y < rows_y(w))
        return -1;
    int r = l->top + (y - rows_y(w)) / row_h(w);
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
    c->y = rows_y(w) + (row + 1) * row_h(w);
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
    if (s->y < rows_y(w) + rh && l->top > 0)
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
    if (l->ncols > 0 && m->y >= BORDER && m->y < BORDER + head_h(w)) {
        l->hdown = l->hover = head_col_at(w, l, m->x);
        inv_header(w);
        return 1;
    }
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
    if (l->hdown >= 0) {
        int over = m->y >= BORDER && m->y < BORDER + head_h(w) ? head_col_at(w, l, m->x) : -1;
        if (over != l->hover) {
            l->hover = over;
            inv_header(w);
        }
        return 1;
    }
    if (!l->captured || l->it->n == 0)
        return 1;
    int vis = visible_rows(w), r;
    bool scrolled = false;
    if (m->y < rows_y(w)) {
        scrolled = set_top(w, l, l->top - 1);
        r = l->top;
    } else if (m->y >= rows_y(w) + vis * row_h(w)) {
        scrolled = set_top(w, l, l->top + 1);
        r = l->top + vis - 1;
    } else {
        r = l->top + (m->y - rows_y(w)) / row_h(w);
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
    case HID_PAGEUP: to = l->cur - page; break;
    case HID_PAGEDOWN: to = l->cur + page; break;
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
    int old = l->top;
    l->top = ui_scroll_value(bar);
    scrolled(w, l, old);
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
        s->h = FIT_ROWS * row_h(w) + head_h(w) + 2 * BORDER;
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
        if (l->hdown >= 0) {   // a header click: the program sorts
            const ui_mouse *m = arg;
            int over = m->y >= BORDER && m->y < BORDER + head_h(w) ? head_col_at(w, l, m->x) : -1;
            int col = over == l->hdown ? over : -1;
            l->hdown = l->hover = -1;
            inv_header(w);
            if (col >= 0)
                ui_emit(w, UI_LIST_HEADER, (void *)(intptr_t)col);
            return 1;
        }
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
            l->captured = false, l->pending = -1, l->hdown = l->hover = -1;
        return 1;
    case UI_MSG_DESTROY:
        ui__items_clear(&l->own);
        for (int i = 0; i < l->ncols; i++)
            free(l->col[i].title);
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
    l->hdown = l->hover = l->sort_col = -1;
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
    l->hdown = l->hover = l->sort_col = -1;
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

// ---- Icons and columns (16.38) ---------------------------------------------------------

static list *list_of(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return NULL;
    if (w->proc != list_proc) {
        ui__fail(fn, EINVAL, "not a list box");
        return NULL;
    }
    return ui_widget_data(w);
}

int ui_list_set_icon_size(ui_widget *w, int icon_w, int icon_h)
{
    list *l = list_of(w, "ui_list_set_icon_size");
    if (l == NULL)
        return -1;
    if (icon_w < 0 || icon_h < 0 || icon_w > 64 || icon_h > 64 || (icon_w == 0) != (icon_h == 0))
        return ui__fail("ui_list_set_icon_size", EINVAL, "%dx%d: both 0, or both 1-64", icon_w,
                        icon_h);
    l->icon_w = icon_w;
    l->icon_h = icon_h;
    ui__refit(w);
    layout(w, l);
    ui_widget_invalidate(w);
    return 0;
}

int ui_list_set_icon(ui_widget *w, int index, int slot)
{
    list *l = list_of(w, "ui_list_set_icon");
    if (l == NULL || !index_ok(l->it, index, "ui_list_set_icon"))
        return -1;
    if (slot < -1 || slot > 1023)
        return ui__fail("ui_list_set_icon", EINVAL, "slot %d: not -1 or 0-1023", slot);
    l->it->v[index].icon = slot;
    inv_row(w, l, index);
    return 0;
}

int ui_list_set_columns(ui_widget *w, const ui_list_column *cols, int n)
{
    list *l = list_of(w, "ui_list_set_columns");
    if (l == NULL)
        return -1;
    if (n < 0 || n > UI_LIST_MAX_COLUMNS || (n > 0 && cols == NULL))
        return ui__fail("ui_list_set_columns", EINVAL, "%d columns (0-%d)", n, UI_LIST_MAX_COLUMNS);
    int flex = 0;
    for (int i = 0; i < n; i++) {
        if (cols[i].title == NULL || !ui__utf8_valid(cols[i].title))
            return ui__fail("ui_list_set_columns", EINVAL, "column %d: title NULL or invalid UTF-8", i);
        if (cols[i].width < 0 || cols[i].align < UI_ALIGN_LEFT || cols[i].align > UI_ALIGN_RIGHT)
            return ui__fail("ui_list_set_columns", EINVAL, "column %d: width %d, align %d", i,
                            cols[i].width, cols[i].align);
        flex += cols[i].width == 0;
    }
    if (flex > 1)
        return ui__fail("ui_list_set_columns", EINVAL, "%d columns with width 0 (at most 1)", flex);
    char *titles[UI_LIST_MAX_COLUMNS];
    for (int i = 0; i < n; i++) {
        titles[i] = strdup(cols[i].title);
        if (titles[i] == NULL) {
            while (i-- > 0)
                free(titles[i]);
            return ui__fail("ui_list_set_columns", ENOMEM, "out of memory");
        }
    }
    for (int i = 0; i < l->ncols; i++)
        free(l->col[i].title);
    l->ncols = n;
    l->hdown = l->hover = -1;
    if (l->sort_col >= n)
        l->sort_col = -1;
    for (int i = 0; i < n; i++)
        l->col[i].title = titles[i], l->col[i].width = cols[i].width, l->col[i].align = cols[i].align;
    ui__refit(w);
    layout(w, l);
    ui_widget_invalidate(w);
    return 0;
}

int ui_list_set_sort(ui_widget *w, int col, bool descending)
{
    list *l = list_of(w, "ui_list_set_sort");
    if (l == NULL)
        return -1;
    if (l->ncols == 0 || col < -1 || col >= l->ncols)
        return ui__fail("ui_list_set_sort", EINVAL, "column %d of %d", col, l->ncols);
    l->sort_col = col;
    l->sort_desc = descending;
    inv_header(w);
    return 0;
}
