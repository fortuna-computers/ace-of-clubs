#include "zscreen.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "ui_font.h"
#include "ui_hid.h"

typedef struct {
    zt *t;
    zg *g;
    ui_widget *bar;
    int cw, ch;             // the font's cell; ch is a row's pitch: the font's height plus spacing
    int margin;             // px around the text (the theme's)
    int fg, bg, sel_fg, sel_bg;   // the default text, background and selection colors
    int bold_color, italic_color; // -1: the real style (overstrike, slant)
    int rows, cols;         // the whole screen, and the lower window's width in cells
    int upper;              // rows asked for the upper window
    int top;                // the first wrapped line shown in the lower window
    bool follow;            // the view sticks to the bottom
    zs_pen last_pen;        // the pen of the last text: the input line's
    zs_pen lower_pen;       // from the last clear: its background fills the lower window
    int w, h;               // the widget's size in pixels
    int spacing;            // extra px under every row (the theme's)
    zs_key_cb key_cb;
    void *key_user;
    bool drag;              // the left button is down and selecting
    zt_pos anchor;          // where the drag began
    bool caret_on;          // the caret is in its visible half
    int caret_timer;        // the blink timer's id; 0: none
    uint32_t *sig;          // zt_line_sig of each lower row as last asked to paint (18.9.2)
    int sig_rows;           // its length; 0: none, the next refresh repaints everything
    int sig_top, sig_upper; // the layout those hashes belong to
} zs_data;

#define WHEEL_LINES 3
#define BLINK_MS 500        // the same period as the text field's caret
#define CARET_H 2           // the caret is an underline this high

static zs_data *data(ui_widget *z)
{
    if (z == NULL) {
        errno = EINVAL;
        return NULL;
    }
    return ui_widget_data(z);
}

// The rows the upper window really covers.
static int upper_rows(const zs_data *d)
{
    return d->upper < d->rows ? d->upper : d->rows;
}

static int lower_rows(const zs_data *d)
{
    return d->rows - upper_rows(d);
}

// The largest top: the last line at the bottom, but never above the start of the screen
// (after a clear, text begins at the top of the lower window and history lies above).
static int max_top(const zs_data *d)
{
    int m = zt_lines(d->t) - lower_rows(d);
    int mark = zt_mark(d->t);
    if (m < mark)
        m = mark;
    return m < 0 ? 0 : m;
}

static void invalidate_lower(ui_widget *z, const zs_data *d)
{
    int y = d->margin + upper_rows(d) * d->ch;
    ui_widget_invalidate_rect(z, 0, y, d->w, d->h - y);
}

// Repaints the lower window's rows that show something different from the last time, so a
// typed key repaints one row, not the whole story (app windows are single-buffered: a full
// repaint flickers). A moved view, a new row count or a moved upper window repaints it all.
static void refresh_rows(ui_widget *z, zs_data *d)
{
    int lrows = lower_rows(d), urows = upper_rows(d);
    bool same = d->sig != NULL && d->sig_rows == lrows && d->sig_top == d->top && d->sig_upper == urows;
    if (!same) {
        uint32_t *n = realloc(d->sig, (size_t)(lrows > 0 ? lrows : 1) * sizeof *n);
        if (n == NULL) {
            d->sig_rows = 0;                // d->sig is still valid memory; just forget it
            invalidate_lower(z, d);
            return;
        }
        d->sig = n;
        for (int i = 0; i < lrows; i++)
            d->sig[i] = zt_line_sig(d->t, d->top + i);
        d->sig_rows = lrows;
        d->sig_top = d->top;
        d->sig_upper = urows;
        invalidate_lower(z, d);
        return;
    }
    for (int i = 0; i < lrows; i++) {
        uint32_t h = zt_line_sig(d->t, d->top + i);
        if (h == d->sig[i])
            continue;
        d->sig[i] = h;
        ui_widget_invalidate_rect(z, 0, d->margin + (urows + i) * d->ch, d->w, d->ch);
    }
}

// Keeps top valid, follows the bottom when asked, and tells the scrollbar.
static void sync(ui_widget *z, zs_data *d)
{
    d->top -= zt_take_dropped(d->t);
    int m = max_top(d);
    if (d->follow || d->top > m)
        d->top = m;
    if (d->top < 0)
        d->top = 0;
    int lrows = lower_rows(d);
    ui_scroll_set(d->bar, 0, m + lrows, lrows > 0 ? lrows : 1, d->top);
    ui_widget_show(d->bar, lrows > 0);
    refresh_rows(z, d);
}

static void place_bar(ui_widget *z, zs_data *d)
{
    (void)z;
    int y = d->margin + upper_rows(d) * d->ch;
    int h = d->h - y;
    ui_widget_move(d->bar, d->w - UI_SCROLL_SIZE, y, UI_SCROLL_SIZE, h > 0 ? h : 1);
}

// Cell size, rows and columns from the widget's size; true when rows or columns changed.
static bool geometry(ui_widget *z, zs_data *d, int w, int h)
{
    int oldr = d->rows, oldc = d->cols;
    d->w = w;
    d->h = h;
    d->cw = ui_text_width(z, "M");
    d->ch = ui_font_height(z) + d->spacing;
    d->rows = d->ch > 0 ? (h - 2 * d->margin) / d->ch : 1;
    d->cols = d->cw > 0 ? (w - UI_SCROLL_SIZE - 2 * d->margin) / d->cw : 1;
    if (d->rows < 1)
        d->rows = 1;
    if (d->cols < 1)
        d->cols = 1;
    zt_set_cols(d->t, d->cols);
    zg_resize(d->g, d->upper, d->cols);
    place_bar(z, d);
    sync(z, d);
    ui_widget_invalidate(z);
    return d->rows != oldr || d->cols != oldc;
}

// ---- Painting ---------------------------------------------------------------------------------

typedef struct {
    ui_widget *z;
    const zs_data *d;
    ui_paint clip;          // the rectangle being painted
    int base_bg;            // what ZS_DEFAULT's background means here
    int force_fg;           // >= 0: draw every run in this color on base_bg (the selection)
} paint;

static int palette(int c, int dflt)
{
    return c == ZS_DEFAULT ? dflt : c & 15;
}

static void clip_to(const paint *p, int x, int y, int w, int h)
{
    ui_draw_clip(p->z, x, y, w, h);
}

// One run of text in one pen at (x, y): nchars cells.
static void draw_run(const paint *p, int x, int y, const char *s, int nchars, zs_pen pen)
{
    ui_widget *z = p->z;
    int fg = palette(pen.fg, p->d->fg);
    int bg = palette(pen.bg, p->base_bg);
    if (p->force_fg >= 0) {
        fg = p->force_fg;
        bg = p->base_bg;
    } else if (pen.style & ZS_REVERSE) {
        int t = fg;
        fg = bg;
        bg = t;
    }
    int cw = p->d->cw, ch = p->d->ch, tw = nchars * cw;
    if (bg != p->base_bg)
        ui_draw_rect(z, x, y, tw, ch, bg, true);
    bool bold = pen.style & ZS_BOLD, italic = pen.style & ZS_ITALIC;
    // The theme's colors for bold and italic stand in for the style, on default-colored text
    // (a color the story asked for stays).
    if (pen.fg == ZS_DEFAULT && p->force_fg < 0 && !(pen.style & ZS_REVERSE)) {
        if (bold && p->d->bold_color >= 0) {
            fg = p->d->bold_color;
            bold = italic = false;
        } else if (italic && p->d->italic_color >= 0) {
            fg = p->d->italic_color;
            bold = italic = false;
        }
    }
    if (italic) {
        // Slanted: the top half a pixel to the right, as ui_view does.
        for (int b = 0; b <= bold; b++) {
            clip_to(p, x, y, tw + 2, ch / 2);
            ui_draw_text(z, x + 1 + b, y, s, fg, -1);
            clip_to(p, x, y + ch / 2, tw + 2, ch - ch / 2);
            ui_draw_text(z, x + b, y, s, fg, -1);
        }
        clip_to(p, p->clip.x, p->clip.y, p->clip.w, p->clip.h);
    } else {
        ui_draw_text(z, x, y, s, fg, -1);
        if (bold)
            ui_draw_text(z, x + 1, y, s, fg, -1);
    }
}

// Text for the card: control characters as spaces, and a bound for the buffer.
#define RUN_MAX 1023

static int printable(char *out, const char *s, size_t len)
{
    size_t n = len < RUN_MAX ? len : RUN_MAX;
    int chars = 0;
    for (size_t i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        out[i] = c < 0x20 || c == 0x7F ? ' ' : (char)c;
        chars += (c & 0xC0) != 0x80;
    }
    out[n] = '\0';
    return chars;
}

static void paint_lower_line(const paint *p, int line, int y, zt_span **spans, int *cap)
{
    const zs_data *d = p->d;
    int n = zt_line(d->t, line, *spans, *cap);
    if (n > *cap) {
        zt_span *bigger = realloc(*spans, (size_t)n * sizeof **spans);
        if (bigger == NULL)
            return;
        *spans = bigger;
        *cap = n;
        n = zt_line(d->t, line, *spans, *cap);
    }
    char buf[RUN_MAX + 1];
    for (int i = 0; i < n; i++) {
        int chars = printable(buf, (*spans)[i].text, (*spans)[i].len);
        draw_run(p, d->margin + (*spans)[i].col * d->cw, y, buf, chars, (*spans)[i].pen);
    }
    // The selected columns again, in the theme's selection colors, clipped to them.
    int c0, c1;
    if (!zt_sel_cols(d->t, line, &c0, &c1))
        return;
    paint sel = *p;
    sel.base_bg = d->sel_bg;
    sel.force_fg = d->sel_fg;
    clip_to(p, d->margin + c0 * d->cw, y, (c1 - c0) * d->cw, d->ch);
    ui_draw_rect(p->z, d->margin + c0 * d->cw, y, (c1 - c0) * d->cw, d->ch, sel.base_bg, true);
    for (int i = 0; i < n; i++) {
        int chars = printable(buf, (*spans)[i].text, (*spans)[i].len);
        draw_run(&sel, d->margin + (*spans)[i].col * d->cw, y, buf, chars, (*spans)[i].pen);
    }
    clip_to(p, p->clip.x, p->clip.y, p->clip.w, p->clip.h);
}

static void paint_upper_row(const paint *p, int row, int y)
{
    const zs_data *d = p->d;
    int cols = zg_cols(d->g), c = 0;
    while (c < cols) {
        const zg_cell *first = zg_cell_at(d->g, row, c);
        char buf[RUN_MAX + 1];
        size_t len = 0;
        int e = c;
        while (e < cols) {
            const zg_cell *cell = zg_cell_at(d->g, row, e);
            if (cell->pen.style != first->pen.style || cell->pen.fg != first->pen.fg ||
                cell->pen.bg != first->pen.bg || len + 4 > RUN_MAX)
                break;
            uint32_t ch = cell->ch < 0x20 || cell->ch == 0x7F ? ' ' : cell->ch;
            len += (size_t)zt_utf8_encode(ch, buf + len);
            e++;
        }
        draw_run(p, d->margin + c * d->cw, y, buf, e - c, first->pen);
        c = e;
    }
}

// The caret's cell in widget coordinates; false when no line is being read or it is out of view.
static bool caret_cell(const zs_data *d, int *x, int *y)
{
    int line, col;
    if (d->t == NULL || !zt_caret(d->t, &line, &col) || line < d->top || line >= d->top + lower_rows(d))
        return false;
    *x = d->margin + col * d->cw;
    *y = d->margin + (upper_rows(d) + line - d->top) * d->ch;
    return true;
}

static void paint_caret(ui_widget *z, const zs_data *d)
{
    int x, y;
    if (!d->caret_on || !ui_widget_has_focus(z) || !caret_cell(d, &x, &y))
        return;
    ui_draw_rect(z, x, y + d->ch - CARET_H, d->cw, CARET_H, d->fg, true);
}

// Repaints just the caret's cell (a blink, or focus changing).
static void invalidate_caret(ui_widget *z, const zs_data *d)
{
    int x, y;
    if (caret_cell(d, &x, &y))
        ui_widget_invalidate_rect(z, x, y, d->cw, d->ch);
}

static void blink_tick(int id, void *user)
{
    (void)id;
    ui_widget *z = user;
    zs_data *d = ui_widget_data(z);
    d->caret_on = !d->caret_on;
    invalidate_caret(z, d);
}

// Starts the blink while a line is being read and the window has the focus, stops it
// otherwise; restart shows the caret and begins a new period (it moved or a key was typed).
static void caret_sync(ui_widget *z, zs_data *d, bool restart)
{
    int line, col;
    bool want = d->t != NULL && ui_widget_has_focus(z) && zt_caret(d->t, &line, &col);   // t: NULL while zs_new builds
    if (!want || restart) {
        if (d->caret_timer != 0)
            ui_timer_cancel(d->caret_timer);
        d->caret_timer = 0;
    }
    if (!want)
        return;
    if (restart || d->caret_timer == 0)
        d->caret_on = true;
    if (d->caret_timer == 0) {
        int id = ui_timer(BLINK_MS, true, blink_tick, z);
        d->caret_timer = id > 0 ? id : 0;
    }
}

static void paint_all(ui_widget *z, zs_data *d, const ui_paint *r)
{
    int field = d->bg;
    int lower_bg = palette(d->lower_pen.bg, field);
    paint p = { z, d, *r, lower_bg, -1 };
    int urows = upper_rows(d), ubottom = urows > 0 ? d->margin + urows * d->ch : 0;

    // Backgrounds: the lower window's, then the upper window's rows over it.
    ui_draw_rect(z, r->x, r->y, r->w, r->h, lower_bg, true);
    if (ubottom > 0)
        ui_draw_rect(z, 0, 0, d->w, ubottom, field, true);

    zt_span *spans = NULL;
    int cap = 0;
    int lrows = lower_rows(d);
    for (int i = 0; i < lrows; i++) {
        int y = d->margin + (urows + i) * d->ch;
        if (y + d->ch <= r->y || y >= r->y + r->h)
            continue;
        paint_lower_line(&p, d->top + i, y, &spans, &cap);
    }
    free(spans);
    paint_caret(z, d);

    p.base_bg = field;
    for (int row = 0; row < urows && row < zg_rows(d->g); row++) {
        int y = d->margin + row * d->ch;
        if (y + d->ch <= r->y || y >= r->y + r->h)
            continue;
        paint_upper_row(&p, row, y);
    }
}

// ---- Input ------------------------------------------------------------------------------------

static void scroll_to(ui_widget *z, zs_data *d, int top)
{
    int m = max_top(d);
    top = top < 0 ? 0 : top > m ? m : top;
    d->top = top;
    d->follow = top >= m;
    ui_scroll_set_value(d->bar, top);
    refresh_rows(z, d);
}

static void bar_changed(ui_widget *bar, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    ui_widget *z = user;
    zs_data *d = ui_widget_data(z);
    int top = ui_scroll_value(bar), m = max_top(d);
    d->top = top > m ? m : top;
    d->follow = d->top >= m;
    refresh_rows(z, d);
}

// ---- Selection --------------------------------------------------------------------------------

// The text position under a pointer in the lower window; false over the upper window. Below
// the last line it is the end of the text, above the first the start.
static bool pos_at(const zs_data *d, int x, int y, zt_pos *out)
{
    y -= d->margin;
    x -= d->margin;
    int row = y < 0 ? -1 : y / d->ch;
    if (row < upper_rows(d) && y >= 0)
        return false;
    int line = d->top + row - upper_rows(d);
    int col = x < 0 ? 0 : x / d->cw;
    if (line < 0)
        line = 0, col = 0;
    if (line >= zt_lines(d->t))
        line = zt_lines(d->t) - 1, col = d->cols;
    return zt_hit(d->t, line, col, out) != 0;
}

// Puts the selected text on the clipboard (copy on select, as `term` does).
int zs_copy(ui_widget *z)
{
    zs_data *d = data(z);
    if (d == NULL)
        return 0;
    char *s = zt_sel_text(d->t);
    if (s == NULL)
        return 0;
    int ok = ui_clip_set_text(s, strlen(s)) == 0;
    free(s);
    return ok;
}

static void mouse_down(ui_widget *z, zs_data *d, const ui_mouse *m)
{
    ui_widget_focus(z);
    if (m->button != UI_BUTTON_LEFT)
        return;
    bool had = zt_sel_active(d->t);
    zt_pos p;
    if (!pos_at(d, m->x, m->y, &p)) {
        zt_sel_clear(d->t);
        if (had)
            refresh_rows(z, d);
        return;
    }
    if (m->double_click) {
        zt_pos lo, hi;
        zt_word(d->t, p, &lo, &hi);
        zt_sel_set(d->t, lo, hi);
        d->anchor = lo;
        zs_copy(z);
    } else {
        zt_sel_clear(d->t);
        d->anchor = p;
    }
    d->drag = true;
    if (had || zt_sel_active(d->t))
        refresh_rows(z, d);
}

static void mouse_move(ui_widget *z, zs_data *d, const ui_mouse *m)
{
    if (!d->drag || !(m->buttons & (1u << UI_BUTTON_LEFT)))
        return;
    // Dragging past the top or bottom scrolls a line at a time.
    int ytop = d->margin + upper_rows(d) * d->ch;
    if (m->y < ytop)
        scroll_to(z, d, d->top - 1);
    else if (m->y >= d->h)
        scroll_to(z, d, d->top + 1);
    zt_pos p;
    if (!pos_at(d, m->x, m->y < ytop ? ytop : m->y, &p))
        return;
    zt_sel_set(d->t, d->anchor, p);
    refresh_rows(z, d);
}

static void mouse_up(ui_widget *z, zs_data *d)
{
    if (!d->drag)
        return;
    d->drag = false;
    if (zt_sel_active(d->t))
        zs_copy(z);
}

static int key_down(ui_widget *z, zs_data *d, const ui_key *k)
{
    if (k->mods & (UI_MOD_CTRL | UI_MOD_ALT | UI_MOD_SUPER))
        return 0;
    int page = lower_rows(d) > 1 ? lower_rows(d) - 1 : 1;
    if (k->hid == HID_PAGEUP)
        scroll_to(z, d, d->top - page);
    else if (k->hid == HID_PAGEDOWN)
        scroll_to(z, d, d->top + page);
    else if (d->key_cb != NULL)
        return d->key_cb(k, d->key_user);
    else
        return 0;
    return 1;
}

void zs_on_key(ui_widget *z, zs_key_cb cb, void *user)
{
    zs_data *d = data(z);
    if (d == NULL)
        return;
    d->key_cb = cb;
    d->key_user = user;
}

static int zs_proc(ui_widget *z, int msg, void *arg)
{
    zs_data *d = ui_widget_data(z);
    switch (msg) {
    case UI_MSG_PAINT:
        paint_all(z, d, arg);
        return 1;
    case UI_MSG_KEY_DOWN:
        if (key_down(z, d, arg))
            return 1;
        break;
    case UI_MSG_WHEEL:
        scroll_to(z, d, d->top - ((ui_mouse *)arg)->wheel * WHEEL_LINES);
        return 1;
    case UI_MSG_MOUSE_DOWN:
        mouse_down(z, d, arg);
        return 1;
    case UI_MSG_MOUSE_MOVE:
        mouse_move(z, d, arg);
        return 1;
    case UI_MSG_MOUSE_UP:
        mouse_up(z, d);
        return 1;
    case UI_MSG_RESIZE: {
        const ui_size *s = arg;
        if (geometry(z, d, s->w, s->h))
            ui_emit(z, UI_CHANGED, NULL);
        return 1;
    }
    case UI_MSG_THEME:
        ui_widget_invalidate(z);
        return 1;
    case UI_MSG_FOCUS_IN:
    case UI_MSG_FOCUS_OUT:
        caret_sync(z, d, true);
        invalidate_caret(z, d);
        return 1;
    case UI_MSG_DESTROY:
        if (d->caret_timer != 0)
            ui_timer_cancel(d->caret_timer);
        free(d->sig);
        zt_free(d->t);
        zg_free(d->g);
        return 1;
    }
    return ui_default_proc(z, msg, arg);
}

// ---- API --------------------------------------------------------------------------------------

ui_widget *zs_new(ui_widget *parent, int x, int y, int w, int h, int font)
{
    ui_widget *z = ui_widget_new(parent, zs_proc, x, y, w, h, sizeof(zs_data));
    if (z == NULL)
        return NULL;
    zs_data *d = ui_widget_data(z);
    if (ui_widget_set_font(z, font) < 0) {
        ui_widget_destroy(z);
        return NULL;
    }
    ui_widget_set_flags(z, UI_FOCUSABLE);
    d->last_pen = d->lower_pen = (zs_pen){ 0, ZS_DEFAULT, ZS_DEFAULT };
    d->follow = true;
    d->fg = ui_color(UI_COLOR_FIELD_TEXT);
    d->bg = ui_color(UI_COLOR_FIELD);
    d->sel_fg = ui_color(UI_COLOR_HIGHLIGHT_TEXT);
    d->sel_bg = ui_color(UI_COLOR_HIGHLIGHT);
    d->bold_color = d->italic_color = -1;
    d->cw = ui_text_width(z, "M");
    d->ch = ui_font_height(z);
    d->cols = d->cw > 0 ? (w - UI_SCROLL_SIZE) / d->cw : 1;
    d->cols = d->cols < 1 ? 1 : d->cols;
    d->t = zt_new(d->cols, ZT_HISTORY);
    d->g = zg_new(0, d->cols);
    d->bar = ui_scroll_new(z, w - UI_SCROLL_SIZE, 0, UI_SCROLL_SIZE, h > 0 ? h : 1, true);
    if (d->bar == NULL) {
        ui_widget_destroy(z);
        return NULL;
    }
    ui_on(d->bar, UI_CHANGED, bar_changed, z);
    geometry(z, d, w, h);
    return z;
}

void zs_size(ui_widget *z, int *rows, int *cols)
{
    zs_data *d = data(z);
    if (d == NULL)
        return;
    if (rows)
        *rows = d->rows;
    if (cols)
        *cols = d->cols;
}

int zs_set_font(ui_widget *z, int font)
{
    zs_data *d = data(z);
    if (d == NULL)
        return -1;
    if (ui_widget_set_font(z, font) < 0)
        return -1;
    if (geometry(z, d, d->w, d->h))
        ui_emit(z, UI_CHANGED, NULL);
    return 0;
}

int zs_set_theme(ui_widget *z, const ui_text_theme *t)
{
    zs_data *d = data(z);
    if (d == NULL || t == NULL) {
        errno = EINVAL;
        return -1;
    }
    d->fg = t->fg;
    d->bg = t->bg;
    d->sel_fg = t->sel_fg;
    d->sel_bg = t->sel_bg;
    d->bold_color = t->bold;
    d->italic_color = t->italic;
    d->margin = t->margin < 0 ? 0 : t->margin;
    d->spacing = t->spacing < 0 ? 0 : t->spacing;
    int slot = ui_font_load(t->font);   // a font that fails to load (logged) shows as font 0
    ui_widget_set_font(z, slot >= 0 ? slot : 0);
    if (geometry(z, d, d->w, d->h))
        ui_emit(z, UI_CHANGED, NULL);
    return 0;
}

void zs_set_upper(ui_widget *z, int rows)
{
    zs_data *d = data(z);
    if (d == NULL)
        return;
    d->upper = rows < 0 ? 0 : rows;
    zg_resize(d->g, d->upper, d->cols);
    place_bar(z, d);
    sync(z, d);
    ui_widget_invalidate(z);
}

void zs_upper_put(ui_widget *z, int row, int col, const char *utf8, zs_pen pen)
{
    zs_data *d = data(z);
    if (d == NULL || !zg_put(d->g, row, col, utf8, pen))
        return;
    ui_widget_invalidate_rect(z, 0, row * d->ch, d->w, d->ch);
}

void zs_upper_clear(ui_widget *z, zs_pen pen)
{
    zs_data *d = data(z);
    if (d == NULL)
        return;
    zg_clear(d->g, pen);
    ui_widget_invalidate_rect(z, 0, 0, d->w, upper_rows(d) * d->ch);
}

void zs_lower_print(ui_widget *z, const char *utf8, size_t len, zs_pen pen)
{
    zs_data *d = data(z);
    if (d == NULL)
        return;
    zt_print(d->t, utf8, len, pen);
    d->last_pen = pen;
    sync(z, d);
}

void zs_lower_clear(ui_widget *z, zs_pen pen)
{
    zs_data *d = data(z);
    if (d == NULL)
        return;
    zt_clear(d->t);
    d->lower_pen = pen;
    d->follow = true;
    sync(z, d);
}

void zs_set_input(ui_widget *z, const char *utf8, int caret)
{
    zs_data *d = data(z);
    if (d == NULL)
        return;
    zt_set_tail(d->t, utf8, caret, d->last_pen);
    if (utf8 != NULL && utf8[0] != '\0')
        d->follow = true;
    sync(z, d);
    caret_sync(z, d, true);
}

void zs_to_bottom(ui_widget *z)
{
    zs_data *d = data(z);
    if (d == NULL)
        return;
    d->follow = true;
    sync(z, d);
}
