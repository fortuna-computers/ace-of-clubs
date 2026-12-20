// Text area (task 9.2.11): the text field's keys and mouse over rows of
// text, with word wrap or a horizontal scrollbar. The buffer is ui_edit.c
// and the layout ui_rows.c (both pure); this file maps keys and the mouse
// to them and draws the result.
//
// As in the field, the text lives in w->text and the ui_edit borrows it for
// each message (`sync_in`, `sync_out`). One code point is one font cell.
// The whole text is laid out again on every change of text or width: fine
// at the default 16 KB, measure before optimizing.
#include "ui_internal.h"
#include "ui_hid.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>


#define BORDER 2              // the sunken bevel
#define PAD 3                 // between the widget's edge and the text (the default)
#define DEFAULT_MAX 16384
#define FIT_CELLS 40
#define FIT_ROWS 6
#define WHEEL_ROWS 3

typedef struct {
    ui_edit ed;
    ui_rows rows;
    bool wrap, readonly;
    bool at_row_end;          // the cursor sits at the end of a wrapped row
    bool dragging;            // the left button went down on the area
    bool by_word;             // ... with a double-click: the drag extends by words
    size_t word_from, word_to;   // the double-clicked word (bytes)
    bool vshown, hshown;
    ui__caret caret;          // the blinking caret
    int top;                  // first visible row
    int left;                 // first visible cell (NOWRAP)
    int goal;                 // the column Up/Down keep; -1: none
    ui_widget *vbar, *hbar;
    bool own_menu;            // the built-in Cut/Copy/Paste menu is open
    size_t rep_cur, rep_anchor;   // the selection when the message came: UI_AREA_CURSOR if it differs
    // What the last paint showed (16.28c): a signature per visible row and the view it was
    // for, so an edit repaints only the rows that changed.
    uint32_t *sig;
    int sig_n, sig_top, sig_left, sig_w, sig_h, sig_cells;
    bool sig_shown;           // sig is valid
    bool themed;              // th is in force (ui_area_set_theme)
    ui_text_theme th;
    int pad_extra;            // the theme's margin: added to PAD (0 by default; zero-initialized)
    int spacing;              // extra px under every row
} area;

static int area_proc(ui_widget *w, int msg, void *arg);

// The background: the theme's while it is on and the widget is enabled; else the field's or,
// for a read-only or disabled area, the face's.
static int bg_color(ui_widget *w, const area *a)
{
    if (a->themed && ui_widget_enabled(w))
        return a->th.bg;
    return ui_color(ui_widget_enabled(w) && !a->readonly ? UI_COLOR_FIELD : UI_COLOR_FACE);
}

// The space between the widget's edge and the text.
static int padv(const area *a)
{
    return PAD + a->pad_extra;
}

// The height of a row: the font's cell plus the theme's spacing (18.7.1b).
static int rowh(ui_widget *w, const area *a)
{
    return ui_font_height(w) + a->spacing;
}

static area *sync_in(ui_widget *w)
{
    area *a = ui_widget_data(w);
    a->ed.text = w->text;
    a->rep_cur = a->ed.cur;
    a->rep_anchor = a->ed.anchor;
    return a;
}

static void sync_out(ui_widget *w, area *a)
{
    w->text = a->ed.text;
}

// ---- Geometry ------------------------------------------------------------------------

static int text_right(ui_widget *w, const area *a)
{
    return w->w - (a->vshown ? BORDER + UI_SCROLL_SIZE : padv(a));
}

static int text_bottom(ui_widget *w, const area *a)
{
    return w->h - (a->hshown ? BORDER + UI_SCROLL_SIZE : padv(a));
}

static int vis_cells(ui_widget *w, const area *a)
{
    int n = (text_right(w, a) - padv(a)) / ui__cell_w(w);
    return n < 1 ? 1 : n;
}

static int vis_rows(ui_widget *w, const area *a)
{
    int n = (text_bottom(w, a) - padv(a)) / rowh(w, a);
    return n < 1 ? 1 : n;
}

static int top_max(ui_widget *w, const area *a)
{
    int n = a->rows.n - vis_rows(w, a);
    return n > 0 ? n : 0;
}

static int left_max(ui_widget *w, const area *a)
{
    int n = a->rows.widest + 1 - vis_cells(w, a);
    return a->wrap || n < 0 ? 0 : n;
}

// ---- Layout and scrollbars -----------------------------------------------------------

// Move a bar only when its place changes: a move repaints what lies behind it.
static void move_bar(ui_widget *bar, int x, int y, int w, int h)
{
    if (bar->x != x || bar->y != y || bar->w != w || bar->h != h)
        ui_widget_move(bar, x, y, w, h);
}

static void place_bars(ui_widget *w, area *a)
{
    int inner_w = w->w - 2 * BORDER, inner_h = w->h - 2 * BORDER;
    if (a->vshown)
        move_bar(a->vbar, w->w - BORDER - UI_SCROLL_SIZE, BORDER, UI_SCROLL_SIZE,
                 inner_h - (a->hshown ? UI_SCROLL_SIZE : 0) > 0
                     ? inner_h - (a->hshown ? UI_SCROLL_SIZE : 0) : 1);
    if (a->hshown)
        move_bar(a->hbar, BORDER, w->h - BORDER - UI_SCROLL_SIZE,
                 inner_w - (a->vshown ? UI_SCROLL_SIZE : 0) > 0
                     ? inner_w - (a->vshown ? UI_SCROLL_SIZE : 0) : 1,
                 UI_SCROLL_SIZE);
    if (a->vbar->hidden == a->vshown)
        ui_widget_show(a->vbar, a->vshown);
    if (a->hbar->hidden == a->hshown)
        ui_widget_show(a->hbar, a->hshown);
}

// Lay the text out again for the current size: the bars show only when
// needed (once shown during this pass, one stays: no flip-flopping), the
// text narrows for the vertical one. Keeps top and left in range and the
// bars in line.
static void relayout(ui_widget *w, area *a)
{
    if (a->vbar == NULL)
        return;
    const char *s = ui__edit_str(&a->ed);
    bool v = false, h = false;
    for (int pass = 0; pass < 3; pass++) {
        a->vshown = v;
        a->hshown = h;
        if (ui__rows_layout(&a->rows, s, vis_cells(w, a), a->wrap) != 0) {
            ui__out_of_memory("ui_area");
            return;
        }
        bool nv = v || a->rows.n > vis_rows(w, a);
        bool nh = h || (!a->wrap && a->rows.widest > vis_cells(w, a));
        if (nv == v && nh == h)
            break;
        v = nv;
        h = nh;
    }
    if (a->top > top_max(w, a))
        a->top = top_max(w, a);
    if (a->left > left_max(w, a))
        a->left = left_max(w, a);
    place_bars(w, a);
    ui_scroll_set(a->vbar, 0, a->rows.n, vis_rows(w, a), a->top);
    ui_scroll_set(a->hbar, 0, a->rows.widest + 1, vis_cells(w, a), a->left);
}

static int cursor_row(const area *a)
{
    return ui__rows_find(&a->rows, ui__edit_str(&a->ed), a->ed.cur, a->at_row_end);
}

// Scroll only as much as needed to show the cursor.
static void show_cursor(ui_widget *w, area *a)
{
    if (a->vbar == NULL)
        return;
    int row = cursor_row(a), vr = vis_rows(w, a);
    if (row < a->top)
        a->top = row;
    else if (row >= a->top + vr)
        a->top = row - vr + 1;
    if (!a->wrap) {
        int col = ui__rows_col(&a->rows, ui__edit_str(&a->ed), row, a->ed.cur), vc = vis_cells(w, a);
        if (col < a->left)
            a->left = col;
        else if (col > a->left + vc)
            a->left = col - vc;
    }
    if (a->top > top_max(w, a))
        a->top = top_max(w, a);
    if (a->left > left_max(w, a))
        a->left = left_max(w, a);
    ui_scroll_set_value(a->vbar, a->top);
    ui_scroll_set_value(a->hbar, a->left);
}

// Scroll to row t (clamped).
static void invalidate_changes(ui_widget *w, area *a);

static void set_top(ui_widget *w, area *a, int t)
{
    int max = top_max(w, a);
    t = t < 0 ? 0 : t > max ? max : t;
    if (t == a->top)
        return;
    a->top = t;
    ui_scroll_set_value(a->vbar, t);
    invalidate_changes(w, a);
}

static uint32_t row_sig(const ui_widget *w, const area *a, int k, bool focused);
static ui_rect caret_rect(ui_widget *w, const area *a);
static bool rows_shown(ui_widget *w, const area *a, int *vr);

// After a change: repaint only what differs from the last paint (rows whose
// text or selection changed, the old and the new caret), or everything when
// the view moved or was resized.
static void invalidate_changes(ui_widget *w, area *a)
{
    int vr;
    bool focused = ui_widget_enabled(w) && ui_widget_has_focus(w);
    if (!rows_shown(w, a, &vr) || !a->sig_shown || a->sig_n != vr || a->sig_w != w->w
        || a->sig_h != w->h || a->sig_cells != vis_cells(w, a)) {
        ui_widget_invalidate(w);
        return;
    }
    int fh = rowh(w, a), cw = ui__cell_w(w), right = text_right(w, a);
    ui_rect old = a->caret.r;
    if (!ui__empty(old))
        ui_widget_invalidate_rect(w, old.x, old.y, old.w, old.h);   // moves with the contents
    int dtop = a->top - a->sig_top, dleft = a->left - a->sig_left;
    if (dtop != 0 || dleft != 0) {
        // The card moves the pixels; only the strip scrolled in is painted (16.28d).
        ui__scroll_area(w, (ui_rect){ padv(a), padv(a), vis_cells(w, a) * cw, vr * fh }, dleft * cw,
                        dtop * fh, bg_color(w, a));
        if (dtop > 0 && dtop < vr)
            memmove(a->sig, a->sig + dtop, (size_t)(vr - dtop) * sizeof *a->sig);
        if (dtop < 0 && -dtop < vr)
            memmove(a->sig - dtop, a->sig, (size_t)(vr + dtop) * sizeof *a->sig);
        int gap = dtop > 0 ? dtop : -dtop;
        gap = gap > vr ? vr : gap;
        for (int i = 0; i < gap; i++)   // rows scrolled in: not known yet
            a->sig[dtop > 0 ? vr - 1 - i : i] = 0;
        a->sig_top = a->top;
        a->sig_left = a->left;
    }
    for (int i = 0; i < vr; i++) {
        int k = a->top + i;
        if (row_sig(w, a, k, focused) != a->sig[i])
            ui_widget_invalidate_rect(w, BORDER, padv(a) + i * fh, right - BORDER, fh);
    }
    ui_rect now = caret_rect(w, a);
    if (!ui__empty(now))
        ui_widget_invalidate_rect(w, now.x, now.y, now.w, now.h);
}

static void relayout_and_show(ui_widget *w, area *a)
{
    relayout(w, a);
    show_cursor(w, a);
    invalidate_changes(w, a);
}

static void bar_changed(ui_widget *bar, int event, void *arg, void *user)
{
    ui_widget *w = user;
    area *a = ui_widget_data(w);
    (void)event;
    (void)arg;
    if (bar == a->vbar)
        a->top = ui_scroll_value(bar);
    else
        a->left = ui_scroll_value(bar);
    invalidate_changes(w, a);
}

// ---- Blink ---------------------------------------------------------------------------

// ---- Painting ------------------------------------------------------------------------

// Draw the code points of s[from, to) that start at cell col_from of their
// row, only the cells inside the view [left, left + vis); a tab is drawn
// as spaces. y is the row's top. The text carries its background (bg), so a
// repainted row is never blank in between. Returns the cell after the last
// one drawn, or col_from when nothing was.
static void draw_run(ui_widget *w, const area *a, const char *s, size_t from, size_t to,
                     int col_from, int y, int fg, int bg)
{
    if (to <= from)
        return;
    int left = a->left, vis = vis_cells(w, a), cw = ui__cell_w(w);
    char *buf = malloc((to - from) * 8 + 1);
    if (buf == NULL)
        return;
    size_t n = 0;
    int col = col_from, first = -1;
    for (size_t i = from; i < to; i = ui__utf8_next(s, i)) {
        int wd = s[i] == '\t' ? 8 - col % 8 : 1;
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
    if (n > 0)
        ui_draw_text(w, padv(a) + (first - left) * cw, y, buf, fg, bg);
    free(buf);
}

static size_t clamp_to(size_t v, size_t lo, size_t hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

// Row k's text range [rs, re) and the part of it that is selected [sa, sb).
static void row_parts(const area *a, int k, bool focused, size_t *rs, size_t *re, size_t *sa,
                      size_t *sb)
{
    const char *s = ui__edit_str(&a->ed);
    *rs = a->rows.start[k];
    *re = ui__rows_end(&a->rows, s, k);
    *sa = *sb = *rs;
    if (focused) {
        size_t lo, hi;
        ui__edit_range(&a->ed, &lo, &hi);
        *sa = clamp_to(lo, *rs, *re);
        *sb = clamp_to(hi, *rs, *re);
    }
}

// What row k looks like, as a number: its text and which part is selected.
static uint32_t row_sig(const ui_widget *w, const area *a, int k, bool focused)
{
    (void)w;
    if (k >= a->rows.n)
        return 0;
    size_t rs, re, sa, sb;
    row_parts(a, k, focused, &rs, &re, &sa, &sb);
    const unsigned char *s = (const unsigned char *)ui__edit_str(&a->ed);
    uint32_t h = 2166136261u;
    for (size_t i = rs; i < re; i++)
        h = (h ^ s[i]) * 16777619u;
    if (sb > sa) {   // an empty selection (the cursor alone) draws nothing
        h = (h ^ (uint32_t)(sa - rs)) * 16777619u;
        h = (h ^ (uint32_t)(sb - rs)) * 16777619u;
    }
    return h | 1u;   // never 0: a missing row
}

// The rows the view shows: *vr of them (the rows past the text are blank).
static bool rows_shown(ui_widget *w, const area *a, int *vr)
{
    *vr = vis_rows(w, a);
    return a->vbar != NULL;
}

static void paint_row(ui_widget *w, const area *a, int k, int y, bool focused, int fg, int bg)
{
    const char *s = ui__edit_str(&a->ed);
    size_t rs, re, sa, sb;
    row_parts(a, k, focused, &rs, &re, &sa, &sb);
    int cw = ui__cell_w(w), left = a->left, vis = vis_cells(w, a);
    int ca = ui__rows_col(&a->rows, s, k, sa), cb = ui__rows_col(&a->rows, s, k, sb);
    int hl = a->themed ? a->th.sel_bg : ui_color(UI_COLOR_HIGHLIGHT);
    int ht = a->themed ? a->th.sel_fg : ui_color(UI_COLOR_HIGHLIGHT_TEXT);
    draw_run(w, a, s, rs, sa, 0, y, fg, bg);
    draw_run(w, a, s, sa, sb, ca, y, ht, hl);
    draw_run(w, a, s, sb, re, cb, y, fg, bg);
    // The rest of the row, past its text.
    int end = ui__rows_col(&a->rows, s, k, re);
    end = end < left ? left : end > left + vis ? left + vis : end;
    int x = padv(a) + (end - left) * cw, right = text_right(w, a);
    if (right > x)
        ui_draw_rect(w, x, y, right - x, rowh(w, a), bg, true);
}

// The caret's cell in widget coordinates (w 0: it is not in view).
static ui_rect caret_rect(ui_widget *w, const area *a)
{
    ui_rect none = { 0, 0, 0, 0 };
    if (!ui_widget_enabled(w) || !ui_widget_has_focus(w) || a->vbar == NULL)
        return none;
    int cw = ui__cell_w(w), fh = rowh(w, a), vr = vis_rows(w, a);
    int row = cursor_row(a);
    int col = ui__rows_col(&a->rows, ui__edit_str(&a->ed), row, a->ed.cur) - a->left;
    if (row < a->top || row >= a->top + vr || col < 0 || col > vis_cells(w, a))
        return none;
    return (ui_rect){ padv(a) + col * cw, padv(a) + (row - a->top) * fh, 1, ui_font_height(w) };
}

static void paint(ui_widget *w, area *a)
{
    bool enabled = ui_widget_enabled(w);
    ui__caret_sync(w, &a->caret, false);
    int fh = rowh(w, a);
    int bg = bg_color(w, a);
    bool focused = enabled && ui_widget_has_focus(w);
    int fg = enabled && a->themed ? a->th.fg : ui_color(enabled ? UI_COLOR_FIELD_TEXT : UI_COLOR_TEXT_DISABLED);
    int vr = vis_rows(w, a), shown = 0;
    // Rows first, each with its own background; then only what no row covers
    // (the padding, the space below the last row), so a repainted row is
    // never blank in between.
    for (int i = 0; i < vr && a->top + i < a->rows.n; i++, shown++)
        paint_row(w, a, a->top + i, padv(a) + i * fh, focused, fg, bg);
    int inner_w = w->w - 2 * BORDER, rows_end = padv(a) + shown * fh;
    ui_draw_rect(w, BORDER, BORDER, inner_w, padv(a) - BORDER, bg, true);
    ui_draw_rect(w, BORDER, padv(a), padv(a) - BORDER, rows_end - padv(a), bg, true);
    if (!a->vshown)
        ui_draw_rect(w, w->w - padv(a), padv(a), padv(a) - BORDER, rows_end - padv(a), bg, true);
    ui_draw_rect(w, BORDER, rows_end, inner_w, w->h - BORDER - rows_end, bg, true);
    ui_draw_bevel(w, 0, 0, w->w, w->h, true);
    if (a->vshown && a->hshown)
        ui_draw_rect(w, w->w - BORDER - UI_SCROLL_SIZE, w->h - BORDER - UI_SCROLL_SIZE,
                     UI_SCROLL_SIZE, UI_SCROLL_SIZE, ui_color(UI_COLOR_FACE), true);
    ui_rect cr = caret_rect(w, a);
    a->caret.r = cr;
    if (!ui__empty(cr) && a->caret.on)
        ui_draw_line(w, cr.x, cr.y, cr.x, cr.y + cr.h - 1,
                     a->themed ? a->th.fg : ui_color(UI_COLOR_FIELD_TEXT));
    // Remember what is shown, for invalidate_changes.
    uint32_t *sig = realloc(a->sig, (size_t)vr * sizeof *sig);
    if (sig != NULL) {
        a->sig = sig;
        for (int i = 0; i < vr; i++)
            sig[i] = row_sig(w, a, a->top + i, focused);
        a->sig_n = vr;
        a->sig_top = a->top;
        a->sig_left = a->left;
        a->sig_w = w->w;
        a->sig_h = w->h;
        a->sig_cells = vis_cells(w, a);
        a->sig_shown = true;
    } else {
        a->sig_shown = false;
    }
}

// ---- Text that comes in --------------------------------------------------------------

// A copy of s without '\r' (so "\r\n" becomes "\n"); NULL: out of memory.
static char *without_cr(const char *s)
{
    char *c = malloc(strlen(s) + 1);
    if (c == NULL)
        return NULL;
    char *d = c;
    for (; *s != '\0'; s++)
        if (*s != '\r')
            *d++ = *s;
    *d = '\0';
    return c;
}

// ---- Editing -------------------------------------------------------------------------

// After a change by the user: hand the text back, lay it out, keep the
// cursor in view, show it, and tell the program if the text changed (last:
// the callback may destroy the widget).
static void done(ui_widget *w, area *a, bool changed)
{
    sync_out(w, a);
    relayout_and_show(w, a);
    ui__caret_sync(w, &a->caret, true);
    bool moved = a->ed.cur != a->rep_cur || a->ed.anchor != a->rep_anchor;
    a->rep_cur = a->ed.cur;
    a->rep_anchor = a->ed.anchor;
    if (moved)
        ui_emit(w, UI_AREA_CURSOR, NULL);
    if (changed)
        ui_emit(w, UI_CHANGED, NULL);
}

// typed: the text comes from the keyboard (a run of it is one undo step),
// else a paste.
static void put(ui_widget *w, area *a, const char *utf8, bool typed)
{
    int err = typed ? ui__edit_type(&a->ed, utf8) : ui__edit_insert(&a->ed, utf8);
    if (err == ENOMEM)
        ui__out_of_memory("ui_area");
    sync_out(w, a);
    a->at_row_end = false;
    a->goal = -1;
    done(w, a, err == 0);
}

static bool soft_end(const area *a, int row, size_t byte)
{
    return row + 1 < a->rows.n && a->rows.start[row + 1] == byte;
}

// Move the cursor `dr` rows at the goal column (taken from where it is now
// when none). Returns whether it lands at a wrapped row's end.
static bool vmove(area *a, int dr, bool extend)
{
    const char *s = ui__edit_str(&a->ed);
    int row = cursor_row(a);
    if (a->goal < 0)
        a->goal = ui__rows_col(&a->rows, s, row, a->ed.cur);
    int r2 = row + dr;
    r2 = r2 < 0 ? 0 : r2 >= a->rows.n ? a->rows.n - 1 : r2;
    size_t byte = ui__rows_byte(&a->rows, s, r2, a->goal);
    ui__edit_move(&a->ed, byte, extend);
    return soft_end(a, r2, byte);
}

// Enter, or Ctrl+Enter: UI_ACTIVATE; with no callback on to the window's
// default widget.
static bool activate(ui_widget *w, const ui_key *k)
{
    if (ui_emit(w, UI_ACTIVATE, NULL) > 0)
        return true;
    ui_key copy = *k;
    return ui__window_default_key(w, &copy) > 0;
}

// ---- Clipboard ---------------------------------------------------------------------

static int paste(ui_widget *w, area *a)
{
    char *text = ui__edit_paste_text(&a->ed, true);
    if (text == NULL)
        return -1;
    int r = 0;
    if (text[0] != '\0') {
        put(w, a, text, false);
        r = 1;
    }
    free(text);
    return r;
}

// UI_MSG_EDIT: 1 done, 0 not applicable, -1 a clipboard error (logged).
static int edit_cmd(ui_widget *w, area *a, ui_edit_cmd cmd)
{
    ui_edit *e = &a->ed;
    size_t s0, s1;
    ui__edit_range(e, &s0, &s1);
    switch (cmd) {
    case UI_EDIT_CUT:
    case UI_EDIT_COPY: {
        if (s0 == s1 || (cmd == UI_EDIT_CUT && a->readonly))
            return 0;
        if (ui_clip_set_text(ui__edit_str(e) + s0, s1 - s0) < 0)
            return -1;
        if (cmd == UI_EDIT_COPY)
            return 1;
        bool changed = false;
        if (ui__edit_delete(e, 1, false, &changed) == ENOMEM)
            ui__out_of_memory("ui_area");
        a->at_row_end = false;
        a->goal = -1;
        done(w, a, changed);
        return 1;
    }
    case UI_EDIT_PASTE:
        return a->readonly ? 0 : paste(w, a);
    case UI_EDIT_SELECT_ALL:
        ui__edit_select(e, 0, ui__edit_len(e));
        a->at_row_end = false;
        a->goal = -1;
        done(w, a, false);
        return 1;
    case UI_EDIT_UNDO:
    case UI_EDIT_REDO: {
        if (a->readonly)
            return 0;
        bool changed = false;
        int err = cmd == UI_EDIT_UNDO ? ui__edit_undo(e, &changed) : ui__edit_redo(e, &changed);
        if (err == ENOMEM)
            ui__out_of_memory("ui_area");
        if (!changed)
            return 0;
        a->at_row_end = false;
        a->goal = -1;
        done(w, a, true);
        return 1;
    }
    }
    return 0;
}

// UI_MSG_CAN_EDIT: would edit_cmd do something now?
static int can_edit(const area *a, ui_edit_cmd cmd)
{
    bool sel = ui__edit_has_selection(&a->ed);
    switch (cmd) {
    case UI_EDIT_CUT:
        return sel && !a->readonly;
    case UI_EDIT_COPY:
        return sel;
    case UI_EDIT_PASTE:
        return !a->readonly;
    case UI_EDIT_SELECT_ALL:
        return 1;
    case UI_EDIT_UNDO:
        return !a->readonly && ui__edit_can_undo(&a->ed);
    case UI_EDIT_REDO:
        return !a->readonly && ui__edit_can_redo(&a->ed);
    }
    return 0;
}

// UI_MSG_CONTEXT: the program's UI_CONTEXT callback, or the built-in menu.
static int context(ui_widget *w, area *a, const ui_context *c)
{
    if (ui_emit(w, UI_CONTEXT, (void *)c) == 1)
        return 1;
    if (!ui_widget_has_focus(w))
        ui_widget_focus(w);
    bool sel = ui__edit_has_selection(&a->ed);
    if (ui__clip_menu_undo(w, c, can_edit(a, UI_EDIT_UNDO), sel && !a->readonly, sel,
                           !a->readonly) == 0)
        a->own_menu = true;
    return 1;
}

static bool key_down(ui_widget *w, area *a, const ui_key *k)
{
    ui_edit *e = &a->ed;
    int cmd = ui__undo_key(k);
    if (cmd < 0 && !(k->mods & ~(UI_MOD_SHIFT | UI_MOD_CTRL)))
        cmd = ui__clip_key(k);
    if (cmd >= 0) {
        edit_cmd(w, a, (ui_edit_cmd)cmd);
        return true;
    }
    if (k->mods & ~(UI_MOD_SHIFT | UI_MOD_CTRL))
        return false;
    bool shift = k->mods & UI_MOD_SHIFT, ctrl = k->mods & UI_MOD_CTRL;
    const char *s = ui__edit_str(e);
    size_t a0, b0;
    ui__edit_range(e, &a0, &b0);
    bool changed = false, vertical = false, at_end = false;
    int row = cursor_row(a), page = vis_rows(w, a) - 1 > 0 ? vis_rows(w, a) - 1 : 1;
    switch (k->hid) {
    case HID_LEFT:
        if (!shift && !ctrl && a0 != b0)
            ui__edit_move(e, a0, false);
        else
            ui__edit_move(e, ctrl ? ui__edit_word_prev(e, e->cur) : ui__utf8_prev(s, e->cur),
                          shift);
        break;
    case HID_RIGHT:
        if (!shift && !ctrl && a0 != b0)
            ui__edit_move(e, b0, false);
        else
            ui__edit_move(e, ctrl ? ui__edit_word_next(e, e->cur) : ui__utf8_next(s, e->cur),
                          shift);
        break;
    case HID_UP:
    case HID_DOWN:
        if (ctrl)
            return false;
        vertical = true;
        at_end = vmove(a, k->hid == HID_UP ? -1 : 1, shift);
        break;
    case HID_PAGEUP:
    case HID_PAGEDOWN: {
        if (ctrl)
            return false;
        int dir = k->hid == HID_PAGEUP ? -1 : 1;
        vertical = true;
        at_end = vmove(a, dir * page, shift);
        set_top(w, a, a->top + dir * page);
        break;
    }
    case HID_HOME:
        ui__edit_move(e, ctrl ? 0 : a->rows.start[row], shift);
        break;
    case HID_END: {
        size_t to = ctrl ? ui__edit_len(e) : ui__rows_end(&a->rows, s, row);
        ui__edit_move(e, to, shift);
        at_end = !ctrl && soft_end(a, row, to);
        break;
    }
    case HID_BACKSPACE:
    case HID_DELETE:
        if (a->readonly)
            return false;
        if (ui__edit_delete(e, k->hid == HID_BACKSPACE ? -1 : 1, ctrl, &changed) == ENOMEM)
            ui__out_of_memory("ui_area");
        break;
    case HID_A:
        if (!ctrl || shift)
            return false;
        ui__edit_select(e, 0, ui__edit_len(e));
        break;
    case HID_ENTER:
    case HID_KP_ENTER:
        if (ctrl || a->readonly)
            return activate(w, k);
        put(w, a, "\n", true);
        return true;
    case HID_TAB:
        if (ctrl) {
            ui__focus_next(ui__root(w), shift ? -1 : 1);
            return true;
        }
        if (a->readonly || shift)
            return false;
        put(w, a, "\t", true);
        return true;
    default:
        return false;
    }
    if (!vertical)
        a->goal = -1;
    a->at_row_end = at_end;
    done(w, a, changed);
    return true;
}

// ---- Mouse ---------------------------------------------------------------------------

// The byte under the pointer: with round, the nearest boundary (a cursor
// place; *at_end: at a wrapped row's end), else the start of the character
// under it. Past the top or bottom edge it is one row beyond the view, and
// past a side one cell, so dragging scrolls a step per motion event; below
// the last row it is the text's end.
static size_t hit(ui_widget *w, area *a, const ui_mouse *m, bool round, bool *at_end)
{
    const char *s = ui__edit_str(&a->ed);
    int fh = rowh(w, a), cw = ui__cell_w(w), vc = vis_cells(w, a), vr = vis_rows(w, a);
    int row;
    if (m->y < padv(a))
        row = a->top - 1;
    else if (m->y >= text_bottom(w, a))
        row = a->top + vr;
    else
        row = a->top + (m->y - padv(a)) / fh;
    *at_end = false;
    if (row < 0)
        return 0;
    if (row >= a->rows.n)
        return ui__edit_len(&a->ed);
    int col;
    if (m->x < padv(a))
        col = a->left > 0 ? a->left - 1 : 0;
    else if (m->x >= text_right(w, a))
        col = a->left + vc + (round ? 1 : 0);
    else
        col = a->left + (m->x - padv(a) + (round ? cw / 2 : 0)) / cw;
    size_t byte = ui__rows_byte(&a->rows, s, row, col);
    size_t first = a->rows.start[row];
    if (round) {
        *at_end = soft_end(a, row, byte);
        return byte;
    }
    // ui__rows_byte rounds inside a tab, and a wrapped row's end is the next
    // row's start: step back to the character the column lies in.
    if (byte > first && (ui__rows_col(&a->rows, s, row, byte) > col || soft_end(a, row, byte)))
        byte = ui__utf8_prev(s, byte);
    return byte;
}

// Put the cursor where the pointer is (see hit).
static void mouse(ui_widget *w, area *a, const ui_mouse *m, bool extend)
{
    bool at_end;
    size_t byte = hit(w, a, m, true, &at_end);
    ui__edit_move(&a->ed, byte, extend);
    a->at_row_end = at_end;
    a->goal = -1;
    done(w, a, false);
}

// The word-class run (ui__edit_word_at) of the character under the pointer.
static void word_under(ui_widget *w, area *a, const ui_mouse *m, size_t *from, size_t *to)
{
    bool at_end;
    ui__edit_word_at(&a->ed, hit(w, a, m, false, &at_end), from, to);
}

static void select_words(ui_widget *w, area *a, size_t anchor, size_t cur)
{
    ui__edit_select(&a->ed, anchor, cur);
    a->at_row_end = false;
    a->goal = -1;
    done(w, a, false);
}

// A double-click: select the word under the pointer, cursor at its end.
static void mouse_double(ui_widget *w, area *a, const ui_mouse *m)
{
    word_under(w, a, m, &a->word_from, &a->word_to);
    a->by_word = true;
    select_words(w, a, a->word_from, a->word_to);
}

// A drag after a double-click: the selection grows by whole words and always
// holds the double-clicked one.
static void mouse_word_drag(ui_widget *w, area *a, const ui_mouse *m)
{
    size_t from, to;
    word_under(w, a, m, &from, &to);
    if (from < a->word_from)
        select_words(w, a, a->word_to, from);
    else if (to > a->word_to)
        select_words(w, a, a->word_from, to);
    else
        select_words(w, a, a->word_from, a->word_to);
}

// ---- The proc ------------------------------------------------------------------------

static int area_proc(ui_widget *w, int msg, void *arg)
{
    area *a = sync_in(w);
    switch (msg) {
    case UI_MSG_DESTROY:
        ui__caret_stop(&a->caret);
        ui__rows_free(&a->rows);
        free(a->sig);
        ui__edit_free(&a->ed);
        return 1;
    case UI_MSG_FIT: {
        ui_size *s = arg;
        s->w = FIT_CELLS * ui__cell_w(w) + padv(a) + BORDER + UI_SCROLL_SIZE;
        s->h = FIT_ROWS * rowh(w, a) + 2 * padv(a);
        return 1;
    }
    case UI_MSG_PAINT:
        paint(w, a);
        return 1;
    case UI_MSG_SET_TEXT: {
        ui_set_text *st = arg;
        char *clean = without_cr(st->text);
        if (clean == NULL) {
            st->error = ENOMEM;
            return 1;
        }
        int err = ui__edit_set(&a->ed, clean);
        free(clean);
        if (err != 0) {
            st->error = err;
            return 1;
        }
        ui__edit_select(&a->ed, 0, 0);
        sync_out(w, a);
        a->top = a->left = 0;
        a->goal = -1;
        a->at_row_end = false;
        relayout(w, a);
        ui_scroll_set_value(a->vbar, 0);
        ui_scroll_set_value(a->hbar, 0);
        ui_widget_invalidate(w);
        return 1;
    }
    case UI_MSG_RESIZE:
        relayout_and_show(w, a);
        return 1;
    case UI_MSG_FOCUS_IN:
        ui__caret_sync(w, &a->caret, true);
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_FOCUS_OUT:
    case UI_MSG_ENABLE:
        a->dragging = false;
        a->by_word = false;
        ui__caret_sync(w, &a->caret, false);
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_MOUSE_DOWN: {
        const ui_mouse *m = arg;
        if (m->button != UI_BUTTON_LEFT)
            return 0;
        a->dragging = true;
        a->by_word = false;
        if (m->double_click)
            mouse_double(w, a, m);
        else
            mouse(w, a, m, m->mods & UI_MOD_SHIFT);
        return 1;
    }
    case UI_MSG_MOUSE_MOVE:
        if (a->dragging && a->by_word)
            mouse_word_drag(w, a, arg);
        else if (a->dragging)
            mouse(w, a, arg, true);
        return 1;
    case UI_MSG_MOUSE_UP:
        if (((ui_mouse *)arg)->button != UI_BUTTON_LEFT)
            return 0;
        a->dragging = false;
        a->by_word = false;
        return 1;
    case UI_MSG_WHEEL:
        set_top(w, a, a->top - ((ui_mouse *)arg)->wheel * WHEEL_ROWS);
        return 1;
    case UI_MSG_KEY_DOWN:
        return key_down(w, a, arg);
    case UI_MSG_CHAR: {
        const ui_key *k = arg;
        if (a->readonly || (k->mods & (UI_MOD_CTRL | UI_MOD_ALT | UI_MOD_SUPER))
            || !ui__is_printable(k->ch))
            return 0;
        put(w, a, k->utf8, true);
        return 1;
    }
    case UI_MSG_EDIT:
        return edit_cmd(w, a, *(ui_edit_cmd *)arg);
    case UI_MSG_CAN_EDIT:
        return can_edit(a, *(ui_edit_cmd *)arg);
    case UI_MSG_CONTEXT:
        return context(w, a, arg);
    case UI_MSG_MENU: {
        int cmd = ui__clip_menu_cmd(*(int *)arg);
        if (!a->own_menu || cmd < 0)
            break;
        a->own_menu = false;
        edit_cmd(w, a, (ui_edit_cmd)cmd);
        return 1;
    }
    case UI_MSG_MENU_CLOSED:
        a->own_menu = false;
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

ui_widget *ui_area_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags)
{
    if (flags & ~(unsigned)UI_AREA_NOWRAP) {
        ui__fail("ui_area_new", EINVAL, "unknown flags 0x%x", flags);
        return NULL;
    }
    ui_widget *n = ui__text_widget_new("ui_area_new", parent, area_proc, x, y, w, h, "",
                                       sizeof(area), UI_FOCUSABLE);
    if (n == NULL)
        return NULL;
    area *a = ui_widget_data(n);
    a->wrap = !(flags & UI_AREA_NOWRAP);
    a->ed.max = DEFAULT_MAX;
    a->goal = -1;
    a->vbar = ui_scroll_new(n, 0, 0, UI_SCROLL_SIZE, UI_SCROLL_SIZE, true);
    a->hbar = a->vbar != NULL ? ui_scroll_new(n, 0, 0, UI_SCROLL_SIZE, UI_SCROLL_SIZE, false)
                              : NULL;
    if (a->hbar == NULL) {
        ui_widget_destroy(n);
        return NULL;
    }
    ui_on(a->vbar, UI_CHANGED, bar_changed, n);
    ui_on(a->hbar, UI_CHANGED, bar_changed, n);
    ui_widget_show(a->vbar, false);
    ui_widget_show(a->hbar, false);
    relayout(n, a);
    return n;
}

static area *area_of(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return NULL;
    if (w->proc != area_proc) {
        ui__fail(fn, EINVAL, "not a text area");
        return NULL;
    }
    return sync_in(w);
}

int ui_area_set_readonly(ui_widget *w, bool on)
{
    area *a = area_of(w, "ui_area_set_readonly");
    if (a == NULL)
        return -1;
    a->readonly = on;
    ui_widget_invalidate(w);
    return 0;
}

int ui_area_set_max_length(ui_widget *w, size_t bytes)
{
    area *a = area_of(w, "ui_area_set_max_length");
    if (a == NULL)
        return -1;
    int err = ui__edit_set_max(&a->ed, bytes);
    sync_out(w, a);
    if (err != 0)
        return ui__fail("ui_area_set_max_length", err, "cutting the text: %s", strerror(err));
    relayout_and_show(w, a);
    return 0;
}

int ui_area_append(ui_widget *w, const char *utf8)
{
    area *a = area_of(w, "ui_area_append");
    if (a == NULL)
        return -1;
    if (utf8 == NULL || !ui__utf8_valid(utf8))
        return ui__fail("ui_area_append", EINVAL, "invalid UTF-8");
    char *clean = without_cr(utf8);
    if (clean == NULL)
        return ui__fail("ui_area_append", ENOMEM, "out of memory");
    bool at_bottom = a->top >= top_max(w, a);
    int err = ui__edit_append(&a->ed, clean);
    free(clean);
    sync_out(w, a);
    if (err != 0)
        return ui__fail("ui_area_append", err, "adding the text: %s", strerror(err));
    relayout(w, a);
    if (at_bottom)
        a->top = top_max(w, a);
    ui_scroll_set_value(a->vbar, a->top);
    ui_widget_invalidate(w);
    return 0;
}

int ui_area_select(ui_widget *w, size_t start, size_t end)
{
    area *a = area_of(w, "ui_area_select");
    if (a == NULL)
        return -1;
    ui__edit_select(&a->ed, start, end);
    a->at_row_end = false;
    a->goal = -1;
    relayout_and_show(w, a);
    return 0;
}

int ui_area_selection(ui_widget *w, size_t *start, size_t *end)
{
    area *a = area_of(w, "ui_area_selection");
    if (a == NULL)
        return -1;
    size_t lo, hi;
    ui__edit_range(&a->ed, &lo, &hi);
    if (start != NULL)
        *start = lo;
    if (end != NULL)
        *end = hi;
    return 0;
}

int ui_area_replace(ui_widget *w, size_t start, size_t end, const char *utf8)
{
    area *a = area_of(w, "ui_area_replace");
    if (a == NULL)
        return -1;
    if (start > end)
        return ui__fail("ui_area_replace", EINVAL, "start %zu is past end %zu", start, end);
    if (utf8 == NULL || !ui__utf8_valid(utf8))
        return ui__fail("ui_area_replace", EINVAL, "invalid UTF-8");
    char *clean = without_cr(utf8);
    if (clean == NULL)
        return ui__fail("ui_area_replace", ENOMEM, "out of memory");
    int err = ui__edit_replace(&a->ed, start, end, clean);
    free(clean);
    sync_out(w, a);
    if (err == ENOSPC)
        return ui__fail("ui_area_replace", EFBIG, "the text would pass the %zu-byte limit",
                        a->ed.max);
    if (err != 0)
        return ui__fail("ui_area_replace", err, "replacing the text: %s", strerror(err));
    a->at_row_end = false;
    a->goal = -1;
    relayout_and_show(w, a);
    return 0;
}

int ui_area_set_wrap(ui_widget *w, bool on)
{
    area *a = area_of(w, "ui_area_set_wrap");
    if (a == NULL)
        return -1;
    a->wrap = on;
    a->left = 0;
    a->at_row_end = false;
    a->goal = -1;
    relayout_and_show(w, a);
    return 0;
}

int ui_area_set_theme(ui_widget *w, const ui_text_theme *t)
{
    area *a = area_of(w, "ui_area_set_theme");
    if (a == NULL)
        return -1;
    a->themed = t != NULL;
    if (t != NULL) {
        a->th = *t;
        a->pad_extra = BORDER + (t->margin < 0 ? 0 : t->margin) - PAD;
        a->spacing = t->spacing < 0 ? 0 : t->spacing;
        ui__theme_font(w, t->font);
    } else {
        a->pad_extra = 0;
        a->spacing = 0;
    }
    relayout(w, a);
    ui_widget_invalidate(w);
    return 0;
}
