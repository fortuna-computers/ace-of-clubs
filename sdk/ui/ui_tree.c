// Tree view (task 9.2.17b): the nodes of ui_tree_store.c drawn as indented
// rows with [+]/[-] boxes, single selection, a ui_scroll child for the rows
// that don't fit, and the UI_EXPAND/UI_COLLAPSE events for lazy loading.
// Built like the list box (ui_list.c). The program's callbacks may change
// the tree, even remove the node at hand: after each emit the node is
// looked up again (still_there) before it is touched.
#include "ui_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define HID_ENTER 0x28
#define HID_HOME 0x4A
#define HID_PGUP 0x4B
#define HID_END 0x4D
#define HID_PGDN 0x4E
#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define HID_DOWN 0x51
#define HID_UP 0x52
#define HID_KP_MINUS 0x56
#define HID_KP_PLUS 0x57
#define HID_KP_ENTER 0x58

#define BORDER 2          // the sunken bevel and a pixel inside it
#define PAD 2             // between the indent and the text
#define INDENT 16         // per level; the box is centered in its level's column
#define BOX 9             // the [+]/[-] box
#define WHEEL_ROWS 3
#define FIT_CELLS 20
#define FIT_ROWS 8
#define EXPAND_MS 1000    // a drag hovering a collapsed node opens it after this

typedef struct {
    ui_tree_store s;
    ui_tree_node *sel;    // the selected node, NULL: none (may be hidden)
    int top;              // the first visible row
    bool bar_shown;
    ui_widget *bar;
    int icon_w, icon_h;   // one size for every icon; 0: no icons
    ui_tree_node *drop;   // the drop node (ui_tree_set_drop_node), NULL: none
    ui_tree_node *hover;  // the node a drag has hovered since hover_timer began
    int hover_timer;      // -1: none
} tree;

static int tree_proc(ui_widget *w, int msg, void *arg);

// ---- Geometry ------------------------------------------------------------------

static int row_h(ui_widget *w)
{
    const tree *t = ui_widget_data(w);
    int fh = ui_font_height(w);
    return (t->icon_h > fh ? t->icon_h : fh) + 2;
}

static int visible_rows(ui_widget *w)
{
    int n = (w->h - 2 * BORDER) / row_h(w);
    return n < 1 ? 1 : n;
}

// The rows, rebuilt when stale; 0 when out of memory (nothing is drawn).
static int nrows(tree *t)
{
    int n = ui__tree_rows(&t->s);
    return n < 0 ? 0 : n;
}

// Where a level's column starts: the box is centered in it; the text starts
// one column further. Column 0 is left free for the lines of the top level,
// so level d's box is in column d + 1; a node's own connecting line runs in
// column d (its parent's box column).
static int indent_x(int depth)
{
    return BORDER + (depth + 1) * INDENT;
}

static int text_x(int depth)
{
    return indent_x(depth + 1) + PAD;
}

// The x of the dotted vertical line in column c (under that column's boxes).
static int line_x(int c)
{
    return BORDER + c * INDENT + (INDENT - BOX) / 2 + BOX / 2;
}

// Room an icon takes before the text.
static int icon_room(const tree *t)
{
    return t->icon_w > 0 ? t->icon_w + 3 : 0;
}

// The width rows are drawn in: inside the border, left of the scrollbar.
static int text_w(ui_widget *w, const tree *t)
{
    int tw = w->w - 2 * BORDER - (t->bar_shown ? UI_SCROLL_SIZE : 0);
    return tw < 0 ? 0 : tw;
}

static int top_max(ui_widget *w, tree *t)
{
    int n = nrows(t) - visible_rows(w);
    return n > 0 ? n : 0;
}

static void inv_text(ui_widget *w, const tree *t)
{
    ui_widget_invalidate_rect(w, BORDER, BORDER, text_w(w, t), w->h - 2 * BORDER);
}

static void inv_row(ui_widget *w, tree *t, int i)
{
    if (i < t->top || i >= t->top + visible_rows(w))
        return;
    int rh = row_h(w);
    ui_widget_invalidate_rect(w, BORDER, BORDER + (i - t->top) * rh, text_w(w, t), rh);
}

static void inv_node(ui_widget *w, tree *t, const ui_tree_node *n)
{
    if (n != NULL)
        inv_row(w, t, ui__tree_row_of(&t->s, n));
}

// Row i and every row below it: a branch opened or closed there.
static void inv_from(ui_widget *w, tree *t, int i)
{
    if (i < t->top) {
        inv_text(w, t);
        return;
    }
    int y = BORDER + (i - t->top) * row_h(w);
    if (y < w->h - BORDER)
        ui_widget_invalidate_rect(w, BORDER, y, text_w(w, t), w->h - BORDER - y);
}

// Show or hide the scrollbar and keep its range and the top row in line
// with the rows and the size.
static void layout(ui_widget *w, tree *t)
{
    if (t->bar == NULL)
        return;
    int vis = visible_rows(w), n = nrows(t);
    if (t->top > top_max(w, t)) {
        t->top = top_max(w, t);
        inv_text(w, t);
    }
    bool show = n > vis && w->h > 2 * BORDER && w->w > 2 * BORDER + UI_SCROLL_SIZE;
    int bx = w->w - BORDER - UI_SCROLL_SIZE, bh = w->h - 2 * BORDER;
    int cx, cy, cw, ch;
    ui_widget_rect(t->bar, &cx, &cy, &cw, &ch);
    if (show && (cx != bx || cy != BORDER || cw != UI_SCROLL_SIZE || ch != bh))
        ui_widget_move(t->bar, bx, BORDER, UI_SCROLL_SIZE, bh);
    if (show != t->bar_shown) {
        t->bar_shown = show;
        ui_widget_show(t->bar, show);
        ui_widget_invalidate_rect(w, BORDER, BORDER, w->w - 2 * BORDER, w->h - 2 * BORDER);
    }
    ui_scroll_set(t->bar, 0, n, vis, t->top);
}

// Scroll to row r (clamped).
static void set_top(ui_widget *w, tree *t, int r)
{
    int max = top_max(w, t);
    r = r < 0 ? 0 : r > max ? max : r;
    if (r == t->top)
        return;
    t->top = r;
    if (t->bar != NULL)
        ui_scroll_set_value(t->bar, r);
    inv_text(w, t);
}

static void ensure_visible(ui_widget *w, tree *t, int i)
{
    if (i < 0)
        return;
    int vis = visible_rows(w);
    if (i < t->top)
        set_top(w, t, i);
    else if (i >= t->top + vis)
        set_top(w, t, i - vis + 1);
}

// ---- The callback guard ----------------------------------------------------------

static bool reachable(const ui_tree_node *from, const ui_tree_node *n)
{
    for (int i = 0; i < from->nkids; i++)
        if (from->kids[i] == n || reachable(from->kids[i], n))
            return true;
    return false;
}

// After a callback: n is still in the tree. Only compares pointers (a
// removed node is freed memory), and only when something was removed.
static bool still_there(tree *t, const ui_tree_node *n, unsigned removals)
{
    return t->s.removals == removals || reachable(&t->s.root, n);
}

// ---- Drag and drop ---------------------------------------------------------------------

static void stop_hover(tree *t)
{
    if (t->hover_timer >= 0)
        ui_timer_cancel(t->hover_timer);
    t->hover_timer = -1;
    t->hover = NULL;
}

// Node n and its subtree are going away or out of sight (a node `keep`
// itself stays): forget the drop node and the hovered node inside it.
static void forget_in(ui_widget *w, tree *t, const ui_tree_node *n, bool keep_n)
{
    if (t->drop != NULL && ui__tree_contains(n, t->drop) && !(keep_n && t->drop == n)) {
        inv_node(w, t, t->drop);
        t->drop = NULL;
    }
    if (t->hover != NULL && ui__tree_contains(n, t->hover) && !(keep_n && t->hover == n))
        stop_hover(t);
}

// ---- Selection, opening and closing ---------------------------------------------------

static void set_sel(ui_widget *w, tree *t, ui_tree_node *n)
{
    if (n == t->sel)
        return;
    inv_node(w, t, t->sel);
    t->sel = n;
    inv_node(w, t, n);
}

// The user selects n: scrolled into view, UI_CHANGED when it changed.
static void select_user(ui_widget *w, tree *t, ui_tree_node *n)
{
    bool changed = n != t->sel;
    set_sel(w, t, n);
    ensure_visible(w, t, ui__tree_row_of(&t->s, n));
    if (changed)
        ui_emit(w, UI_CHANGED, NULL);
}

// The rows changed below n's row (or anywhere, n NULL).
static void rows_changed(ui_widget *w, tree *t, const ui_tree_node *n)
{
    int r = n != NULL ? ui__tree_row_of(&t->s, n) : -1;
    layout(w, t);
    if (r >= 0)
        inv_from(w, t, r);
    else
        inv_text(w, t);
}

// Open n. With no children yet but expandable, UI_EXPAND asks the program
// to add them first; still none after it: n becomes a leaf.
static void open_node(ui_widget *w, tree *t, ui_tree_node *n)
{
    if (n->expanded || !ui__tree_has_box(n))
        return;
    if (n->nkids == 0) {
        unsigned removals = t->s.removals;
        ui_emit(w, UI_EXPAND, n);
        if (!still_there(t, n, removals)) {
            rows_changed(w, t, NULL);
            return;
        }
        if (n->nkids == 0) {
            n->expandable = false;
            inv_node(w, t, n);
            return;
        }
    }
    ui__tree_set_expanded(&t->s, n, true);
    rows_changed(w, t, n);
}

// Close n. A selection inside moves to n (UI_CHANGED by the user). The
// user's close emits UI_COLLAPSE after it; the program's is silent.
static void close_node(ui_widget *w, tree *t, ui_tree_node *n, bool user)
{
    if (!n->expanded)
        return;
    bool moved = t->sel != NULL && t->sel != n && ui__tree_contains(n, t->sel);
    forget_in(w, t, n, true);
    ui__tree_set_expanded(&t->s, n, false);
    if (moved)
        t->sel = n;   // its rows are invalidated below
    rows_changed(w, t, n);
    if (!user)
        return;
    unsigned removals = t->s.removals;
    if (moved) {
        ui_emit(w, UI_CHANGED, NULL);
        if (!still_there(t, n, removals))
            return;
    }
    ui_emit(w, UI_COLLAPSE, n);
    rows_changed(w, t, still_there(t, n, removals) ? n : NULL);
}

static void toggle(ui_widget *w, tree *t, ui_tree_node *n)
{
    if (n->expanded)
        close_node(w, t, n, true);
    else
        open_node(w, t, n);
}

// ---- Painting -----------------------------------------------------------------------

static void paint_box(ui_widget *w, const ui_tree_node *n, int x, int y, int bg, int fg)
{
    ui_draw_rect(w, x, y, BOX, BOX, bg, true);
    ui_draw_rect(w, x, y, BOX, BOX, ui_color(UI_COLOR_EDGE), false);
    int mid = BOX / 2;
    ui_draw_line(w, x + 2, y + mid, x + BOX - 3, y + mid, fg);
    if (!n->expanded)
        ui_draw_line(w, x + mid, y + 2, x + mid, y + BOX - 3, fg);
}

static bool has_next(const ui_tree_node *n)
{
    return n->parent != NULL && ui__tree_index(n) + 1 < n->parent->nkids;
}

// The dotted lines of a row (node at depth d, row y ry, height rh): the
// node's own connector (down to the next sibling, if any), the horizontal
// to the box or text, and the continuing lines of the ancestors that have
// a next sibling. The box is painted over it afterwards.
static void paint_lines(ui_widget *w, const ui_tree_node *node, int d, int ry, int rh,
                        int right, bool box, int color)
{
    int mid = ry + rh / 2, lx = line_x(d);
    const ui_tree_node *a = node;
    for (int j = d - 1; j >= 0; j--) {
        a = a->parent;
        if (has_next(a) && line_x(j) < right)
            ui__draw_dots(w, line_x(j), ry, line_x(j), ry + rh - 1, color);
    }
    if (lx >= right)
        return;
    ui__draw_dots(w, lx, ry, lx, has_next(node) ? ry + rh - 1 : mid, color);
    int hx = (box ? indent_x(d) + (INDENT - BOX) / 2 : indent_x(d + 1)) - 1;
    ui__draw_dots(w, lx, mid, hx < right ? hx : right - 1, mid, color);
}

static void paint(ui_widget *w, tree *t, const ui_paint *p)
{
    bool en = ui_widget_enabled(w);
    int bg = ui_color(en ? UI_COLOR_FIELD : UI_COLOR_FACE);
    int fg = ui_color(en ? UI_COLOR_FIELD_TEXT : UI_COLOR_TEXT_DISABLED);
    int sel_bg = ui_color(en ? UI_COLOR_HIGHLIGHT : UI_COLOR_TEXT_DISABLED);
    int sel_fg = ui_color(en ? UI_COLOR_HIGHLIGHT_TEXT : UI_COLOR_FACE);
    int n = nrows(t), tw = text_w(w, t), rh = row_h(w), vis = visible_rows(w);
    int right = BORDER + tw;
    int x0 = p->x > BORDER ? p->x : BORDER, y0 = p->y > BORDER ? p->y : BORDER;
    int x1 = p->x + p->w < right ? p->x + p->w : right;
    int y1 = p->y + p->h < w->h - BORDER ? p->y + p->h : w->h - BORDER;
    if (x1 > x0 && y1 > y0)
        ui_draw_rect(w, x0, y0, x1 - x0, y1 - y0, bg, true);
    int focus_row = -1;
    for (int i = t->top; i < n && i < t->top + vis; i++) {
        int ry = BORDER + (i - t->top) * rh;
        if (ry + rh <= p->y || ry >= p->y + p->h)
            continue;
        const ui_tree_node *node = t->s.rows[i];
        int d = t->s.depth[i], bx = indent_x(d) + (INDENT - BOX) / 2;
        bool has_box = ui__tree_has_box(node);
        paint_lines(w, node, d, ry, rh, right, has_box, ui_color(UI_COLOR_EDGE));
        if (has_box && bx + BOX <= right)
            paint_box(w, node, bx, ry + (rh - BOX) / 2, bg, fg);
        int tx = indent_x(d + 1);
        if (tx >= right)
            continue;   // nested deeper than the widget is wide
        bool on = node == t->sel;
        if (on)
            ui_draw_rect(w, tx, ry, right - tx, rh, sel_bg, true);
        int room = icon_room(t);
        if (t->icon_w > 0 && node->icon >= 0 && text_x(d) < right)
            ui_draw_image(w, text_x(d), ry + (rh - t->icon_h) / 2, node->icon);
        ui__draw_cut(w, node->text, text_x(d) + room, ry + (rh - ui_font_height(w)) / 2,
                     right - tx - 2 * PAD - room, on ? sel_fg : fg);
    }
    if (t->drop != NULL) {   // the drop node: its icon and text in a 1 px outline
        int r = ui__tree_row_of(&t->s, t->drop);
        if (r >= t->top && r < t->top + vis) {
            int d = t->s.depth[r], ox = text_x(d) - 1;
            int ow = icon_room(t) + ui_text_width(w, t->drop->text) + 2;
            if (ox + ow > right)
                ow = right - ox;
            if (ow > 0)
                ui_draw_rect(w, ox, BORDER + (r - t->top) * rh, ow, rh, sel_bg, false);
        }
    }
    if (en && ui_widget_has_focus(w)) {
        int r = ui__tree_row_of(&t->s, t->sel);
        focus_row = r >= 0 ? r : n > 0 ? 0 : -1;
    }
    if (focus_row >= t->top && focus_row < t->top + vis) {
        int tx = indent_x(t->s.depth[focus_row] + 1);
        if (tx < right)
            ui_draw_focus(w, tx, BORDER + (focus_row - t->top) * rh, right - tx, rh);
    }
    ui_draw_bevel(w, 0, 0, w->w, w->h, true);
}

// ---- Mouse ----------------------------------------------------------------------------

// The row under (x, y) (widget coordinates), -1 when none.
static int row_at(ui_widget *w, tree *t, int x, int y)
{
    if (y < BORDER || x < BORDER || x >= BORDER + text_w(w, t))
        return -1;
    int r = t->top + (y - BORDER) / row_h(w);
    return r < nrows(t) && r < t->top + visible_rows(w) ? r : -1;
}

// x is on row r's box: its level's whole column, when it has one.
static bool on_box(tree *t, int r, int x)
{
    int d = t->s.depth[r];
    return ui__tree_has_box(t->s.rows[r]) && x >= indent_x(d) && x < indent_x(d + 1);
}

static int mouse_down(ui_widget *w, tree *t, const ui_mouse *m)
{
    if (m->button != UI_BUTTON_LEFT && m->button != UI_BUTTON_RIGHT)
        return 0;
    int r = row_at(w, t, m->x, m->y);
    if (r < 0)
        return 1;
    ui_tree_node *n = t->s.rows[r];
    if (m->button == UI_BUTTON_RIGHT) {   // select it; UI_MSG_CONTEXT follows
        select_user(w, t, n);
        return 1;
    }
    if (on_box(t, r, m->x)) {   // the second press of a double-click too
        toggle(w, t, n);
        return 1;
    }
    unsigned removals = t->s.removals;
    select_user(w, t, n);
    if (!m->double_click || !still_there(t, n, removals))
        return 1;
    // The first click selected it: the second toggles a branch and activates.
    if (ui__tree_has_box(n)) {
        toggle(w, t, n);
        if (!still_there(t, n, removals))
            return 1;
    }
    ui_emit(w, UI_ACTIVATE, NULL);
    return 1;
}

// UI_MSG_CONTEXT from the keyboard: at the selected row's bottom-left.
static void context_at_row(ui_widget *w, tree *t, ui_context *c)
{
    int r = ui__tree_row_of(&t->s, t->sel);
    if (!c->keyboard || r < t->top || r >= t->top + visible_rows(w))
        return;   // none or scrolled away: the widget's bottom-left
    c->x = indent_x(t->s.depth[r] + 1);
    c->y = BORDER + (r - t->top + 1) * row_h(w);
}

// ---- Keys -------------------------------------------------------------------------------

static int key_down(ui_widget *w, tree *t, const ui_key *k)
{
    if (k->mods != 0)
        return 0;
    if (k->hid == HID_ENTER || k->hid == HID_KP_ENTER)
        return ui_emit(w, UI_ACTIVATE, NULL) == 1;
    int n = nrows(t), cur = ui__tree_row_of(&t->s, t->sel);
    int vis = visible_rows(w), page = vis > 1 ? vis - 1 : 1;
    ui_tree_node *s = cur >= 0 ? t->sel : NULL;
    int to;
    switch (k->hid) {
    case HID_UP: to = cur < 0 ? n - 1 : cur - 1; break;
    case HID_DOWN: to = cur < 0 ? 0 : cur + 1; break;
    case HID_PGUP: to = cur < 0 ? n - 1 : cur - page; break;
    case HID_PGDN: to = cur < 0 ? 0 : cur + page; break;
    case HID_HOME: to = 0; break;
    case HID_END: to = n - 1; break;
    case HID_RIGHT:
        if (s != NULL && !s->expanded)
            open_node(w, t, s);
        else if (s != NULL && s->nkids > 0)
            select_user(w, t, s->kids[0]);
        return 1;
    case HID_LEFT:
        if (s != NULL && s->expanded)
            close_node(w, t, s, true);
        else if (s != NULL && s->parent != &t->s.root)
            select_user(w, t, s->parent);
        return 1;
    case HID_KP_PLUS:
        if (s != NULL)
            open_node(w, t, s);
        return 1;
    case HID_KP_MINUS:
        if (s != NULL)
            close_node(w, t, s, true);
        return 1;
    default: return 0;
    }
    if (n == 0)
        return 1;
    to = to < 0 ? 0 : to >= n ? n - 1 : to;
    select_user(w, t, t->s.rows[to]);
    return 1;
}

// ---- The proc ---------------------------------------------------------------------------

static void bar_changed(ui_widget *bar, int event, void *arg, void *user)
{
    ui_widget *w = user;
    tree *t = ui_widget_data(w);
    (void)event;
    (void)arg;
    t->top = ui_scroll_value(bar);
    inv_text(w, t);
}

static void hover_fired(int id, void *user)
{
    (void)id;
    ui_widget *w = user;
    tree *t = ui_widget_data(w);
    ui_tree_node *n = t->hover;
    t->hover_timer = -1;   // it was a one-shot
    stop_hover(t);
    if (n != NULL && !w->dying)
        open_node(w, t, n);
}

// A drag hovers at x, y, or left (ui_drag.c): a collapsed node that can
// open does so after EXPAND_MS over the same one.
static void drag_hover(ui_widget *w, tree *t, const ui_drag_hover *h)
{
    int r = h->leave ? -1 : row_at(w, t, h->x, h->y);
    ui_tree_node *n = r >= 0 ? t->s.rows[r] : NULL;
    if (n != NULL && (n->expanded || !ui__tree_has_box(n)))
        n = NULL;
    if (n == t->hover)
        return;
    stop_hover(t);
    if (n == NULL)
        return;
    t->hover_timer = ui_timer(EXPAND_MS, false, hover_fired, w);
    if (t->hover_timer >= 0)
        t->hover = n;
}

// The edge bands scroll during a drag over this tree (ui_drag.c).
static int drag_scroll(ui_widget *w, tree *t, ui_drag_scroll *s)
{
    if (s->step) {
        set_top(w, t, t->top + s->dir);
        return 1;
    }
    int rh = row_h(w);
    s->dir = 0;
    if (s->y < BORDER + rh && t->top > 0)
        s->dir = -1;
    else if (s->y >= w->h - BORDER - rh && t->top < top_max(w, t))
        s->dir = 1;
    return 1;
}

static int tree_proc(ui_widget *w, int msg, void *arg)
{
    tree *t = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_CREATE:
        ui__tree_init(&t->s);
        t->hover_timer = -1;
        return 1;
    case UI_MSG_DRAG_SCROLL:
        return drag_scroll(w, t, arg);
    case UI_MSG_DRAG_HOVER:
        drag_hover(w, t, arg);
        return 1;
    case UI_MSG_FIT: {
        ui_size *s = arg;
        s->w = FIT_CELLS * ui_text_width(w, "0") + 2 * BORDER + UI_SCROLL_SIZE;
        s->h = FIT_ROWS * row_h(w) + 2 * BORDER;
        return 1;
    }
    case UI_MSG_RESIZE:
        layout(w, t);
        return 1;
    case UI_MSG_PAINT:
        paint(w, t, arg);
        return 1;
    case UI_MSG_MOUSE_DOWN:
        return mouse_down(w, t, arg);
    case UI_MSG_MOUSE_MOVE:
        return 1;
    case UI_MSG_MOUSE_UP:
        return ((ui_mouse *)arg)->button == UI_BUTTON_LEFT;
    case UI_MSG_WHEEL:
        set_top(w, t, t->top - ((ui_mouse *)arg)->wheel * WHEEL_ROWS);
        return 1;
    case UI_MSG_KEY_DOWN:
        return key_down(w, t, arg);
    case UI_MSG_CONTEXT:
        context_at_row(w, t, arg);
        return ui_default_proc(w, msg, arg);
    case UI_MSG_DESTROY:
        stop_hover(t);
        ui__tree_free(&t->s);
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

// ---- The program's calls -------------------------------------------------------------

ui_widget *ui_tree_new(ui_widget *parent, int x, int y, int w, int h)
{
    ui_widget *n = ui_widget_new(parent, tree_proc, x, y, w, h, sizeof(tree));
    if (n == NULL)
        return NULL;
    tree *t = ui_widget_data(n);
    n->flags = UI_FOCUSABLE;
    n->auto_w = w == 0;
    n->auto_h = h == 0;
    ui__refit(n);
    t->bar = ui_scroll_new(n, n->w - BORDER - UI_SCROLL_SIZE, BORDER, UI_SCROLL_SIZE,
                           n->h > 2 * BORDER ? n->h - 2 * BORDER : 1, true);
    if (t->bar == NULL) {
        ui_widget_destroy(n);
        return NULL;
    }
    ui_on(t->bar, UI_CHANGED, bar_changed, n);
    ui_widget_show(t->bar, false);
    layout(n, t);
    return n;
}

// w's state, NULL after logging when w is not a tree view.
static tree *tree_of(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return NULL;
    if (w->proc != tree_proc) {
        ui__fail(fn, EINVAL, "not a tree view");
        return NULL;
    }
    return ui_widget_data(w);
}

// n is a node of t (NULL refused): false after logging.
static bool node_ok(tree *t, const ui_tree_node *n, const char *fn)
{
    if (ui__tree_owned(&t->s, n) && n != &t->s.root)
        return true;
    ui__fail(fn, EINVAL, "node %p is not this tree's", (const void *)n);
    return false;
}

// A parent argument: NULL is the top level (the hidden root).
static ui_tree_node *parent_arg(tree *t, ui_tree_node *n, const char *fn)
{
    if (n == NULL)
        return &t->s.root;
    return node_ok(t, n, fn) ? n : NULL;
}

ui_tree_node *ui_tree_insert(ui_widget *w, ui_tree_node *parent, int index, const char *utf8,
                             intptr_t data)
{
    tree *t = tree_of(w, "ui_tree_insert");
    ui_tree_node *p = t != NULL ? parent_arg(t, parent, "ui_tree_insert") : NULL;
    if (p == NULL)
        return NULL;
    ui_tree_node *n;
    int err = ui__tree_insert(&t->s, p == &t->s.root ? NULL : p, index, utf8, data, &n);
    if (err != 0) {
        ui__fail("ui_tree_insert", err, "child %d of %d: %s", index, p->nkids,
                 err == ENOMEM ? "out of memory" : "bad index or text (NULL, invalid UTF-8)");
        return NULL;
    }
    rows_changed(w, t, p == &t->s.root ? NULL : p);
    return n;
}

ui_tree_node *ui_tree_add(ui_widget *w, ui_tree_node *parent, const char *utf8, intptr_t data)
{
    tree *t = tree_of(w, "ui_tree_add");
    ui_tree_node *p = t != NULL ? parent_arg(t, parent, "ui_tree_add") : NULL;
    return p != NULL ? ui_tree_insert(w, parent, p->nkids, utf8, data) : NULL;
}

int ui_tree_remove(ui_widget *w, ui_tree_node *n)
{
    tree *t = tree_of(w, "ui_tree_remove");
    if (t == NULL || !node_ok(t, n, "ui_tree_remove"))
        return -1;
    if (t->sel != NULL && ui__tree_contains(n, t->sel))
        t->sel = ui__tree_after_remove(n);
    ui_tree_node *p = n->parent == &t->s.root ? NULL : n->parent;
    forget_in(w, t, n, false);
    ui__tree_remove(&t->s, n);
    rows_changed(w, t, p);
    return 0;
}

int ui_tree_remove_children(ui_widget *w, ui_tree_node *n)
{
    tree *t = tree_of(w, "ui_tree_remove_children");
    ui_tree_node *p = t != NULL ? parent_arg(t, n, "ui_tree_remove_children") : NULL;
    if (p == NULL)
        return -1;
    if (t->sel != NULL && t->sel != p && ui__tree_contains(p, t->sel))
        t->sel = p == &t->s.root ? NULL : p;
    forget_in(w, t, p, true);
    ui__tree_remove_children(&t->s, n);
    if (n == NULL)
        t->top = 0;
    rows_changed(w, t, n);
    return 0;
}

ui_tree_node *ui_tree_parent(ui_widget *w, ui_tree_node *n)
{
    tree *t = tree_of(w, "ui_tree_parent");
    if (t == NULL || !node_ok(t, n, "ui_tree_parent"))
        return NULL;
    return n->parent == &t->s.root ? NULL : n->parent;
}

int ui_tree_child_count(ui_widget *w, ui_tree_node *n)
{
    tree *t = tree_of(w, "ui_tree_child_count");
    ui_tree_node *p = t != NULL ? parent_arg(t, n, "ui_tree_child_count") : NULL;
    return p != NULL ? p->nkids : -1;
}

ui_tree_node *ui_tree_child(ui_widget *w, ui_tree_node *n, int index)
{
    tree *t = tree_of(w, "ui_tree_child");
    ui_tree_node *p = t != NULL ? parent_arg(t, n, "ui_tree_child") : NULL;
    if (p == NULL)
        return NULL;
    if (index < 0 || index >= p->nkids) {
        ui__fail("ui_tree_child", EINVAL, "child %d of %d", index, p->nkids);
        return NULL;
    }
    return p->kids[index];
}

const char *ui_tree_text(ui_widget *w, ui_tree_node *n)
{
    tree *t = tree_of(w, "ui_tree_text");
    return t != NULL && node_ok(t, n, "ui_tree_text") ? n->text : NULL;
}

intptr_t ui_tree_data(ui_widget *w, ui_tree_node *n)
{
    tree *t = tree_of(w, "ui_tree_data");
    return t != NULL && node_ok(t, n, "ui_tree_data") ? n->data : 0;
}

int ui_tree_set_text(ui_widget *w, ui_tree_node *n, const char *utf8)
{
    tree *t = tree_of(w, "ui_tree_set_text");
    if (t == NULL || !node_ok(t, n, "ui_tree_set_text"))
        return -1;
    int err = ui__tree_set_text(&t->s, n, utf8);
    if (err != 0)
        return ui__fail("ui_tree_set_text", err, "%s",
                        err == ENOMEM ? "out of memory" : "bad text (NULL, invalid UTF-8)");
    inv_node(w, t, n);
    return 0;
}

int ui_tree_set_data(ui_widget *w, ui_tree_node *n, intptr_t data)
{
    tree *t = tree_of(w, "ui_tree_set_data");
    if (t == NULL || !node_ok(t, n, "ui_tree_set_data"))
        return -1;
    n->data = data;
    return 0;
}

int ui_tree_set_expandable(ui_widget *w, ui_tree_node *n, bool on)
{
    tree *t = tree_of(w, "ui_tree_set_expandable");
    if (t == NULL || !node_ok(t, n, "ui_tree_set_expandable"))
        return -1;
    n->expandable = on;
    inv_node(w, t, n);
    return 0;
}

int ui_tree_set_icon(ui_widget *w, ui_tree_node *n, int slot)
{
    tree *t = tree_of(w, "ui_tree_set_icon");
    if (t == NULL || !node_ok(t, n, "ui_tree_set_icon"))
        return -1;
    if (slot < -1 || slot > 1023)
        return ui__fail("ui_tree_set_icon", EINVAL, "slot %d: not -1 or 0-1023", slot);
    n->icon = slot;
    inv_node(w, t, n);
    return 0;
}

int ui_tree_set_icon_size(ui_widget *w, int icon_w, int icon_h)
{
    tree *t = tree_of(w, "ui_tree_set_icon_size");
    if (t == NULL)
        return -1;
    if (icon_w < 0 || icon_h < 0 || icon_w > 64 || icon_h > 64 || (icon_w == 0) != (icon_h == 0))
        return ui__fail("ui_tree_set_icon_size", EINVAL,
                        "%dx%d: both 0, or both 1-64", icon_w, icon_h);
    t->icon_w = icon_w;
    t->icon_h = icon_h;
    rows_changed(w, t, NULL);
    return 0;
}

int ui_tree_expand(ui_widget *w, ui_tree_node *n, bool open)
{
    tree *t = tree_of(w, "ui_tree_expand");
    if (t == NULL || !node_ok(t, n, "ui_tree_expand"))
        return -1;
    if (open)
        open_node(w, t, n);
    else
        close_node(w, t, n, false);
    return 0;
}

bool ui_tree_is_expanded(ui_widget *w, ui_tree_node *n)
{
    tree *t = tree_of(w, "ui_tree_is_expanded");
    return t != NULL && node_ok(t, n, "ui_tree_is_expanded") && n->expanded;
}

ui_tree_node *ui_tree_selected(ui_widget *w)
{
    tree *t = tree_of(w, "ui_tree_selected");
    return t != NULL ? t->sel : NULL;
}

int ui_tree_select(ui_widget *w, ui_tree_node *n)
{
    tree *t = tree_of(w, "ui_tree_select");
    if (t == NULL || (n != NULL && !node_ok(t, n, "ui_tree_select")))
        return -1;
    set_sel(w, t, n);
    return 0;
}

int ui_tree_show(ui_widget *w, ui_tree_node *n)
{
    tree *t = tree_of(w, "ui_tree_show");
    if (t == NULL || !node_ok(t, n, "ui_tree_show"))
        return -1;
    // Open the closed ancestors from the top down; a callback may remove n.
    unsigned removals = t->s.removals;
    for (;;) {
        ui_tree_node *closed = NULL;
        for (ui_tree_node *p = n->parent; p != &t->s.root; p = p->parent)
            if (!p->expanded)
                closed = p;
        if (closed == NULL)
            break;
        open_node(w, t, closed);
        if (!still_there(t, n, removals))
            return 0;
        if (!closed->expanded)
            break;   // not reached: it has n below it
    }
    ensure_visible(w, t, ui__tree_row_of(&t->s, n));
    return 0;
}

ui_tree_node *ui_tree_node_at(ui_widget *w, int x, int y)
{
    tree *t = tree_of(w, "ui_tree_node_at");
    if (t == NULL)
        return NULL;
    int r = row_at(w, t, x, y);
    errno = 0;
    return r >= 0 ? t->s.rows[r] : NULL;
}

int ui_tree_set_drop_node(ui_widget *w, ui_tree_node *n)
{
    tree *t = tree_of(w, "ui_tree_set_drop_node");
    if (t == NULL || (n != NULL && !node_ok(t, n, "ui_tree_set_drop_node")))
        return -1;
    if (n != t->drop) {
        inv_node(w, t, t->drop);
        t->drop = n;
        inv_node(w, t, n);
    }
    return 0;
}
