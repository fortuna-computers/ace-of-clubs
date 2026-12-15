// Tab strip (task 9.5a): a row of tabs with text, data, a modified dot and an
// optional close box; two arrows scroll it when the tabs don't all fit. It
// only draws and reports: the program shows and hides its own pages. Not
// focusable.
#include "ui_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define PAD 6             // inside a tab, left and right of its content
#define DOT_W 10          // the modified dot and the space after it
#define GAP 4             // between the text and the close box
#define X_SIZE 9          // the close box
#define ARROW_W 12        // one scroll arrow button
#define MIN_CELLS 6
#define MAX_CELLS 24
#define V_PAD 6           // the strip's height is a cell plus this

typedef struct {
    char *text;
    intptr_t data;
    bool modified, closable;
} tab;

typedef struct {
    tab *v;
    int n, cap;
    int sel;              // -1: none
    int first;            // the first tab shown
} tabs;

static int tabs_proc(ui_widget *w, int msg, void *arg);

// ---- Geometry ------------------------------------------------------------------

int ui__tabs_width(int cell_w, int text_cells, bool modified, bool closable)
{
    int tw = 2 * PAD + text_cells * cell_w + (modified ? DOT_W : 0) + (closable ? GAP + X_SIZE : 0);
    if (tw < MIN_CELLS * cell_w)
        tw = MIN_CELLS * cell_w;
    if (tw > MAX_CELLS * cell_w)
        tw = MAX_CELLS * cell_w;
    return tw;
}

static int cell_w(ui_widget *w)
{
    int cw = ui_text_width(w, "0");
    return cw > 0 ? cw : 1;
}

static int tab_w(ui_widget *w, const tabs *t, int i)
{
    const tab *k = &t->v[i];
    return ui__tabs_width(cell_w(w), (int)ui__utf8_count(k->text), k->modified, k->closable);
}

static int total_w(ui_widget *w, const tabs *t)
{
    int sum = 0;
    for (int i = 0; i < t->n; i++)
        sum += tab_w(w, t, i);
    return sum;
}

static bool overflow(ui_widget *w, const tabs *t)
{
    return total_w(w, t) > w->w;
}

// The width the tabs are drawn in: all of it, or less the two arrows.
static int area_w(ui_widget *w, const tabs *t)
{
    return overflow(w, t) ? w->w - 2 * ARROW_W : w->w;
}

// Width of tabs a..b-1.
static int span_w(ui_widget *w, const tabs *t, int a, int b)
{
    int sum = 0;
    for (int i = a; i < b; i++)
        sum += tab_w(w, t, i);
    return sum;
}

// The last tab is fully shown when `first` is the strip's furthest scroll.
static bool last_shown(ui_widget *w, const tabs *t)
{
    return span_w(w, t, t->first, t->n) <= area_w(w, t);
}

// `first` in range, and the selected tab fully visible when it can be.
static void fix_first(ui_widget *w, tabs *t)
{
    if (!overflow(w, t) || t->n == 0) {
        t->first = 0;
        return;
    }
    int area = area_w(w, t);
    if (t->first < 0)
        t->first = 0;
    // No empty room after the last tab while earlier ones are hidden.
    while (t->first > 0 && span_w(w, t, t->first - 1, t->n) <= area)
        t->first--;
    if (t->first >= t->n)
        t->first = t->n - 1;
    if (t->sel >= 0) {
        if (t->sel < t->first)
            t->first = t->sel;
        while (t->first < t->sel && span_w(w, t, t->first, t->sel + 1) > area)
            t->first++;
    }
}

// The tab at x (strip coordinates), -1 when none; *left is its left edge.
static int tab_at(ui_widget *w, const tabs *t, int x, int *left)
{
    int area = area_w(w, t), px = 0;
    for (int i = t->first; i < t->n && px < area; i++) {
        int tw = tab_w(w, t, i);
        if (x >= px && x < px + tw && x < area) {
            if (left != NULL)
                *left = px;
            return i;
        }
        px += tw;
    }
    return -1;
}

// ---- Paint ---------------------------------------------------------------------------

static void draw_arrow(ui_widget *w, int x, int h, bool left, bool on)
{
    ui_draw_bevel(w, x, 2, ARROW_W, h - 3, false);
    int cx = x + ARROW_W / 2, cy = 2 + (h - 3) / 2;
    int pts[3][2];
    if (left) {
        pts[0][0] = cx + 2, pts[0][1] = cy - 4;
        pts[1][0] = cx + 2, pts[1][1] = cy + 4;
        pts[2][0] = cx - 2, pts[2][1] = cy;
    } else {
        pts[0][0] = cx - 2, pts[0][1] = cy - 4;
        pts[1][0] = cx - 2, pts[1][1] = cy + 4;
        pts[2][0] = cx + 2, pts[2][1] = cy;
    }
    ui__draw_polygon(w, (const int (*)[2])pts, 3, ui_color(on ? UI_COLOR_TEXT : UI_COLOR_TEXT_DISABLED), true);
}

static void draw_x(ui_widget *w, int x, int y, int color)
{
    ui_draw_rect(w, x, y, X_SIZE, X_SIZE, color, false);
    ui_draw_line(w, x + 2, y + 2, x + X_SIZE - 3, y + X_SIZE - 3, color);
    ui_draw_line(w, x + 2, y + X_SIZE - 3, x + X_SIZE - 3, y + 2, color);
}

static void draw_tab(ui_widget *w, const tabs *t, int i, int x, int tw, bool en)
{
    const tab *k = &t->v[i];
    bool sel = i == t->sel;
    int h = w->h, top = sel ? 0 : 2;
    int face = ui_color(UI_COLOR_FACE), light = ui_color(UI_COLOR_BEVEL_LIGHT);
    int dark = ui_color(UI_COLOR_BEVEL_DARK), fg = ui_color(en ? UI_COLOR_TEXT : UI_COLOR_TEXT_DISABLED);
    ui_draw_rect(w, x, top, tw, h - top, face, true);
    ui_draw_line(w, x, top, x + tw - 2, top, light);
    ui_draw_line(w, x, top, x, h - 1, light);
    ui_draw_line(w, x + tw - 1, top, x + tw - 1, h - 1, dark);
    int ty = top + (h - top - ui_font_height(w)) / 2;
    int tx = x + PAD;
    if (k->modified) {
        ui_draw_circle(w, tx + 2, ty + ui_font_height(w) / 2, 2, ui_color(UI_COLOR_HIGHLIGHT), true);
        tx += DOT_W;
    }
    int room = tw - 2 * PAD - (k->modified ? DOT_W : 0) - (k->closable ? GAP + X_SIZE : 0);
    ui__draw_cut(w, k->text, tx, ty, room, fg);
    if (k->closable)
        draw_x(w, x + tw - PAD - X_SIZE, top + (h - top - X_SIZE) / 2, fg);
}

static void paint(ui_widget *w, const tabs *t)
{
    bool en = ui_widget_enabled(w);
    int h = w->h, area = area_w(w, t);
    ui_draw_rect(w, 0, 0, w->w, h, ui_color(UI_COLOR_FACE), true);
    ui_draw_line(w, 0, h - 1, w->w - 1, h - 1, ui_color(UI_COLOR_EDGE));
    ui_draw_clip(w, 0, 0, area, h);
    int px = 0;
    for (int i = t->first; i < t->n && px < area; i++) {
        int tw = tab_w(w, t, i);
        draw_tab(w, t, i, px, tw, en);
        px += tw;
    }
    ui_draw_clip(w, 0, 0, w->w, h);
    if (overflow(w, t)) {
        draw_arrow(w, w->w - 2 * ARROW_W, h, true, en && t->first > 0);
        draw_arrow(w, w->w - ARROW_W, h, false, en && !last_shown(w, t));
    }
}

// ---- Input ---------------------------------------------------------------------------

static void scroll_by(ui_widget *w, tabs *t, int d)
{
    int old = t->first;
    if (d < 0 && t->first > 0)
        t->first--;
    else if (d > 0 && !last_shown(w, t))
        t->first++;
    if (t->first != old)
        ui_widget_invalidate(w);
}

static int mouse_down(ui_widget *w, tabs *t, const ui_mouse *m)
{
    if (m->button != UI_BUTTON_LEFT && m->button != UI_BUTTON_MIDDLE)
        return 0;
    if (overflow(w, t) && m->x >= w->w - 2 * ARROW_W) {
        if (m->button == UI_BUTTON_LEFT)
            scroll_by(w, t, m->x < w->w - ARROW_W ? -1 : 1);
        return 1;
    }
    int left = 0, i = tab_at(w, t, m->x, &left);
    if (i < 0)
        return 1;
    int tw = tab_w(w, t, i);
    if (m->button == UI_BUTTON_MIDDLE) {
        if (t->v[i].closable) {
            int idx = i;
            ui_emit(w, UI_TAB_CLOSE, &idx);
        }
        return 1;
    }
    if (t->v[i].closable && m->x >= left + tw - PAD - X_SIZE - 2 && m->x < left + tw - PAD + 2) {
        int idx = i;
        ui_emit(w, UI_TAB_CLOSE, &idx);
        return 1;
    }
    if (i != t->sel) {
        t->sel = i;
        fix_first(w, t);
        ui_widget_invalidate(w);
        ui_emit(w, UI_CHANGED, NULL);   // last: the callback may change the strip
    }
    return 1;
}

static int tabs_proc(ui_widget *w, int msg, void *arg)
{
    tabs *t = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_CREATE:
        *t = (tabs){ .sel = -1 };
        return 1;
    case UI_MSG_DESTROY:
        for (int i = 0; i < t->n; i++)
            free(t->v[i].text);
        free(t->v);
        t->v = NULL;
        t->n = 0;
        return 1;
    case UI_MSG_PAINT:
        paint(w, t);
        return 1;
    case UI_MSG_MOUSE_DOWN:
        return mouse_down(w, t, arg);
    case UI_MSG_MOUSE_UP:
    case UI_MSG_MOUSE_MOVE:
        return 1;
    case UI_MSG_WHEEL:
        if (!overflow(w, t))
            return 0;
        scroll_by(w, t, ((ui_mouse *)arg)->wheel > 0 ? -1 : 1);
        return 1;
    case UI_MSG_RESIZE:
    case UI_MSG_THEME:
        fix_first(w, t);
        ui_widget_invalidate(w);
        return ui_default_proc(w, msg, arg);
    }
    return ui_default_proc(w, msg, arg);
}

// ---- The program's calls ------------------------------------------------------------

static tabs *get(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return NULL;
    if (w->proc != tabs_proc) {
        ui__fail(fn, EINVAL, "not a tab strip");
        return NULL;
    }
    return ui_widget_data(w);
}

static tabs *get_at(ui_widget *w, int index, const char *fn)
{
    tabs *t = get(w, fn);
    if (t != NULL && (index < 0 || index >= t->n)) {
        ui__fail(fn, EINVAL, "tab %d of %d", index, t->n);
        return NULL;
    }
    return t;
}

int ui_tabs_height(int font)
{
    int cw, ch;
    if (!ui__font_cell(font, &cw, &ch))
        return ui__fail("ui_tabs_height", EINVAL, "font %d: only the built-in fonts 0-4", font);
    return ch + V_PAD;
}

ui_widget *ui_tabs_new(ui_widget *parent, int x, int y, int w)
{
    if (!ui__alive(parent, "ui_tabs_new"))
        return NULL;
    if (w < 0) {
        ui__fail("ui_tabs_new", EINVAL, "width %d", w);
        return NULL;
    }
    int h = ui_tabs_height(0);
    return ui_widget_new(parent, tabs_proc, x, y, w > 0 ? w : parent->w, h, sizeof(tabs));
}

int ui_tabs_insert(ui_widget *w, int index, const char *utf8, intptr_t data)
{
    tabs *t = get(w, "ui_tabs_insert");
    if (t == NULL)
        return -1;
    if (index < 0 || index > t->n)
        return ui__fail("ui_tabs_insert", EINVAL, "index %d of %d", index, t->n);
    if (utf8 == NULL || !ui__utf8_valid(utf8))
        return ui__fail("ui_tabs_insert", EINVAL, "text is not valid UTF-8");
    char *copy = strdup(utf8);
    if (copy == NULL)
        return ui__fail("ui_tabs_insert", ENOMEM, "out of memory");
    if (t->n == t->cap) {
        int cap = t->cap ? t->cap * 2 : 8;
        tab *v = realloc(t->v, (size_t)cap * sizeof *v);
        if (v == NULL) {
            free(copy);
            return ui__fail("ui_tabs_insert", ENOMEM, "out of memory");
        }
        t->v = v;
        t->cap = cap;
    }
    memmove(&t->v[index + 1], &t->v[index], (size_t)(t->n - index) * sizeof *t->v);
    t->v[index] = (tab){ .text = copy, .data = data };
    t->n++;
    if (t->sel < 0)
        t->sel = 0;
    else if (index <= t->sel)
        t->sel++;   // the selection stays on its tab
    fix_first(w, t);
    ui_widget_invalidate(w);
    return index;
}

int ui_tabs_add(ui_widget *w, const char *utf8, intptr_t data)
{
    tabs *t = get(w, "ui_tabs_add");
    return t == NULL ? -1 : ui_tabs_insert(w, t->n, utf8, data);
}

int ui_tabs_remove(ui_widget *w, int index)
{
    tabs *t = get_at(w, index, "ui_tabs_remove");
    if (t == NULL)
        return -1;
    free(t->v[index].text);
    memmove(&t->v[index], &t->v[index + 1], (size_t)(t->n - index - 1) * sizeof *t->v);
    t->n--;
    if (t->n == 0)
        t->sel = -1;
    else if (index < t->sel)
        t->sel--;
    else if (index == t->sel && t->sel >= t->n)
        t->sel = t->n - 1;   // the last one went: the previous
    fix_first(w, t);
    ui_widget_invalidate(w);
    return 0;
}

int ui_tabs_count(ui_widget *w)
{
    tabs *t = get(w, "ui_tabs_count");
    return t == NULL ? -1 : t->n;
}

int ui_tabs_selected(ui_widget *w)
{
    tabs *t = get(w, "ui_tabs_selected");
    return t == NULL ? -1 : t->sel;
}

int ui_tabs_select(ui_widget *w, int index)
{
    tabs *t = get_at(w, index, "ui_tabs_select");
    if (t == NULL)
        return -1;
    t->sel = index;
    fix_first(w, t);
    ui_widget_invalidate(w);
    return 0;
}

int ui_tabs_find(ui_widget *w, intptr_t data)
{
    tabs *t = get(w, "ui_tabs_find");
    if (t == NULL)
        return -1;
    for (int i = 0; i < t->n; i++)
        if (t->v[i].data == data)
            return i;
    return -1;
}

const char *ui_tabs_text(ui_widget *w, int index)
{
    tabs *t = get_at(w, index, "ui_tabs_text");
    return t == NULL ? NULL : t->v[index].text;
}

intptr_t ui_tabs_data(ui_widget *w, int index)
{
    tabs *t = get_at(w, index, "ui_tabs_data");
    return t == NULL ? 0 : t->v[index].data;
}

int ui_tabs_set_text(ui_widget *w, int index, const char *utf8)
{
    tabs *t = get_at(w, index, "ui_tabs_set_text");
    if (t == NULL)
        return -1;
    if (utf8 == NULL || !ui__utf8_valid(utf8))
        return ui__fail("ui_tabs_set_text", EINVAL, "text is not valid UTF-8");
    char *copy = strdup(utf8);
    if (copy == NULL)
        return ui__fail("ui_tabs_set_text", ENOMEM, "out of memory");
    free(t->v[index].text);
    t->v[index].text = copy;
    fix_first(w, t);
    ui_widget_invalidate(w);
    return 0;
}

int ui_tabs_set_modified(ui_widget *w, int index, bool on)
{
    tabs *t = get_at(w, index, "ui_tabs_set_modified");
    if (t == NULL)
        return -1;
    t->v[index].modified = on;
    fix_first(w, t);
    ui_widget_invalidate(w);
    return 0;
}

int ui_tabs_set_closable(ui_widget *w, int index, bool on)
{
    tabs *t = get_at(w, index, "ui_tabs_set_closable");
    if (t == NULL)
        return -1;
    t->v[index].closable = on;
    fix_first(w, t);
    ui_widget_invalidate(w);
    return 0;
}
