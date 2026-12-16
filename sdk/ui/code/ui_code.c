// The code editor widget (9.2.19a2): state, layout, drawing and the program's
// API. The text is the pure buffer of code_buf.c; keys and the mouse are in
// code_view.c, bracket matching in code_brackets.c.
//
// One code point is one font cell; a tab runs to the next stop of the tab
// width; no wrap. Repaints are kept small: the buffer's change hook
// invalidates the changed rows (from there down when lines come or go), a
// move invalidates the rows between the old and new cursor, selection and
// bracket boxes, and a scroll the whole view.
#include "code_internal.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FIT_CELLS 80
#define FIT_ROWS 25
#define MIN_DIGITS 3
#define SIDE_MARGIN 4   // cells kept between the cursor and the view's side edges

void code__out_of_memory(void)
{
    ui__fail("ui_code", ENOMEM, "out of memory");
}

// ---- Geometry ------------------------------------------------------------------------

int code__cell_w(ui_widget *w)
{
    int cw = ui_text_width(w, "0");
    return cw > 0 ? cw : 1;
}

static int digits_of(int n)
{
    int d = 1;
    for (; n >= 10; n /= 10)
        d++;
    return d < MIN_DIGITS ? MIN_DIGITS : d;
}

// The gutter: the digits, the fold boxes' column when the language has
// regions, and one cell for the separator line.
int code__gutter_w(ui_widget *w, const code_view *v)
{
    if (!code__gutter_on(v))
        return 0;
    return ((v->numbers ? digits_of(code_buf_lines(v->buf)) : 0) + 1) * code__cell_w(w)
           + (v->folding && code_syn_lang(v->syn) != NULL ? CODE_FOLD_W : 0);
}

int code__text_x(ui_widget *w, const code_view *v)
{
    return CODE_PAD + code__gutter_w(w, v);
}

int code__text_right(ui_widget *w, const code_view *v)
{
    (void)v;
    return w->w - CODE_BORDER - UI_SCROLL_SIZE;
}

int code__text_bottom(ui_widget *w, const code_view *v)
{
    return w->h - (v->hshown ? CODE_BORDER + UI_SCROLL_SIZE : CODE_PAD);
}

int code__vis_cells(ui_widget *w, const code_view *v)
{
    int n = (code__text_right(w, v) - code__text_x(w, v)) / code__cell_w(w);
    return n < 1 ? 1 : n;
}

int code__vis_rows(ui_widget *w, const code_view *v)
{
    int n = (code__text_bottom(w, v) - CODE_PAD) / ui_font_height(w);
    return n < 1 ? 1 : n;
}

static int top_max(ui_widget *w, const code_view *v)
{
    int n = code__rows(v) - code__vis_rows(w, v);
    return n > 0 ? n : 0;
}

// The cells the horizontal bar covers: the widest line, the cursor after it,
// and the side margin once it doesn't fit.
static int content_cells(ui_widget *w, const code_view *v)
{
    int n = v->widest + 1;
    return n > code__vis_cells(w, v) ? n + SIDE_MARGIN : n;
}

static int left_max(ui_widget *w, const code_view *v)
{
    int n = content_cells(w, v) - code__vis_cells(w, v);
    return n > 0 ? n : 0;
}

static int cp_width(const code_view *v, char c, int cell)
{
    return c == '\t' ? v->tab_w - cell % v->tab_w : 1;
}

int code__cell_of(const code_view *v, int n, int col)
{
    size_t len;
    const char *s = code_buf_line(v->buf, n, &len);
    if (s == NULL)
        return 0;
    int cell = 0;
    for (size_t i = 0; i < len && i < (size_t)col; i = ui__utf8_next(s, i))
        cell += cp_width(v, s[i], cell);
    return cell;
}

int code__col_at(const code_view *v, int n, int cell, bool round)
{
    size_t len;
    const char *s = code_buf_line(v->buf, n, &len);
    if (s == NULL)
        return 0;
    int c = 0;
    for (size_t i = 0; i < len;) {
        int wd = cp_width(v, s[i], c);
        size_t next = ui__utf8_next(s, i);
        if (cell < c + wd) {
            if (!round || (cell - c) * 2 < wd)
                return (int)i;
            return (int)next;
        }
        c += wd;
        i = next;
    }
    return (int)len;
}

bool code__sel(const code_view *v, ui_code_pos *a, ui_code_pos *b)
{
    if (code__vi_vsel(v, a, b))
        return code_buf_cmp(*a, *b) != 0;
    bool fwd = code_buf_cmp(v->anchor, v->cur) <= 0;
    *a = fwd ? v->anchor : v->cur;
    *b = fwd ? v->cur : v->anchor;
    return code_buf_cmp(*a, *b) != 0;
}

// ---- Invalidation --------------------------------------------------------------------

// Rows r0..r1 (any order), the gutter included, where in view.
static void inval_rows(ui_widget *w, const code_view *v, int l0, int l1)
{
    if (l0 > l1) {
        int t = l0;
        l0 = l1;
        l1 = t;
    }
    int vr = code__vis_rows(w, v);
    if (l0 < v->top)
        l0 = v->top;
    if (l1 > v->top + vr)   // the row cut by the bottom edge too
        l1 = v->top + vr;
    if (l1 < l0)
        return;
    int fh = ui_font_height(w);
    ui_widget_invalidate_rect(w, 0, CODE_PAD + (l0 - v->top) * fh, code__text_right(w, v),
                              (l1 - l0 + 1) * fh);
}

// The same for lines (a hidden line is its fold's row).
static void inval_lines(ui_widget *w, const code_view *v, int l0, int l1)
{
    inval_rows(w, v, code__row_of(v, l0), code__row_of(v, l1));
}

static void on_change(void *u, int line, int old_n, int new_n)
{
    ui_widget *w = u;
    code_view *v = ui_widget_data(w);
    v->widest_dirty = true;
    v->have_match = false;
    code_syn_changed(v->syn, line, old_n, new_n);
    code_fold_changed(v->fold, line, old_n, new_n);
    // A change in a multi-line construct (a block comment's start) recolors
    // the lines below; repaint the rest of the view when a language is set.
    if (old_n == new_n && code_syn_lang(v->syn) == NULL)
        inval_lines(w, v, line, line + new_n - 1);
    else
        inval_rows(w, v, code__row_of(v, line), v->top + code__vis_rows(w, v));
}

// ---- Layout and scrollbars -----------------------------------------------------------

static void measure_widest(code_view *v)
{
    int n = code_buf_lines(v->buf), widest = 0;
    for (int i = 0; i < n; i++) {
        size_t len;
        code_buf_line(v->buf, i, &len);
        int c = code__cell_of(v, i, (int)len);
        if (c > widest)
            widest = c;
    }
    v->widest = widest;
    v->widest_dirty = false;
}

// Moving or setting a bar repaints it, and the repaint area is one rectangle:
// a typed character would repaint most of the widget. Only what changed.
static void place_bar(ui_widget *bar, int x, int y, int width, int height)
{
    int ox, oy, ow, oh;
    ui_widget_rect(bar, &ox, &oy, &ow, &oh);
    if (ox != x || oy != y || ow != width || oh != height)
        ui_widget_move(bar, x, y, width, height);
}

static void set_bar(ui_widget *bar, int *last, int max, int page, int value)
{
    if (last[0] == max && last[1] == page) {
        ui_scroll_set_value(bar, value);
        return;
    }
    last[0] = max;
    last[1] = page;
    ui_scroll_set(bar, 0, max, page, value);
}

// The bars for the current size and text: the vertical one always, the
// horizontal one when the widest line doesn't fit. Keeps top and left in range.
void code__relayout(ui_widget *w, code_view *v)
{
    if (v->hbar == NULL)
        return;
    code__fold_sync(v);
    int digits = v->numbers ? digits_of(code_buf_lines(v->buf)) : 0;
    if (digits != v->digits) {
        v->digits = digits;
        ui_widget_invalidate(w);
    }
    if (v->widest_dirty)
        measure_widest(v);
    bool h = v->widest + 1 > code__vis_cells(w, v);
    if (h != v->hshown || !v->vshown)
        ui_widget_invalidate(w);
    v->hshown = h;
    v->vshown = true;
    if (v->top > top_max(w, v))
        v->top = top_max(w, v);
    if (v->left > left_max(w, v))
        v->left = left_max(w, v);
    int inner_w = w->w - 2 * CODE_BORDER, inner_h = w->h - 2 * CODE_BORDER;
    int vh = inner_h - (h ? UI_SCROLL_SIZE : 0), hw = inner_w - UI_SCROLL_SIZE;
    place_bar(v->vbar, w->w - CODE_BORDER - UI_SCROLL_SIZE, CODE_BORDER, UI_SCROLL_SIZE,
              vh > 0 ? vh : 1);
    if (h)
        place_bar(v->hbar, CODE_BORDER, w->h - CODE_BORDER - UI_SCROLL_SIZE, hw > 0 ? hw : 1,
                  UI_SCROLL_SIZE);
    ui_widget_show(v->vbar, true);
    ui_widget_show(v->hbar, h);
    set_bar(v->vbar, v->vbar_set, code__rows(v), code__vis_rows(w, v), v->top);
    set_bar(v->hbar, v->hbar_set, content_cells(w, v), code__vis_cells(w, v), v->left);
}

// The view moved from old_top to v->top (the left edge unchanged): the card moves the pixels,
// the gutter with the text, and only the rows scrolled in are painted (16.28e).
static void scrolled_rows(ui_widget *w, code_view *v, int old_top)
{
    int fh = ui_font_height(w);
    ui__scroll_area(w, (ui_rect){ CODE_BORDER, CODE_PAD, code__text_right(w, v) - CODE_BORDER,
                                  code__vis_rows(w, v) * fh },
                    0, (v->top - old_top) * fh,
                    ui_color(ui_widget_enabled(w) && !v->readonly ? UI_COLOR_FIELD
                                                                  : UI_COLOR_FACE));
}

// Scroll only as much as needed to show the cursor (SIDE_MARGIN cells from
// the side edges when the view is wide enough).
void code__show_cursor(ui_widget *w, code_view *v)
{
    if (v->hbar == NULL)
        return;
    int vr = code__vis_rows(w, v), vc = code__vis_cells(w, v), top = v->top, left = v->left;
    int crow = code__row_of(v, v->cur.line);
    if (crow < top)
        top = crow;
    else if (crow >= top + vr)
        top = crow - vr + 1;
    int cell = code__cell_of(v, v->cur.line, v->cur.col);
    int m = SIDE_MARGIN < (vc - 1) / 2 ? SIDE_MARGIN : (vc - 1) / 2;
    if (cell < left + m)
        left = cell - m;
    else if (cell > left + vc - 1 - m)
        left = cell - vc + 1 + m;
    top = top > top_max(w, v) ? top_max(w, v) : top;
    left = left > left_max(w, v) ? left_max(w, v) : left;
    top = top < 0 ? 0 : top;
    left = left < 0 ? 0 : left;
    int old_top = v->top;
    bool sideways = left != v->left;
    v->top = top;
    v->left = left;
    if (sideways)
        ui_widget_invalidate(w);
    else if (top != old_top)
        scrolled_rows(w, v, old_top);
    ui_scroll_set_value(v->vbar, top);
    ui_scroll_set_value(v->hbar, left);
}

void code__set_top(ui_widget *w, code_view *v, int t)
{
    int max = top_max(w, v);
    t = t < 0 ? 0 : t > max ? max : t;
    if (t == v->top)
        return;
    int old_top = v->top;
    v->top = t;
    ui_scroll_set_value(v->vbar, t);
    scrolled_rows(w, v, old_top);
}

static void bar_changed(ui_widget *bar, int event, void *arg, void *user)
{
    ui_widget *w = user;
    code_view *v = ui_widget_data(w);
    (void)event;
    (void)arg;
    if (bar == v->vbar) {
        int old_top = v->top;
        v->top = ui_scroll_value(bar);
        scrolled_rows(w, v, old_top);
    } else {
        v->left = ui_scroll_value(bar);
        ui_widget_invalidate(w);
    }
}

// ---- State changes -------------------------------------------------------------------

int code__replace(code_view *v, ui_code_pos a, ui_code_pos b, const char *s, int kind)
{
    ui_code_pos end;
    if (code_buf_replace(v->buf, a, b, s, kind, &end) != 0) {
        code__out_of_memory();
        return -1;
    }
    v->cur = v->anchor = end;
    return 0;
}

// Brackets in strings, comments and Markdown code don't count.
bool code__bracket_skip(void *u, ui_code_pos p)
{
    code_view *v = u;
    int cls = code_syn_class_at(v->syn, v->buf, p);
    return cls == UI_CODE_STRING || cls == UI_CODE_COMMENT || cls == UI_CODE_CODE;
}

static void find_brackets(code_view *v)
{
    if (!v->brackets) {
        v->brackets_found = false;
        return;
    }
    v->brackets_found = code_bracket_match(v->buf, v->cur, code_syn_lang(v->syn) != NULL ? code__bracket_skip : NULL,
                                           v, &v->br_a, &v->br_b) == 1;
}

void code__snap(const code_view *v, code_snap *s)
{
    s->cur = v->cur;
    s->anchor = v->anchor;
    s->br = v->brackets_found;
    s->br_a = v->br_a;
    s->br_b = v->br_b;
}

static void inval_snap(ui_widget *w, const code_view *v, const code_snap *s)
{
    int lo = s->cur.line, hi = s->cur.line;
    const ui_code_pos *ps[] = { &s->anchor, &v->cur, &v->anchor };
    for (int i = 0; i < 3; i++) {
        lo = ps[i]->line < lo ? ps[i]->line : lo;
        hi = ps[i]->line > hi ? ps[i]->line : hi;
    }
    // The selection's rows between them are covered; bracket boxes may be far.
    if (code_buf_cmp(s->cur, s->anchor) != 0 || code_buf_cmp(v->cur, v->anchor) != 0
        || s->cur.line != v->cur.line)
        inval_lines(w, v, lo, hi);
    else
        inval_lines(w, v, v->cur.line, v->cur.line);
    if (s->br) {
        inval_lines(w, v, s->br_a.line, s->br_a.line);
        inval_lines(w, v, s->br_b.line, s->br_b.line);
    }
    if (v->brackets_found) {
        inval_lines(w, v, v->br_a.line, v->br_a.line);
        inval_lines(w, v, v->br_b.line, v->br_b.line);
    }
}

bool code__finish(ui_widget *w, code_view *v, const code_snap *s)
{
    v->cur = code_buf_clamp(v->buf, v->cur);
    v->anchor = code_buf_clamp(v->buf, v->anchor);
    if (code__fold_reveal(v))   // the cursor never stays inside a fold
        ui_widget_invalidate(w);
    code__relayout(w, v);
    code__show_cursor(w, v);
    find_brackets(v);
    inval_snap(w, v, s);
    code__blink_restart(w, v);
    return code_buf_cmp(s->cur, v->cur) != 0 || code_buf_cmp(s->anchor, v->anchor) != 0;
}

// ---- Blink ---------------------------------------------------------------------------

static void blink_tick(int id, void *user)
{
    (void)id;
    ui_widget *w = user;
    code_view *v = ui_widget_data(w);
    if (!ui_widget_has_focus(w)) {
        ui_timer_cancel(v->timer);
        v->timer = 0;
        ui_widget_invalidate(w);
        return;
    }
    v->blink_on = !v->blink_on;
    // Only the caret's cell (16.28c): repainting the whole line each blink made it flicker.
    int fh = ui_font_height(w), cw = code__cell_w(w);
    int row = code__row_of(v, v->cur.line) - v->top;
    int col = code__cell_of(v, v->cur.line, v->cur.col) - v->left;
    if (row < 0 || row >= code__vis_rows(w, v) || col < 0 || col > code__vis_cells(w, v))
        return;
    ui_widget_invalidate_rect(w, code__text_x(w, v) + col * cw, CODE_PAD + row * fh, cw, fh);
}

// The timer runs only while the widget has the focus; restart shows the
// cursor and starts a new period.
static void blink_sync(ui_widget *w, code_view *v, bool restart)
{
    bool want = ui_widget_has_focus(w) && ui_widget_enabled(w);
    if (!want || restart) {
        if (v->timer != 0)
            ui_timer_cancel(v->timer);
        v->timer = 0;
    }
    if (!want)
        return;
    if (restart || v->timer == 0)
        v->blink_on = true;
    if (v->timer == 0) {
        int id = ui_timer(UI_CURSOR_BLINK_MS, true, blink_tick, w);
        v->timer = id > 0 ? id : 0;
    }
}

void code__blink_restart(ui_widget *w, code_view *v)
{
    blink_sync(w, v, true);
}

// ---- Painting ------------------------------------------------------------------------

// Draw s[from, to) of a line, starting at cell col_from, only the cells in
// view; tabs as spaces. y is the row's top.
void code__draw_run(ui_widget *w, const code_view *v, const char *s, size_t from, size_t to,
                    int col_from, int y, int fg, bool bold)
{
    if (to <= from)
        return;
    int left = v->left, vis = code__vis_cells(w, v), cw = code__cell_w(w);
    if (col_from >= left + vis)
        return;
    char *buf = malloc((to - from) * 16 + 1);
    if (buf == NULL)
        return;
    size_t n = 0;
    int col = col_from, first = -1;
    for (size_t i = from; i < to && col < left + vis; i = ui__utf8_next(s, i)) {
        int wd = cp_width(v, s[i], col);
        for (int c = col; c < col + wd; c++) {
            if (c < left || c >= left + vis)
                continue;
            if (first < 0)
                first = c;
            if (s[i] == '\t') {
                buf[n++] = ' ';
            } else {
                size_t len = ui__utf8_next(s, i) - i;
                memcpy(buf + n, s + i, len);
                n += len;
            }
        }
        col += wd;
    }
    buf[n] = '\0';
    if (n > 0) {
        int x = code__text_x(w, v) + (first - left) * cw;
        ui_draw_text(w, x, y, buf, fg, -1);
        if (bold)   // overstrike, as the Markdown view does
            ui_draw_text(w, x + 1, y, buf, fg, -1);
    }
    free(buf);
}

// A 1 px box around the cell of the bracket at p, when in view.
static void bracket_box(ui_widget *w, const code_view *v, ui_code_pos p, int y)
{
    int c = code__cell_of(v, p.line, p.col) - v->left, cw = code__cell_w(w);
    if (c < 0 || c >= code__vis_cells(w, v))
        return;
    ui_draw_rect(w, code__text_x(w, v) + c * cw, y, cw, ui_font_height(w),
                 ui_color(UI_COLOR_HIGHLIGHT), false);
}

// Left part of a line: the line number and the fold box.
static void paint_gutter(ui_widget *w, code_view *v, int line, int y)
{
    code__paint_fold(w, v, line, y);
    if (!v->numbers)
        return;
    char num[16];
    snprintf(num, sizeof num, "%d", line + 1);
    int cw = code__cell_w(w);
    int x = CODE_PAD + (v->digits - (int)strlen(num)) * cw;
    int role = line == v->cur.line ? UI_COLOR_TEXT : UI_COLOR_TEXT_DISABLED;
    ui_draw_text(w, x, y, num, ui_color(role), -1);
}

// s[from, to) of a line in the colors of its spans (plain: fg). `plain` draws
// it all in fg, as the selection does.
static void draw_styled(ui_widget *w, const code_view *v, int line, const char *s, size_t from,
                        size_t to, int y, int fg, const code_span *sp, int ns, bool plain)
{
    size_t at = from;
    for (int i = 0; i <= ns && at < to; i++) {
        size_t sa = i < ns ? (size_t)sp[i].col : to, sb = i < ns ? sa + (size_t)sp[i].len : to;
        if (i < ns && sb <= at)
            continue;
        if (sa > to)
            sa = to;
        if (sa < at)
            sa = at;
        if (sa > at) {   // the gap before the span
            int c = v->class_color[UI_CODE_NORMAL];
            code__draw_run(w, v, s, at, sa, code__cell_of(v, line, (int)at), y,
                     plain || c < 0 ? fg : c, false);
            at = sa;
        }
        if (i >= ns)
            break;
        size_t e = sb < to ? sb : to;
        if (e > at) {
            int cls = sp[i].cls, c = v->class_color[cls];
            code__draw_run(w, v, s, at, e, code__cell_of(v, line, (int)at), y,
                     plain || c < 0 ? fg : c, !plain && (v->class_bold >> cls & 1));
            at = e;
        }
    }
}

static void paint_line(ui_widget *w, code_view *v, int line, int y, bool focused, int fg,
                       bool enabled)
{
    size_t len;
    const char *s = code_buf_line(v->buf, line, &len);
    paint_gutter(w, v, line, y);
    ui_code_pos a, b;
    size_t sa = 0, sb = 0;
    bool nl = false;   // the selection runs on past this line's end
    if (focused && code__sel(v, &a, &b) && line >= a.line && line <= b.line) {
        sa = line == a.line ? (size_t)a.col : 0;
        sb = line == b.line ? (size_t)b.col : len;
        nl = line < b.line;
    }
    int cw = code__cell_w(w), left = v->left, vis = code__vis_cells(w, v);
    int ca = code__cell_of(v, line, (int)sa), cb = code__cell_of(v, line, (int)sb);
    if (sb > sa || nl) {
        int c0 = ca < left ? left : ca, c1 = cb + (nl ? 1 : 0);
        c1 = c1 > left + vis ? left + vis : c1;
        if (c1 > c0)
            ui_draw_rect(w, code__text_x(w, v) + (c0 - left) * cw, y, (c1 - c0) * cw,
                         ui_font_height(w), ui_color(UI_COLOR_HIGHLIGHT), true);
    }
    const code_span *sp;
    int ns = enabled ? code_syn_spans(v->syn, v->buf, line, &sp) : 0;
    draw_styled(w, v, line, s, 0, sa, y, fg, sp, ns, false);
    draw_styled(w, v, line, s, sa, sb, y, ui_color(UI_COLOR_HIGHLIGHT_TEXT), sp, ns, true);
    draw_styled(w, v, line, s, sb, len, y, fg, sp, ns, false);
    code__paint_fold_marker(w, v, line, y);
    if (focused && v->brackets_found) {
        if (v->br_a.line == line)
            bracket_box(w, v, v->br_a, y);
        if (v->br_b.line == line)
            bracket_box(w, v, v->br_b, y);
    }
}

static void paint(ui_widget *w, code_view *v, const ui_paint *p)
{
    bool enabled = ui_widget_enabled(w);
    code__fold_sync(v);
    blink_sync(w, v, false);
    int cw = code__cell_w(w), fh = ui_font_height(w);
    ui_draw_rect(w, 0, 0, w->w, w->h,
                 ui_color(enabled && !v->readonly ? UI_COLOR_FIELD : UI_COLOR_FACE), true);
    ui_draw_bevel(w, 0, 0, w->w, w->h, true);
    if (v->hshown)
        ui_draw_rect(w, w->w - CODE_BORDER - UI_SCROLL_SIZE, w->h - CODE_BORDER - UI_SCROLL_SIZE,
                     UI_SCROLL_SIZE, UI_SCROLL_SIZE, ui_color(UI_COLOR_FACE), true);
    int bottom = code__text_bottom(w, v);
    if (code__gutter_on(v)) {
        int sep = code__text_x(w, v) - cw / 2 - 1;
        ui_draw_rect(w, CODE_BORDER, CODE_BORDER, sep - CODE_BORDER, bottom - CODE_BORDER + 1,
                     ui_color(UI_COLOR_FACE), true);
        ui_draw_line(w, sep, CODE_BORDER, sep, bottom, ui_color(UI_COLOR_BEVEL_DARK));
    }
    bool focused = enabled && ui_widget_has_focus(w);
    int fg = ui_color(enabled ? UI_COLOR_FIELD_TEXT : UI_COLOR_TEXT_DISABLED);
    int vr = code__vis_rows(w, v), n = code__rows(v);
    for (int i = 0; i < vr && v->top + i < n; i++) {
        int y = CODE_PAD + i * fh;
        if (p != NULL && (y + fh <= p->y || y >= p->y + p->h))
            continue;
        paint_line(w, v, code__line_of(v, v->top + i), y, focused, fg, enabled);
    }
    int shape = v->vh != NULL ? code__vi_shape(v) : 0;
    if (focused && (shape != 0 || v->blink_on)) {   // vi's block and underline don't blink
        int row = code__row_of(v, v->cur.line) - v->top;
        int col = code__cell_of(v, v->cur.line, v->cur.col) - v->left;
        if (row >= 0 && row < vr && col >= 0 && col <= code__vis_cells(w, v)) {
            int x = code__text_x(w, v) + col * cw, y = CODE_PAD + row * fh;
            int fg_cur = ui_color(UI_COLOR_FIELD_TEXT);
            if (shape == 0) {
                ui_draw_line(w, x, y, x, y + fh - 1, fg_cur);
            } else if (shape == 2) {
                ui_draw_rect(w, x, y + fh - 2, cw, 2, fg_cur, true);
            } else {
                ui_draw_rect(w, x, y, cw, fh, fg_cur, true);
                size_t len;
                const char *s = code_buf_line(v->buf, v->cur.line, &len);
                if (s != NULL && (size_t)v->cur.col < len && s[v->cur.col] != '\t') {
                    char ch[5] = { 0 };
                    size_t n = ui__utf8_next(s, (size_t)v->cur.col) - (size_t)v->cur.col;
                    memcpy(ch, s + v->cur.col, n < 4 ? n : 4);
                    ui_draw_text(w, x, y, ch, ui_color(UI_COLOR_FIELD), -1);
                }
            }
        }
    }
}

// ---- The proc ------------------------------------------------------------------------

static void reset_view(ui_widget *w, code_view *v)
{
    v->cur = v->anchor = (ui_code_pos){ 0, 0 };
    v->top = v->left = 0;
    v->goal = -1;
    v->have_match = false;
    v->widest_dirty = true;
    code_fold_reset(v->fold);
    code__relayout(w, v);
    find_brackets(v);
    ui_scroll_set_value(v->vbar, 0);
    ui_scroll_set_value(v->hbar, 0);
    ui_widget_invalidate(w);
}

int code__proc(ui_widget *w, int msg, void *arg)
{
    code_view *v = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_DESTROY:
        if (v->timer != 0)
            ui_timer_cancel(v->timer);
        v->timer = 0;
        code__vi_free(v);
        code_buf_free(v->buf);
        v->buf = NULL;
        code_syn_free(v->syn);
        v->syn = NULL;
        code_fold_free(v->fold);
        v->fold = NULL;
        free(v->needle);
        v->needle = NULL;
        return 1;
    case UI_MSG_FIT: {
        ui_size *s = arg;
        int cw, ch;
        if (!ui__font_cell(w->font, &cw, &ch)) {
            cw = code__cell_w(w);
            ch = ui_font_height(w);
        }
        // Called once before the buffer exists (ui_code_new refits after).
        int lines = v->buf != NULL ? code_buf_lines(v->buf) : 1;
        int gutter = v->numbers ? (digits_of(lines) + 1) * cw : 0;
        s->w = CODE_PAD + gutter + FIT_CELLS * cw + CODE_BORDER + UI_SCROLL_SIZE;
        s->h = FIT_ROWS * ch + 2 * CODE_PAD;
        return 1;
    }
    case UI_MSG_PAINT:
        paint(w, v, arg);
        return 1;
    case UI_MSG_SET_TEXT: {
        ui_set_text *st = arg;
        if (code_buf_set(v->buf, st->text, strlen(st->text), &v->replaced) != 0) {
            st->error = errno;
            return 1;
        }
        reset_view(w, v);
        code__vi_reset(w, v);
        return 1;
    }
    case UI_MSG_RESIZE:
        code__relayout(w, v);
        code__show_cursor(w, v);
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_FOCUS_IN:
        blink_sync(w, v, true);
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_FOCUS_OUT:
    case UI_MSG_ENABLE:
        v->dragging = v->by_word = v->by_line = false;
        blink_sync(w, v, false);
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_MOUSE_DOWN: {
        const ui_mouse *m = arg;
        if (m->button != UI_BUTTON_LEFT)
            return 0;
        code__mouse_down(w, v, m);
        return 1;
    }
    case UI_MSG_MOUSE_MOVE:
        code__mouse_move(w, v, arg);
        return 1;
    case UI_MSG_MOUSE_UP:
        if (((ui_mouse *)arg)->button != UI_BUTTON_LEFT)
            return 0;
        v->dragging = v->by_word = v->by_line = false;
        return 1;
    case UI_MSG_WHEEL:
        code__set_top(w, v, v->top - ((ui_mouse *)arg)->wheel * 3);
        return 1;
    case UI_MSG_KEY_DOWN:
        return code__key_down(w, v, arg);
    case UI_MSG_CHAR:
        return code__char(w, v, arg);
    case UI_MSG_EDIT:
        return code__edit_cmd(w, v, *(ui_edit_cmd *)arg);
    case UI_MSG_CONTEXT:
        return code__context(w, v, arg);
    case UI_MSG_MENU: {
        int cmd = ui__clip_menu_cmd(*(int *)arg);
        if (!v->own_menu || cmd < 0)
            break;
        v->own_menu = false;
        code__edit_cmd(w, v, (ui_edit_cmd)cmd);
        return 1;
    }
    case UI_MSG_MENU_CLOSED:
        v->own_menu = false;
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

// ---- The API -------------------------------------------------------------------------

#define CODE_OPTION_BITS ((unsigned)(UI_CODE_NO_LINE_NUMBERS | UI_CODE_NO_AUTO_INDENT \
                                     | UI_CODE_NO_BRACKETS | UI_CODE_NO_FOLDING))

static void set_option_fields(code_view *v, unsigned flags)
{
    v->numbers = !(flags & UI_CODE_NO_LINE_NUMBERS);
    v->auto_indent = !(flags & UI_CODE_NO_AUTO_INDENT);
    v->brackets = !(flags & UI_CODE_NO_BRACKETS);
    v->folding = !(flags & UI_CODE_NO_FOLDING);
}

ui_widget *ui_code_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags)
{
    if (flags & ~CODE_OPTION_BITS) {
        ui__fail("ui_code_new", EINVAL, "unknown flags 0x%x", flags);
        return NULL;
    }
    code_buf *buf = code_buf_new();
    if (buf == NULL) {
        ui__fail("ui_code_new", ENOMEM, "out of memory");
        return NULL;
    }
    ui_widget *n = ui__text_widget_new("ui_code_new", parent, code__proc, x, y, w, h, "",
                                       sizeof(code_view), UI_FOCUSABLE);
    if (n == NULL) {
        code_buf_free(buf);
        return NULL;
    }
    code_view *v = ui_widget_data(n);
    v->buf = buf;
    set_option_fields(v, flags);
    v->tab_w = 4;
    v->spaces = true;
    v->goal = -1;
    v->widest_dirty = true;
    v->vbar_set[0] = v->hbar_set[0] = -1;
    v->syn = code_syn_new();
    v->fold = code_fold_new();
    if (v->syn == NULL || v->fold == NULL) {
        ui_widget_destroy(n);
        ui__fail("ui_code_new", ENOMEM, "out of memory");
        return NULL;
    }
    for (int i = 0; i < UI_CODE_CLASS_COUNT; i++) {
        v->class_color[i] = code_default_style[i].color;
        if (code_default_style[i].bold)
            v->class_bold |= (uint16_t)(1u << i);
    }
    code_buf_on_change(buf, on_change, n);
    v->vbar = ui_scroll_new(n, 0, 0, UI_SCROLL_SIZE, UI_SCROLL_SIZE, true);
    v->hbar = v->vbar != NULL ? ui_scroll_new(n, 0, 0, UI_SCROLL_SIZE, UI_SCROLL_SIZE, false)
                              : NULL;
    if (v->hbar == NULL) {
        ui_widget_destroy(n);
        return NULL;
    }
    ui_on(v->vbar, UI_CHANGED, bar_changed, n);
    ui_on(v->hbar, UI_CHANGED, bar_changed, n);
    ui_widget_show(v->hbar, false);
    ui__refit(n);   // the fit counts the gutter: the buffer is there now
    code__relayout(n, v);
    return n;
}

code_view *code__view_of(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return NULL;
    if (w->proc != code__proc) {
        ui__fail(fn, EINVAL, "not a code editor");
        return NULL;
    }
    return ui_widget_data(w);
}

char *ui_code_text(ui_widget *w, size_t *len)
{
    code_view *v = code__view_of(w, "ui_code_text");
    if (v == NULL)
        return NULL;
    char *t = code_buf_text(v->buf, len);
    if (t == NULL)
        ui__fail("ui_code_text", ENOMEM, "out of memory");
    return t;
}

size_t ui_code_replaced(ui_widget *w)
{
    code_view *v = code__view_of(w, "ui_code_replaced");
    return v == NULL ? 0 : v->replaced;
}

int ui_code_line_count(ui_widget *w)
{
    code_view *v = code__view_of(w, "ui_code_line_count");
    return v == NULL ? -1 : code_buf_lines(v->buf);
}

const char *ui_code_line(ui_widget *w, int n, size_t *len)
{
    code_view *v = code__view_of(w, "ui_code_line");
    if (v == NULL)
        return NULL;
    const char *s = code_buf_line(v->buf, n, len);
    if (s == NULL)
        ui__fail("ui_code_line", EINVAL, "line %d of %d", n, code_buf_lines(v->buf));
    return s;
}

int ui_code_cursor(ui_widget *w, ui_code_pos *p)
{
    code_view *v = code__view_of(w, "ui_code_cursor");
    if (v == NULL)
        return -1;
    if (p != NULL)
        *p = v->cur;
    return 0;
}

int ui_code_select(ui_widget *w, ui_code_pos anchor, ui_code_pos cursor)
{
    code_view *v = code__view_of(w, "ui_code_select");
    if (v == NULL)
        return -1;
    code_snap s;
    code__snap(v, &s);
    v->anchor = code_buf_clamp(v->buf, anchor);
    v->cur = code_buf_clamp(v->buf, cursor);
    v->goal = -1;
    code_buf_break_run(v->buf);
    code__finish(w, v, &s);
    return 0;
}

int ui_code_set_cursor(ui_widget *w, ui_code_pos p)
{
    if (code__view_of(w, "ui_code_set_cursor") == NULL)
        return -1;
    return ui_code_select(w, p, p);
}

int ui_code_selection(ui_widget *w, ui_code_pos *a, ui_code_pos *b)
{
    code_view *v = code__view_of(w, "ui_code_selection");
    if (v == NULL)
        return -1;
    ui_code_pos x, y;
    code__sel(v, &x, &y);
    if (a != NULL)
        *a = x;
    if (b != NULL)
        *b = y;
    return 0;
}

int ui_code_insert(ui_widget *w, const char *utf8)
{
    code_view *v = code__view_of(w, "ui_code_insert");
    if (v == NULL)
        return -1;
    if (utf8 == NULL || !ui__utf8_valid(utf8))
        return ui__fail("ui_code_insert", EINVAL, "invalid UTF-8");
    code_snap s;
    code__snap(v, &s);
    ui_code_pos a, b;
    code__sel(v, &a, &b);
    if (code__replace(v, a, b, utf8, CODE_EDIT_BLOCK) != 0)
        return -1;
    v->goal = -1;
    code__finish(w, v, &s);
    return 0;
}

int ui_code_set_tabs(ui_widget *w, int width, bool spaces)
{
    code_view *v = code__view_of(w, "ui_code_set_tabs");
    if (v == NULL)
        return -1;
    if (width < 1 || width > 16)
        return ui__fail("ui_code_set_tabs", EINVAL, "tab width %d (1-16)", width);
    v->tab_w = width;
    v->spaces = spaces;
    v->widest_dirty = true;
    code__relayout(w, v);
    code__show_cursor(w, v);
    ui_widget_invalidate(w);
    return 0;
}

int ui_code_set_options(ui_widget *w, unsigned flags)
{
    code_view *v = code__view_of(w, "ui_code_set_options");
    if (v == NULL)
        return -1;
    if (flags & ~CODE_OPTION_BITS)
        return ui__fail("ui_code_set_options", EINVAL, "unknown flags 0x%x", flags);
    bool was_folding = v->folding;
    set_option_fields(v, flags);
    code_snap s;
    code__snap(v, &s);
    if (was_folding && !v->folding && code_fold_all(v->fold, false) != 0)
        code__out_of_memory();
    v->digits = 0;   // the gutter's width is worked out again
    code__finish(w, v, &s);
    ui_widget_invalidate(w);
    return 0;
}

unsigned ui_code_options(ui_widget *w)
{
    code_view *v = code__view_of(w, "ui_code_options");
    if (v == NULL)
        return 0;
    return (v->numbers ? 0 : UI_CODE_NO_LINE_NUMBERS) | (v->auto_indent ? 0 : UI_CODE_NO_AUTO_INDENT)
           | (v->brackets ? 0 : UI_CODE_NO_BRACKETS) | (v->folding ? 0 : UI_CODE_NO_FOLDING);
}

int ui_code_set_readonly(ui_widget *w, bool on)
{
    code_view *v = code__view_of(w, "ui_code_set_readonly");
    if (v == NULL)
        return -1;
    v->readonly = on;
    ui_widget_invalidate(w);
    return 0;
}

bool ui_code_modified(ui_widget *w)
{
    code_view *v = code__view_of(w, "ui_code_modified");
    return v != NULL && code_buf_modified(v->buf);
}

int ui_code_set_modified(ui_widget *w, bool modified)
{
    code_view *v = code__view_of(w, "ui_code_set_modified");
    if (v == NULL)
        return -1;
    code_buf_set_saved(v->buf, !modified);
    return 0;
}

int code__undo(ui_widget *w, code_view *v, bool redo)
{
    code_snap s;
    code__snap(v, &s);
    ui_code_pos a, b;
    int r = redo ? code_buf_redo(v->buf, &a, &b) : code_buf_undo(v->buf, &a, &b);
    if (r <= 0)
        return r;
    v->anchor = a;
    v->cur = b;
    v->goal = -1;
    code__finish(w, v, &s);
    return 1;
}

int ui_code_undo(ui_widget *w)
{
    code_view *v = code__view_of(w, "ui_code_undo");
    return v == NULL ? -1 : code__undo(w, v, false);
}

int ui_code_redo(ui_widget *w)
{
    code_view *v = code__view_of(w, "ui_code_redo");
    return v == NULL ? -1 : code__undo(w, v, true);
}

bool ui_code_can_undo(ui_widget *w)
{
    code_view *v = code__view_of(w, "ui_code_can_undo");
    return v != NULL && code_buf_can_undo(v->buf);
}

bool ui_code_can_redo(ui_widget *w)
{
    code_view *v = code__view_of(w, "ui_code_can_redo");
    return v != NULL && code_buf_can_redo(v->buf);
}

// ---- Highlighting --------------------------------------------------------------------

int ui_code_set_language(ui_widget *w, const char *name)
{
    code_view *v = code__view_of(w, "ui_code_set_language");
    if (v == NULL)
        return -1;
    const code_lang *lang = NULL;
    if (name != NULL && (lang = code_lang_find(name)) == NULL)
        return ui__fail("ui_code_set_language", EINVAL, "unknown language \"%s\"", name);
    code_syn_set_lang(v->syn, lang);
    code_fold_reset(v->fold);   // the regions are the language's
    code_snap s;
    code__snap(v, &s);
    code__finish(w, v, &s);   // the bracket match may differ
    ui_widget_invalidate(w);
    return 0;
}

const char *ui_code_language(ui_widget *w)
{
    code_view *v = code__view_of(w, "ui_code_language");
    const code_lang *l = v == NULL ? NULL : code_syn_lang(v->syn);
    return l == NULL ? NULL : l->name;
}

int ui_code_set_class_color(ui_widget *w, ui_code_class cls, int color)
{
    code_view *v = code__view_of(w, "ui_code_set_class_color");
    if (v == NULL)
        return -1;
    if ((int)cls < 0 || cls >= UI_CODE_CLASS_COUNT || color < 0 || color > 15)
        return ui__fail("ui_code_set_class_color", EINVAL, "class %d, color %d", (int)cls, color);
    v->class_color[cls] = (int8_t)color;
    ui_widget_invalidate(w);
    return 0;
}

int ui_code_set_class_style(ui_widget *w, ui_code_class cls, bool bold)
{
    code_view *v = code__view_of(w, "ui_code_set_class_style");
    if (v == NULL)
        return -1;
    if ((int)cls < 0 || cls >= UI_CODE_CLASS_COUNT)
        return ui__fail("ui_code_set_class_style", EINVAL, "class %d", (int)cls);
    if (bold)
        v->class_bold |= (uint16_t)(1u << cls);
    else
        v->class_bold &= (uint16_t)~(1u << cls);
    ui_widget_invalidate(w);
    return 0;
}

int ui_code_toggle_comment(ui_widget *w)
{
    code_view *v = code__view_of(w, "ui_code_toggle_comment");
    if (v == NULL)
        return -1;
    return code__toggle_comment(w, v) < 0 ? -1 : 0;
}

// ---- Find and replace ----------------------------------------------------------------

// Search from the selection (forward: from its start when `again` is false,
// so a selected match is found again; from its end otherwise; backward:
// before its start) and select what is found.
int code__find(ui_widget *w, code_view *v, bool again, bool backward)
{
    if (v->needle == NULL)
        return 0;
    ui_code_pos a, b, from, to;
    code__sel(v, &a, &b);
    unsigned flags = (v->find_flags & ~(unsigned)UI_CODE_BACKWARD)
                     | (backward ? UI_CODE_BACKWARD : 0);
    ui_code_pos start = backward ? a : again ? b : a;
    int r = code_buf_find(v->buf, v->needle, start, flags, &from, &to, NULL);
    if (r <= 0)
        return r;
    code_snap s;
    code__snap(v, &s);
    v->anchor = backward ? to : from;
    v->cur = backward ? from : to;
    v->goal = -1;
    code_buf_break_run(v->buf);
    code__finish(w, v, &s);
    v->have_match = true;
    v->match_a = from;
    v->match_b = to;
    return 1;
}

static int set_needle(code_view *v, const char *fn, const char *needle, unsigned flags)
{
    if (flags & ~(unsigned)(UI_CODE_BACKWARD | UI_CODE_ICASE | UI_CODE_WORD))
        return ui__fail(fn, EINVAL, "unknown flags 0x%x", flags);
    if (needle == NULL || needle[0] == '\0' || strchr(needle, '\n') != NULL
        || !ui__utf8_valid(needle))
        return ui__fail(fn, EINVAL, "empty needle, or one with a line break or bad UTF-8");
    char *copy = strdup(needle);
    if (copy == NULL)
        return ui__fail(fn, ENOMEM, "out of memory");
    free(v->needle);
    v->needle = copy;
    v->find_flags = flags;
    v->have_match = false;
    return 0;
}

int ui_code_find(ui_widget *w, const char *needle, unsigned flags)
{
    code_view *v = code__view_of(w, "ui_code_find");
    if (v == NULL || set_needle(v, "ui_code_find", needle, flags) != 0)
        return -1;
    return code__find(w, v, false, flags & UI_CODE_BACKWARD);
}

int ui_code_find_again(ui_widget *w, bool backward)
{
    code_view *v = code__view_of(w, "ui_code_find_again");
    return v == NULL ? -1 : code__find(w, v, true, backward);
}

int ui_code_replace(ui_widget *w, const char *repl)
{
    code_view *v = code__view_of(w, "ui_code_replace");
    if (v == NULL)
        return -1;
    if (repl == NULL || !ui__utf8_valid(repl))
        return ui__fail("ui_code_replace", EINVAL, "invalid UTF-8");
    if (v->needle == NULL)
        return 0;
    ui_code_pos a, b;
    code__sel(v, &a, &b);
    if (v->have_match && code_buf_cmp(a, v->match_a) == 0 && code_buf_cmp(b, v->match_b) == 0) {
        code_snap s;
        code__snap(v, &s);
        if (code__replace(v, a, b, repl, CODE_EDIT_BLOCK) != 0)
            return -1;
        code__finish(w, v, &s);
    }
    return code__find(w, v, true, v->find_flags & UI_CODE_BACKWARD);
}

int ui_code_replace_all(ui_widget *w, const char *needle, const char *repl, unsigned flags)
{
    code_view *v = code__view_of(w, "ui_code_replace_all");
    if (v == NULL || set_needle(v, "ui_code_replace_all", needle, flags) != 0)
        return -1;
    if (repl == NULL || !ui__utf8_valid(repl))
        return ui__fail("ui_code_replace_all", EINVAL, "invalid UTF-8");
    code_snap s;
    code__snap(v, &s);
    int n = code_buf_replace_all(v->buf, needle, repl, flags);
    if (n < 0)
        return ui__fail("ui_code_replace_all", errno, "replacing: %s", strerror(errno));
    v->anchor = v->cur;   // clamped by finish
    code__finish(w, v, &s);
    return n;
}

int ui_code_set_vi(ui_widget *w, bool on)
{
    code_view *v = code__view_of(w, "ui_code_set_vi");
    return v == NULL ? -1 : code__vi_set(w, v, on);
}

bool ui_code_vi(ui_widget *w)
{
    code_view *v = code__view_of(w, "ui_code_vi");
    return v != NULL && v->vh != NULL;
}

int ui_code_vi_status(ui_widget *w, ui_code_vi_info *s)
{
    code_view *v = code__view_of(w, "ui_code_vi_status");
    if (v == NULL)
        return -1;
    if (s == NULL) {
        ui__fail("ui_code_vi_status", EINVAL, "no status buffer");
        return -1;
    }
    return code__vi_status(v, s);
}
