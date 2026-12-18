// Hex view (task 9.16a1): a byte buffer as rows of offset | 16 hex bytes |
// ASCII, with one cursor in two panes, a selection, a vertical scrollbar,
// the mouse, and editing (task 9.16a2: typing in both panes, overwrite and
// insert modes, delete, cut, paste, undo). The widget owns a copy of the data. Unlike the text area, rows are fixed: row r holds
// bytes 16r..16r+15, so there is no layout to compute.
//
// Columns (in font cells): the offset 0-8 ("%08X:"), hex byte i at
// 11 + 3i + (i >= 8) (two cells), '|' at 60, ASCII byte i at 61 + i, '|' at 77.
#include "ui_internal.h"
#include "ui_hid.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


#define BORDER 2              // the sunken bevel
#define PAD 3                 // between the widget's edge and the text
#define ROW_CELLS 78          // the characters of a row
#define FIT_CELLS 79
#define FIT_ROWS 8
#define WHEEL_ROWS 3
#define COL_OFFSET_END 11     // the first hex byte's cell
#define COL_BAR1 60
#define COL_ASCII 61
#define COL_BAR2 77

typedef struct {
    uint8_t *buf;             // malloc'd, at least 1 byte (so the data is never NULL)
    size_t n, max;            // length; limit (0: none)
    size_t base;              // the offset the first byte shows in the offset column
    size_t cur, anchor;       // the cursor (0..n) and where the selection started
    size_t drag_from;         // the byte the left button went down on
    bool ascii;               // the cursor is in the ASCII pane
    bool dragging;
    bool vshown;
    bool own_menu;            // the built-in Copy / Select All menu is open
    bool insert, readonly;
    bool low;                 // the high nibble of the byte at the cursor is typed
    ui_undo undo;
    int top;                  // first visible row
    ui_widget *vbar;
    // What the last paint drew, per visible row (16.47): a move repaints only the rows
    // whose signature changed. 0 = unknown.
    uint32_t *sig;
    int sig_n, sig_top, sig_w, sig_h;
    bool sig_shown;
} hexv;

static int hex_proc(ui_widget *w, int msg, void *arg);

// ---- Pure helpers (tested on the host) -----------------------------------------------

static int hex_col(int i)
{
    return COL_OFFSET_END + 3 * i + (i >= 8);
}

void ui__hex_row_text(char out[80], const uint8_t *b, size_t n, size_t off)
{
    static const char digits[] = "0123456789ABCDEF";
    memset(out, ' ', ROW_CELLS);
    char head[16];
    snprintf(head, sizeof head, "%08lX:", (unsigned long)off);
    memcpy(out, head, 9);
    out[COL_BAR1] = out[COL_BAR2] = '|';
    for (size_t i = 0; i < n && i < 16; i++) {
        out[hex_col((int)i)] = digits[b[i] >> 4];
        out[hex_col((int)i) + 1] = digits[b[i] & 15];
        out[COL_ASCII + i] = b[i] >= 0x20 && b[i] <= 0x7E ? (char)b[i] : '.';
    }
    out[ROW_CELLS] = '\0';
}

int ui__hex_hit(int cell_x, int *pane)
{
    if (cell_x < COL_OFFSET_END) {
        *pane = -1;
        return 0;
    }
    if (cell_x < COL_BAR1) {
        *pane = 0;
        int i = 0;
        while (i < 15 && hex_col(i + 1) <= cell_x)
            i++;
        return i;   // the gap cells belong to the byte before them
    }
    *pane = 1;
    if (cell_x < COL_ASCII)
        return 0;
    return cell_x - COL_ASCII < 16 ? cell_x - COL_ASCII : 16;
}

// ---- Geometry ------------------------------------------------------------------------

static int cell_w(ui_widget *w)
{
    int cw = ui_text_width(w, "0");
    return cw > 0 ? cw : 1;
}

static int vis_rows(ui_widget *w)
{
    int n = (w->h - 2 * PAD) / ui_font_height(w);
    return n < 1 ? 1 : n;
}

static int total_rows(const hexv *h)
{
    return (int)(h->n / 16) + 1;   // the end position is on a row of its own when n % 16 == 0
}

static int top_max(ui_widget *w, const hexv *h)
{
    int n = total_rows(h) - vis_rows(w);
    return n > 0 ? n : 0;
}

static hexv *data_of(ui_widget *w)
{
    return ui_widget_data(w);
}

static void relayout(ui_widget *w, hexv *h)
{
    if (h->vbar == NULL)
        return;
    int vr = vis_rows(w);
    h->vshown = total_rows(h) > vr;
    if (h->top > top_max(w, h))
        h->top = top_max(w, h);
    if (h->vshown) {
        int len = w->h - 2 * BORDER;
        ui_widget_move(h->vbar, w->w - BORDER - UI_SCROLL_SIZE, BORDER, UI_SCROLL_SIZE,
                       len > 0 ? len : 1);
    }
    ui_widget_show(h->vbar, h->vshown);
    ui_scroll_set(h->vbar, 0, total_rows(h), vr, h->top);
}

static void show_cursor(ui_widget *w, hexv *h)
{
    int row = (int)(h->cur / 16), vr = vis_rows(w);
    if (row < h->top)
        h->top = row;
    else if (row >= h->top + vr)
        h->top = row - vr + 1;
    if (h->top > top_max(w, h))
        h->top = top_max(w, h);
    ui_scroll_set_value(h->vbar, h->top);
}

// The cursor moved by itself (not by typing): the next typing starts a step.
static void moved(hexv *h)
{
    h->low = false;
    ui__undo_seal(&h->undo);
}

static int sig_right(ui_widget *w, const hexv *h);

// The rows moved from old_top: the card moves their pixels, only the rows scrolled in are
// painted (16.28e); the signatures follow the pixels.
static void scrolled(ui_widget *w, hexv *h, int old_top, int top)
{
    int fh = ui_font_height(w), vr = vis_rows(w);
    ui__scroll_area(w, (ui_rect){ BORDER, PAD, w->w - 2 * BORDER - UI_SCROLL_SIZE,
                                  vr * fh },
                    0, (top - old_top) * fh,
                    ui_color(ui_widget_enabled(w) ? UI_COLOR_FIELD : UI_COLOR_FACE));
    if (!h->sig_shown || h->sig_n != vr)
        return;
    int d = top - old_top;
    if (d > 0 && d < vr)
        memmove(h->sig, h->sig + d, (size_t)(vr - d) * sizeof *h->sig);
    if (d < 0 && -d < vr)
        memmove(h->sig - d, h->sig, (size_t)(vr + d) * sizeof *h->sig);
    int gap = d > 0 ? d : -d;
    gap = gap > vr ? vr : gap;
    for (int i = 0; i < gap; i++)   // rows scrolled in: not known yet
        h->sig[d > 0 ? vr - 1 - i : i] = 0;
    h->sig_top = top;
}

static void set_top(ui_widget *w, hexv *h, int t)
{
    int max = top_max(w, h);
    t = t < 0 ? 0 : t > max ? max : t;
    if (t == h->top)
        return;
    int old = h->top;
    h->top = t;
    ui_scroll_set_value(h->vbar, t);
    scrolled(w, h, old, t);
}

static void bar_changed(ui_widget *bar, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    ui_widget *w = user;
    hexv *h = data_of(w);
    int old = h->top;
    h->top = ui_scroll_value(bar);
    scrolled(w, h, old, h->top);
}

static void range(const hexv *h, size_t *lo, size_t *hi)
{
    *lo = h->cur < h->anchor ? h->cur : h->anchor;
    *hi = h->cur < h->anchor ? h->anchor : h->cur;
}

// ---- Painting ------------------------------------------------------------------------

// What paint_row draws for row r besides the data: the selected part of the row, the cursor's
// column, the pane, the half-typed digit and the focus. Never 0.
static uint32_t row_sig(const hexv *h, int r, bool focused)
{
    size_t off = (size_t)r * 16, lo, hi;
    range(h, &lo, &hi);
    uint32_t s = 0, e = 0, c = 0;
    if (focused && lo < hi && lo < off + 16 && hi > off) {
        s = lo > off ? (uint32_t)(lo - off) : 0;
        e = hi < off + 16 ? (uint32_t)(hi - off) : 16;
    }
    if (focused && h->cur / 16 == (size_t)r)
        c = (uint32_t)(h->cur % 16) + 1;
    return 1u << 31 | s | e << 5 | c << 10 | (uint32_t)h->ascii << 15 | (uint32_t)h->low << 16
           | (uint32_t)focused << 17;
}

// Every run of text carries its background, so a repainted row is never blank in between
// (app windows have no back buffer, 16.47). The gaps and margins are plain rects.
static void paint_row(ui_widget *w, const hexv *h, int r, int y, bool focused, int fg)
{
    int cw = cell_w(w), fh = ui_font_height(w);
    size_t off = (size_t)r * 16;
    size_t cnt = off < h->n ? h->n - off : 0;
    if (cnt > 16)
        cnt = 16;
    size_t lo, hi;
    range(h, &lo, &hi);
    bool sel = focused && lo < hi;
    int base = ui_color(ui_widget_enabled(w) ? UI_COLOR_FIELD : UI_COLOR_FACE);
    int hl = ui_color(UI_COLOR_HIGHLIGHT), hlt = ui_color(UI_COLOR_HIGHLIGHT_TEXT);
    int fx = ui_color(UI_COLOR_FIELD_TEXT);

    char line[80];
    ui__hex_row_text(line, h->buf + off, cnt, h->base + off);
    int cbg[ROW_CELLS], cfg[ROW_CELLS];
    for (int c = 0; c < ROW_CELLS; c++) {
        cbg[c] = base;
        cfg[c] = c < 9 ? ui_color(UI_COLOR_TEXT_DISABLED) : fg;
    }
    for (size_t b = 0; sel && b < cnt; b++) {
        size_t pos = off + b;
        if (pos < lo || pos >= hi)
            continue;
        int c0 = hex_col((int)b);
        int span = (b < 15 && pos + 1 < hi && b + 1 < cnt) ? hex_col((int)b + 1) - c0 : 2;
        for (int c = c0; c < c0 + span; c++) {
            cbg[c] = hl;
            cfg[c] = hlt;
        }
        cbg[COL_ASCII + b] = hl;
        cfg[COL_ASCII + b] = hlt;
    }
    // The cursor: the active pane's cell inverted, the other pane's outlined.
    int b = (int)(h->cur % 16);
    bool here = focused && h->cur / 16 == (size_t)r;
    int hx = PAD + hex_col(b) * cw, ax = PAD + (COL_ASCII + b) * cw;
    if (here) {
        int first = h->ascii ? COL_ASCII + b : hex_col(b) + (h->low && h->cur < h->n);
        int last = h->ascii ? first : hex_col(b) + 1;
        for (int c = first; c <= last; c++) {
            cbg[c] = fx;
            cfg[c] = ui_color(UI_COLOR_FIELD);
        }
    }
    for (int c = 0; c < ROW_CELLS;) {
        int e = c + 1;
        while (e < ROW_CELLS && cbg[e] == cbg[c] && cfg[e] == cfg[c])
            e++;
        char run[ROW_CELLS + 1];
        memcpy(run, line + c, (size_t)(e - c));
        run[e - c] = '\0';
        ui_draw_text(w, PAD + c * cw, y, run, cfg[c], cbg[c]);
        c = e;
    }
    int right = sig_right(w, h);
    ui_draw_rect(w, BORDER, y, PAD - BORDER, fh, base, true);
    if (right > PAD + ROW_CELLS * cw)
        ui_draw_rect(w, PAD + ROW_CELLS * cw, y, right - PAD - ROW_CELLS * cw, fh, base, true);
    if (!here)
        return;
    if (h->ascii)
        ui_draw_rect(w, hx - 1, y, 2 * cw + 2, fh, fx, false);
    else if (h->low && h->cur < h->n) {   // the first digit is typed: its cell is outlined
        ui_draw_rect(w, hx, y, cw, fh, fx, false);
        ui_draw_rect(w, ax - 1, y, cw + 2, fh, fx, false);
    } else
        ui_draw_rect(w, ax - 1, y, cw + 2, fh, fx, false);
}

// The right edge of the text area (the scroll bar draws itself).
static int sig_right(ui_widget *w, const hexv *h)
{
    return w->w - BORDER - (h->vshown ? UI_SCROLL_SIZE : 0);
}

static void paint(ui_widget *w, hexv *h)
{
    bool enabled = ui_widget_enabled(w);
    int fh = ui_font_height(w);
    int base = ui_color(enabled ? UI_COLOR_FIELD : UI_COLOR_FACE);
    ui_draw_bevel(w, 0, 0, w->w, w->h, true);
    bool focused = enabled && ui_widget_has_focus(w);
    int fg = ui_color(enabled ? UI_COLOR_FIELD_TEXT : UI_COLOR_TEXT_DISABLED);
    int vr = vis_rows(w), right = sig_right(w, h);
    if (h->sig_n != vr) {
        uint32_t *n = realloc(h->sig, (size_t)vr * sizeof *n);
        if (n == NULL) {
            free(h->sig);
            h->sig = NULL;
            h->sig_n = 0;
        } else {
            h->sig = n;
            h->sig_n = vr;
        }
    }
    ui_draw_rect(w, BORDER, BORDER, right - BORDER, PAD - BORDER, base, true);
    int shown = 0;
    for (; shown < vr && h->top + shown < total_rows(h); shown++) {
        int r = h->top + shown;
        paint_row(w, h, r, PAD + shown * fh, focused, fg);
        if (h->sig != NULL)
            h->sig[shown] = row_sig(h, r, focused);
    }
    for (int i = shown; h->sig != NULL && i < vr; i++)
        h->sig[i] = 0;
    int y0 = PAD + shown * fh;
    if (w->h - BORDER > y0)
        ui_draw_rect(w, BORDER, y0, right - BORDER, w->h - BORDER - y0, base, true);
    h->sig_shown = h->sig != NULL;
    h->sig_top = h->top;
    h->sig_w = w->w;
    h->sig_h = w->h;
}

// After a move of the cursor or the selection: repaint only the rows that differ from the last
// paint, or everything when the sizes changed (16.47).
static void invalidate_changes(ui_widget *w, hexv *h)
{
    int vr = vis_rows(w), fh = ui_font_height(w);
    if (!h->sig_shown || h->sig_n != vr || h->sig_w != w->w || h->sig_h != w->h) {
        ui_widget_invalidate(w);
        return;
    }
    if (h->top != h->sig_top)
        scrolled(w, h, h->sig_top, h->top);
    bool focused = ui_widget_enabled(w) && ui_widget_has_focus(w);
    int right = sig_right(w, h);
    for (int i = 0; i < vr && h->top + i < total_rows(h); i++) {
        if (row_sig(h, h->top + i, focused) != h->sig[i])
            ui_widget_invalidate_rect(w, BORDER, PAD + i * fh, right - BORDER, fh);
    }
}

// ---- Cursor and selection ------------------------------------------------------------

// Put the cursor at pos (clamped), keeping the anchor when extending.
static void move_to(ui_widget *w, hexv *h, size_t pos, bool extend)
{
    if (pos > h->n)
        pos = h->n;
    h->cur = pos;
    if (!extend)
        h->anchor = pos;
    moved(h);
    show_cursor(w, h);
    invalidate_changes(w, h);
}

static int page_rows(ui_widget *w)
{
    return vis_rows(w) - 1 > 0 ? vis_rows(w) - 1 : 1;
}

// ---- Editing -------------------------------------------------------------------------

// Replace start..end with n bytes: the undo step first (from the cursor as it
// is), then the data. 0, or -1 with errno set (ENOMEM; EFBIG over the limit);
// nothing changes on an error. The caller places the cursor.
static int splice(ui_widget *w, hexv *h, size_t start, size_t end, const void *bytes, size_t n,
                  int kind)
{
    size_t newn = h->n - (end - start) + n;
    if (h->max != 0 && newn > h->max)
        return ui__fail("ui_hex", EFBIG, "%zu bytes would pass the limit of %zu", newn, h->max);
    if (newn > h->n) {
        uint8_t *nb = realloc(h->buf, newn);
        if (nb == NULL)
            return ui__fail("ui_hex", ENOMEM, "out of memory for %zu bytes", newn);
        h->buf = nb;
    }
    if (kind >= 0)
        ui__undo_record(&h->undo, kind, start, (const char *)h->buf + start, end - start, bytes, n,
                        h->cur, h->anchor);
    memmove(h->buf + start + n, h->buf + end, h->n - end);
    if (n > 0)
        memcpy(h->buf + start, bytes, n);
    h->n = newn;
    relayout(w, h);
    return 0;
}

// A user edit is done: the cursor is at `at`, no selection; one UI_CHANGED.
static void edited(ui_widget *w, hexv *h, size_t at)
{
    h->cur = h->anchor = at > h->n ? h->n : at;
    show_cursor(w, h);
    ui_widget_invalidate(w);
    ui_emit(w, UI_CHANGED, NULL);
}

// Type one byte: INS replaces the selection (or inserts at the cursor); OVR
// drops the selection and overwrites at its start (appends at the end).
// The cursor goes after it.
static void put_byte(ui_widget *w, hexv *h, uint8_t byte)
{
    size_t lo, hi;
    range(h, &lo, &hi);
    if (!h->insert)
        hi = lo < h->n ? lo + 1 : lo;
    if (splice(w, h, lo, hi, &byte, 1, UI_UNDO_BYTES) == 0)
        edited(w, h, lo + 1);
}

// The hex digit value of c, or -1.
static int digit(int c)
{
    return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
         : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

// Type one hex digit: the first sets (OVR) or inserts (INS) a byte with that
// high nibble and moves to the low one; the second completes it.
static void type_digit(ui_widget *w, hexv *h, int d)
{
    if (h->low && h->cur >= h->n)
        h->low = false;   // no half-typed byte under the cursor: start a new one
    if (h->low) {
        uint8_t b = (uint8_t)((h->buf[h->cur] & 0xF0) | d);
        if (splice(w, h, h->cur, h->cur + 1, &b, 1, UI_UNDO_BYTES) == 0) {
            h->low = false;
            edited(w, h, h->cur + 1);
        }
        return;
    }
    size_t lo, hi;
    range(h, &lo, &hi);
    uint8_t b = (uint8_t)(d << 4);
    if (h->insert) {
        if (splice(w, h, lo, hi, &b, 1, UI_UNDO_BYTES) < 0)
            return;
    } else {
        if (lo < h->n)
            b |= h->buf[lo] & 0x0F;
        if (splice(w, h, lo, lo < h->n ? lo + 1 : lo, &b, 1, UI_UNDO_BYTES) < 0)
            return;
    }
    edited(w, h, lo);
    h->low = true;
}

// Backspace and Delete in INS (the selection goes whole).
static void delete_back(ui_widget *w, hexv *h, bool back)
{
    size_t lo, hi;
    range(h, &lo, &hi);
    int kind = UI_UNDO_OTHER;
    if (lo == hi) {
        if (h->low)
            hi = lo + 1;   // the half-typed byte
        else if (back && lo > 0)
            lo--;
        else if (!back && lo < h->n)
            hi = lo + 1;
        else
            return;
        kind = UI_UNDO_DELETE;
    }
    h->low = false;
    if (splice(w, h, lo, hi, NULL, 0, kind) == 0)
        edited(w, h, lo);
}

static void backspace_ovr(ui_widget *w, hexv *h)
{
    if (h->low) {
        h->low = false;
        ui_widget_invalidate(w);
    } else if (h->cur > 0) {
        move_to(w, h, h->cur - 1, false);
    }
    ui_emit(w, UI_HEX_CURSOR, NULL);
}

// Hex digit pairs, blanks between them; NULL (nothing changes) on anything
// else or an odd digit count. *n is the number of bytes.
static uint8_t *parse_hex(const char *t, size_t *n)
{
    uint8_t *out = malloc(strlen(t) / 2 + 1);
    if (out == NULL)
        return NULL;
    size_t len = 0;
    int hi = -1;
    for (; *t != '\0'; t++) {
        if (*t == ' ' || *t == '\t' || *t == '\r' || *t == '\n')
            continue;
        int d = digit((unsigned char)*t);
        if (d < 0)
            goto bad;
        if (hi < 0)
            hi = d;
        else {
            out[len++] = (uint8_t)(hi << 4 | d);
            hi = -1;
        }
    }
    if (hi >= 0)
        goto bad;
    *n = len;
    return out;
bad:
    free(out);
    return NULL;
}

static int paste(ui_widget *w, hexv *h)
{
    char *text = ui_clip_text();
    if (text == NULL)
        return 0;
    moved(h);   // a half-typed byte ends here: the paste may leave the cursor at the end
    uint8_t *bytes = NULL;
    size_t n = 0;
    if (h->ascii) {
        n = strlen(text);
        bytes = (uint8_t *)text;
    } else {
        bytes = parse_hex(text, &n);
    }
    size_t lo, hi;
    range(h, &lo, &hi);
    int r = 0;
    if (bytes != NULL && n > 0) {
        if (h->insert) {
            if (h->max != 0) {
                size_t room = h->max - (h->n - (hi - lo));
                if (n > room)
                    n = room;
            }
        } else {
            n = lo >= h->n ? 0 : n > h->n - lo ? h->n - lo : n;
        }
        if (n > 0) {
            hi = h->insert ? hi : lo + n;
            if (splice(w, h, lo, hi, bytes, n, UI_UNDO_OTHER) < 0) {
                r = -1;
            } else {
                edited(w, h, lo + n);
                r = 1;
            }
        }
    }
    if (bytes != (uint8_t *)text)
        free(bytes);
    free(text);
    return r;
}

// Undo or redo one step (the bytes and the cursor from before it).
static int undo_redo(ui_widget *w, hexv *h, bool redo)
{
    const ui_undo_step *st = redo ? ui__undo_forward(&h->undo) : ui__undo_back(&h->undo);
    if (st == NULL || h->readonly)
        return 0;
    size_t pos = st->pos;
    int r = redo ? splice(w, h, pos, pos + st->rlen, st->inserted, st->ilen, -1)
                 : splice(w, h, pos, pos + st->ilen, st->removed, st->rlen, -1);
    if (r < 0)
        return -1;
    size_t at = redo ? pos + st->ilen : st->cur;
    if (redo)
        ui__undo_applied(&h->undo);
    else
        ui__undo_taken(&h->undo);
    h->low = false;
    edited(w, h, at);
    return 1;
}

// UI_MSG_CAN_EDIT: would edit_cmd do something now?
static int can_edit(const hexv *h, ui_edit_cmd cmd)
{
    bool sel = h->cur != h->anchor;
    switch (cmd) {
    case UI_EDIT_CUT:
        return sel && h->insert && !h->readonly;
    case UI_EDIT_COPY:
        return sel;
    case UI_EDIT_PASTE:
        return !h->readonly;
    case UI_EDIT_SELECT_ALL:
        return 1;
    case UI_EDIT_UNDO:
        return !h->readonly && ui__undo_can_undo(&h->undo);
    case UI_EDIT_REDO:
        return !h->readonly && ui__undo_can_redo(&h->undo);
    }
    return 0;
}

// 1 done, 0 not applicable, -1 a clipboard error (logged).
static int edit_cmd(ui_widget *w, hexv *h, ui_edit_cmd cmd)
{
    size_t lo, hi;
    range(h, &lo, &hi);
    switch (cmd) {
    case UI_EDIT_CUT:
        if (!can_edit(h, cmd))
            return 0;
        __attribute__((fallthrough));   // copy first
    case UI_EDIT_COPY: {
        if (lo == hi)
            return 0;
        size_t n = hi - lo;
        char *text = malloc(h->ascii ? n + 1 : 3 * n);
        if (text == NULL)
            return ui__fail("ui_hex", ENOMEM, "out of memory");
        size_t len = 0;
        for (size_t i = lo; i < hi; i++) {
            uint8_t b = h->buf[i];
            if (h->ascii) {
                text[len++] = b >= 0x20 && b <= 0x7E ? (char)b : '.';
            } else {
                if (i > lo)
                    text[len++] = ' ';
                len += (size_t)snprintf(text + len, 3, "%02X", b);
            }
        }
        int r = ui_clip_set_text(text, len);
        free(text);
        if (r < 0)
            return -1;
        if (cmd == UI_EDIT_CUT) {
            h->low = false;
            if (splice(w, h, lo, hi, NULL, 0, UI_UNDO_OTHER) < 0)
                return -1;
            edited(w, h, lo);
        }
        return 1;
    }
    case UI_EDIT_SELECT_ALL:
        h->anchor = 0;
        h->cur = h->n;
        moved(h);
        show_cursor(w, h);
        ui_widget_invalidate(w);
        ui_emit(w, UI_HEX_CURSOR, NULL);
        return 1;
    case UI_EDIT_PASTE:
        return h->readonly ? 0 : paste(w, h);
    case UI_EDIT_UNDO:
        return undo_redo(w, h, false);
    case UI_EDIT_REDO:
        return undo_redo(w, h, true);
    }
    return 0;
}

static int context(ui_widget *w, hexv *h, const ui_context *c)
{
    if (ui_emit(w, UI_CONTEXT, (void *)c) == 1)
        return 1;
    if (!ui_widget_has_focus(w))
        ui_widget_focus(w);
    if (ui__clip_menu_undo(w, c, can_edit(h, UI_EDIT_UNDO), can_edit(h, UI_EDIT_CUT),
                           can_edit(h, UI_EDIT_COPY), can_edit(h, UI_EDIT_PASTE)) == 0)
        h->own_menu = true;
    return 1;
}

// ---- Keys ----------------------------------------------------------------------------

static bool key_down(ui_widget *w, hexv *h, const ui_key *k)
{
    int cmd = ui__undo_key(k);
    if (cmd < 0 && !(k->mods & ~(UI_MOD_SHIFT | UI_MOD_CTRL)))
        cmd = ui__clip_key(k);
    if (cmd >= 0) {
        edit_cmd(w, h, (ui_edit_cmd)cmd);
        return true;
    }
    if (k->mods & ~(UI_MOD_SHIFT | UI_MOD_CTRL))
        return false;
    bool shift = k->mods & UI_MOD_SHIFT, ctrl = k->mods & UI_MOD_CTRL;
    if (!ctrl && k->ch >= 0x20 && k->ch < 0x7F) {
        int d = digit((int)k->ch);
        if (h->readonly || (!h->ascii && d < 0))
            return false;
        if (h->ascii)
            put_byte(w, h, (uint8_t)k->ch);
        else
            type_digit(w, h, d);
        return true;
    }
    size_t pos = h->cur, page = (size_t)page_rows(w) * 16;
    switch (k->hid) {
    case HID_LEFT:
        if (ctrl)
            return false;
        pos = pos > 0 ? pos - 1 : 0;
        break;
    case HID_RIGHT:
        if (ctrl)
            return false;
        pos = pos < h->n ? pos + 1 : h->n;
        break;
    case HID_UP:
        if (ctrl)
            return false;
        pos = pos >= 16 ? pos - 16 : pos;
        break;
    case HID_DOWN:
        if (ctrl)
            return false;
        pos = pos + 16 > h->n ? h->n : pos + 16;
        break;
    case HID_PAGEUP:
        if (ctrl)
            return false;
        pos = pos >= page ? pos - page : pos % 16;
        set_top(w, h, h->top - page_rows(w));
        break;
    case HID_PAGEDOWN:
        if (ctrl)
            return false;
        pos = pos + page > h->n ? h->n : pos + page;
        set_top(w, h, h->top + page_rows(w));
        break;
    case HID_HOME:
        pos = ctrl ? 0 : pos - pos % 16;
        break;
    case HID_END:
        pos = ctrl ? h->n : pos - pos % 16 + 15;
        break;
    case HID_BACKSPACE:
    case HID_DELETE:
        if (ctrl || shift || h->readonly)
            return false;
        if (h->insert)
            delete_back(w, h, k->hid == HID_BACKSPACE);
        else if (k->hid == HID_BACKSPACE)
            backspace_ovr(w, h);
        return true;
    case HID_INSERT:
        if (ctrl || shift)
            return false;
        h->insert = !h->insert;
        moved(h);
        ui_widget_invalidate(w);
        ui_emit(w, UI_HEX_CURSOR, NULL);
        return true;
    case HID_A:
        if (!ctrl || shift)
            return false;
        edit_cmd(w, h, UI_EDIT_SELECT_ALL);
        return true;
    case HID_TAB:
        if (ctrl) {
            ui__focus_next(ui__root(w), shift ? -1 : 1);
            return true;
        }
        if (shift)
            return false;
        h->ascii = !h->ascii;
        moved(h);
        ui_widget_invalidate(w);
        ui_emit(w, UI_HEX_CURSOR, NULL);
        return true;
    default:
        return false;
    }
    move_to(w, h, pos, shift);
    ui_emit(w, UI_HEX_CURSOR, NULL);
    return true;
}

// ---- Mouse ---------------------------------------------------------------------------

// The byte under the pointer (0..n; one row beyond the view above and
// below, so a drag scrolls), and with pane >= 0 the pane it is in.
static size_t hit(ui_widget *w, const hexv *h, const ui_mouse *m, int *pane)
{
    int fh = ui_font_height(w), cw = cell_w(w), vr = vis_rows(w);
    int row;
    if (m->y < PAD)
        row = h->top - 1;
    else if (m->y >= PAD + vr * fh)
        row = h->top + vr;
    else
        row = h->top + (m->y - PAD) / fh;
    if (row < 0)
        return 0;
    int cell = m->x < PAD ? 0 : (m->x - PAD) / cw;
    int b = ui__hex_hit(cell, pane);
    if (b > 15)
        b = 15;
    size_t pos = (size_t)row * 16 + (size_t)b;
    return pos > h->n ? h->n : pos;
}

static void mouse_down(ui_widget *w, hexv *h, const ui_mouse *m)
{
    int pane;
    size_t pos = hit(w, h, m, &pane);
    if (pane >= 0)
        h->ascii = pane == 1;
    h->dragging = true;
    h->drag_from = pos;
    move_to(w, h, pos, m->mods & UI_MOD_SHIFT);
    ui_emit(w, UI_HEX_CURSOR, NULL);
}

// A drag from byte a to byte b selects the bytes between them, both included.
static void mouse_drag(ui_widget *w, hexv *h, const ui_mouse *m)
{
    int pane;
    size_t b = hit(w, h, m, &pane), a = h->drag_from;
    size_t old_cur = h->cur, old_anchor = h->anchor;
    if (b == a) {
        h->anchor = h->cur = a;
    } else if (b > a) {
        h->anchor = a;
        h->cur = b + 1 > h->n ? h->n : b + 1;
    } else {
        h->anchor = a + 1 > h->n ? h->n : a + 1;
        h->cur = b;
    }
    if (h->cur == old_cur && h->anchor == old_anchor)
        return;   // still on the same bytes: nothing to repaint or report
    moved(h);
    show_cursor(w, h);
    invalidate_changes(w, h);
    ui_emit(w, UI_HEX_CURSOR, NULL);
}

// ---- The proc ------------------------------------------------------------------------

static int hex_proc(ui_widget *w, int msg, void *arg)
{
    hexv *h = data_of(w);
    switch (msg) {
    case UI_MSG_DESTROY:
        ui__undo_free(&h->undo);
        free(h->sig);
        free(h->buf);
        h->buf = NULL;
        return 1;
    case UI_MSG_FIT: {
        ui_size *s = arg;
        s->w = FIT_CELLS * cell_w(w) + PAD + BORDER + UI_SCROLL_SIZE;
        s->h = FIT_ROWS * ui_font_height(w) + 2 * PAD;
        return 1;
    }
    case UI_MSG_PAINT:
        paint(w, h);
        return 1;
    case UI_MSG_RESIZE:
        relayout(w, h);
        show_cursor(w, h);
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_FOCUS_IN:
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_FOCUS_OUT:
    case UI_MSG_ENABLE:
        h->dragging = false;
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_MOUSE_DOWN:
        if (((ui_mouse *)arg)->button != UI_BUTTON_LEFT)
            return 0;
        mouse_down(w, h, arg);
        return 1;
    case UI_MSG_MOUSE_MOVE:
        if (h->dragging)
            mouse_drag(w, h, arg);
        return 1;
    case UI_MSG_MOUSE_UP:
        if (((ui_mouse *)arg)->button != UI_BUTTON_LEFT)
            return 0;
        h->dragging = false;
        return 1;
    case UI_MSG_WHEEL:
        set_top(w, h, h->top - ((ui_mouse *)arg)->wheel * WHEEL_ROWS);
        return 1;
    case UI_MSG_KEY_DOWN:
        return key_down(w, h, arg);
    case UI_MSG_EDIT:
        return edit_cmd(w, h, *(ui_edit_cmd *)arg);
    case UI_MSG_CAN_EDIT:
        return can_edit(h, *(ui_edit_cmd *)arg);
    case UI_MSG_CONTEXT:
        return context(w, h, arg);
    case UI_MSG_MENU: {
        int cmd = ui__clip_menu_cmd(*(int *)arg);
        if (!h->own_menu || cmd < 0)
            break;
        h->own_menu = false;
        edit_cmd(w, h, (ui_edit_cmd)cmd);
        return 1;
    }
    case UI_MSG_MENU_CLOSED:
        h->own_menu = false;
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

ui_widget *ui_hex_new(ui_widget *parent, int x, int y, int w, int hgt)
{
    ui_widget *n = ui_widget_new(parent, hex_proc, x, y, w > 0 ? w : 1, hgt > 0 ? hgt : 1,
                                 sizeof(hexv));
    if (n == NULL)
        return NULL;
    hexv *h = data_of(n);
    h->buf = malloc(1);
    if (h->buf == NULL) {
        ui_widget_destroy(n);
        ui__fail("ui_hex_new", ENOMEM, "out of memory");
        return NULL;
    }
    ui_widget_set_flags(n, UI_FOCUSABLE);
    if (w <= 0)
        w = FIT_CELLS * cell_w(n) + PAD + BORDER + UI_SCROLL_SIZE;
    if (hgt <= 0)
        hgt = FIT_ROWS * ui_font_height(n) + 2 * PAD;
    ui_widget_move(n, x, y, w, hgt);
    h->vbar = ui_scroll_new(n, 0, 0, UI_SCROLL_SIZE, UI_SCROLL_SIZE, true);
    if (h->vbar == NULL) {
        ui_widget_destroy(n);
        return NULL;
    }
    ui_on(h->vbar, UI_CHANGED, bar_changed, n);
    ui_widget_show(h->vbar, false);
    relayout(n, h);
    return n;
}

static hexv *hex_of(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return NULL;
    if (w->proc != hex_proc) {
        ui__fail(fn, EINVAL, "not a hex view");
        return NULL;
    }
    return data_of(w);
}

int ui_hex_set_data(ui_widget *w, const void *bytes, size_t n)
{
    hexv *h = hex_of(w, "ui_hex_set_data");
    if (h == NULL)
        return -1;
    if (bytes == NULL && n > 0)
        return ui__fail("ui_hex_set_data", EINVAL, "NULL bytes with length %zu", n);
    if (h->max != 0 && n > h->max)
        return ui__fail("ui_hex_set_data", EFBIG, "%zu bytes over the limit of %zu", n, h->max);
    uint8_t *copy = malloc(n > 0 ? n : 1);
    if (copy == NULL)
        return ui__fail("ui_hex_set_data", ENOMEM, "out of memory for %zu bytes", n);
    if (n > 0)
        memcpy(copy, bytes, n);
    free(h->buf);
    h->buf = copy;
    h->n = n;
    h->cur = h->anchor = 0;
    h->top = 0;
    h->ascii = false;
    h->dragging = false;
    h->low = false;
    ui__undo_clear(&h->undo);
    relayout(w, h);
    ui_widget_invalidate(w);
    return 0;
}

const uint8_t *ui_hex_data(ui_widget *w, size_t *n)
{
    hexv *h = hex_of(w, "ui_hex_data");
    if (h == NULL)
        return NULL;
    if (n != NULL)
        *n = h->n;
    return h->buf;
}

int ui_hex_set_max_length(ui_widget *w, size_t bytes)
{
    hexv *h = hex_of(w, "ui_hex_set_max_length");
    if (h == NULL)
        return -1;
    if (bytes != 0 && bytes < h->n)
        return ui__fail("ui_hex_set_max_length", EINVAL, "limit %zu is below the length %zu",
                        bytes, h->n);
    h->max = bytes;
    return 0;
}

int ui_hex_set_base(ui_widget *w, size_t base)
{
    hexv *h = hex_of(w, "ui_hex_set_base");
    if (h == NULL)
        return -1;
    h->base = base;
    ui_widget_invalidate(w);
    return 0;
}

int ui_hex_select(ui_widget *w, size_t start, size_t end)
{
    hexv *h = hex_of(w, "ui_hex_select");
    if (h == NULL)
        return -1;
    h->anchor = start > h->n ? h->n : start;
    h->cur = end > h->n ? h->n : end;
    moved(h);
    show_cursor(w, h);
    ui_widget_invalidate(w);
    return 0;
}

int ui_hex_selection(ui_widget *w, size_t *start, size_t *end)
{
    hexv *h = hex_of(w, "ui_hex_selection");
    if (h == NULL)
        return -1;
    if (start != NULL)
        *start = h->anchor;
    if (end != NULL)
        *end = h->cur;
    return 0;
}

int ui_hex_set_insert(ui_widget *w, bool on)
{
    hexv *h = hex_of(w, "ui_hex_set_insert");
    if (h == NULL)
        return -1;
    if (h->insert != on) {
        h->insert = on;
        moved(h);
        ui_widget_invalidate(w);
    }
    return 0;
}

bool ui_hex_insert(ui_widget *w)
{
    hexv *h = hex_of(w, "ui_hex_insert");
    return h != NULL && h->insert;
}

int ui_hex_set_readonly(ui_widget *w, bool on)
{
    hexv *h = hex_of(w, "ui_hex_set_readonly");
    if (h == NULL)
        return -1;
    h->readonly = on;
    moved(h);
    return 0;
}

int ui_hex_replace(ui_widget *w, size_t start, size_t end, const void *bytes, size_t n)
{
    hexv *h = hex_of(w, "ui_hex_replace");
    if (h == NULL)
        return -1;
    if (bytes == NULL && n > 0)
        return ui__fail("ui_hex_replace", EINVAL, "NULL bytes with length %zu", n);
    if (start > h->n)
        start = h->n;
    if (end > h->n)
        end = h->n;
    if (start > end) {
        size_t t = start;
        start = end;
        end = t;
    }
    if (splice(w, h, start, end, bytes, n, UI_UNDO_OTHER) < 0)
        return -1;
    moved(h);
    h->cur = h->anchor = start + n;
    show_cursor(w, h);
    ui_widget_invalidate(w);
    return 0;
}
