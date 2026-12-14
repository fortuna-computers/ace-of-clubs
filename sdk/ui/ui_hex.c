// Hex view (task 9.16a1): a byte buffer as rows of offset | 16 hex bytes |
// ASCII, with one cursor in two panes, a selection, a vertical scrollbar,
// the mouse, Copy and Select All. The widget owns a copy of the data. No
// editing yet (9.16a2). Unlike the text area, rows are fixed: row r holds
// bytes 16r..16r+15, so there is no layout to compute.
//
// Columns (in font cells): the offset 0-8 ("%08X:"), hex byte i at
// 11 + 3i + (i >= 8) (two cells), '|' at 60, ASCII byte i at 61 + i, '|' at 77.
#include "ui_internal.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HID_A 0x04
#define HID_TAB 0x2B
#define HID_PAGEUP 0x4B
#define HID_HOME 0x4A
#define HID_END 0x4D
#define HID_PAGEDOWN 0x4E
#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define HID_DOWN 0x51
#define HID_UP 0x52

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
    size_t cur, anchor;       // the cursor (0..n) and where the selection started
    size_t drag_from;         // the byte the left button went down on
    bool ascii;               // the cursor is in the ASCII pane
    bool dragging;
    bool vshown;
    bool own_menu;            // the built-in Copy / Select All menu is open
    int top;                  // first visible row
    ui_widget *vbar;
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

static void set_top(ui_widget *w, hexv *h, int t)
{
    int max = top_max(w, h);
    t = t < 0 ? 0 : t > max ? max : t;
    if (t == h->top)
        return;
    h->top = t;
    ui_scroll_set_value(h->vbar, t);
    ui_widget_invalidate(w);
}

static void bar_changed(ui_widget *bar, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    ui_widget *w = user;
    data_of(w)->top = ui_scroll_value(bar);
    ui_widget_invalidate(w);
}

static void range(const hexv *h, size_t *lo, size_t *hi)
{
    *lo = h->cur < h->anchor ? h->cur : h->anchor;
    *hi = h->cur < h->anchor ? h->anchor : h->cur;
}

// ---- Painting ------------------------------------------------------------------------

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
    int hl = ui_color(UI_COLOR_HIGHLIGHT), hlt = ui_color(UI_COLOR_HIGHLIGHT_TEXT);

    for (size_t b = 0; sel && b < cnt; b++) {
        size_t pos = off + b;
        if (pos < lo || pos >= hi)
            continue;
        int span = (b < 15 && pos + 1 < hi && b + 1 < cnt) ? hex_col((int)b + 1) - hex_col((int)b)
                                                            : 2;
        ui_draw_rect(w, PAD + hex_col((int)b) * cw, y, span * cw, fh, hl, true);
        ui_draw_rect(w, PAD + (COL_ASCII + (int)b) * cw, y, cw, fh, hl, true);
    }
    char line[80];
    ui__hex_row_text(line, h->buf + off, cnt, off);
    char head[10];
    memcpy(head, line, 9);
    head[9] = '\0';
    ui_draw_text(w, PAD, y, head, ui_color(UI_COLOR_TEXT_DISABLED), -1);
    ui_draw_text(w, PAD + 9 * cw, y, line + 9, fg, -1);
    for (size_t b = 0; sel && b < cnt; b++) {
        size_t pos = off + b;
        if (pos < lo || pos >= hi)
            continue;
        char two[3] = { line[hex_col((int)b)], line[hex_col((int)b) + 1], '\0' };
        char one[2] = { line[COL_ASCII + b], '\0' };
        ui_draw_text(w, PAD + hex_col((int)b) * cw, y, two, hlt, -1);
        ui_draw_text(w, PAD + (COL_ASCII + (int)b) * cw, y, one, hlt, -1);
    }
    if (!focused || h->cur / 16 != (size_t)r)
        return;
    // The cursor: the active pane's cell inverted, the other pane's outlined.
    int b = (int)(h->cur % 16);
    bool has = h->cur < h->n;
    int fx = ui_color(UI_COLOR_FIELD_TEXT), bg = ui_color(UI_COLOR_FIELD);
    int hx = PAD + hex_col(b) * cw, ax = PAD + (COL_ASCII + b) * cw;
    if (h->ascii) {
        ui_draw_rect(w, ax, y, cw, fh, fx, true);
        if (has)
            ui_draw_text(w, ax, y, (char[]){ line[COL_ASCII + b], '\0' }, bg, -1);
        ui_draw_rect(w, hx - 1, y, 2 * cw + 2, fh, fx, false);
    } else {
        ui_draw_rect(w, hx, y, 2 * cw, fh, fx, true);
        if (has)
            ui_draw_text(w, hx, y, (char[]){ line[hex_col(b)], line[hex_col(b) + 1], '\0' }, bg,
                         -1);
        ui_draw_rect(w, ax - 1, y, cw + 2, fh, fx, false);
    }
}

static void paint(ui_widget *w, hexv *h)
{
    bool enabled = ui_widget_enabled(w);
    int fh = ui_font_height(w);
    ui_draw_rect(w, 0, 0, w->w, w->h, ui_color(enabled ? UI_COLOR_FIELD : UI_COLOR_FACE), true);
    ui_draw_bevel(w, 0, 0, w->w, w->h, true);
    bool focused = enabled && ui_widget_has_focus(w);
    int fg = ui_color(enabled ? UI_COLOR_FIELD_TEXT : UI_COLOR_TEXT_DISABLED);
    int vr = vis_rows(w);
    for (int i = 0; i < vr && h->top + i < total_rows(h); i++)
        paint_row(w, h, h->top + i, PAD + i * fh, focused, fg);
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
    show_cursor(w, h);
    ui_widget_invalidate(w);
}

static int page_rows(ui_widget *w)
{
    return vis_rows(w) - 1 > 0 ? vis_rows(w) - 1 : 1;
}

// ---- Clipboard -----------------------------------------------------------------------

// 1 done, 0 not applicable, -1 a clipboard error (logged).
static int edit_cmd(ui_widget *w, hexv *h, ui_edit_cmd cmd)
{
    size_t lo, hi;
    range(h, &lo, &hi);
    switch (cmd) {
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
        return r < 0 ? -1 : 1;
    }
    case UI_EDIT_SELECT_ALL:
        h->anchor = 0;
        h->cur = h->n;
        show_cursor(w, h);
        ui_widget_invalidate(w);
        ui_emit(w, UI_HEX_CURSOR, NULL);
        return 1;
    case UI_EDIT_CUT:
    case UI_EDIT_PASTE:
    case UI_EDIT_UNDO:
    case UI_EDIT_REDO:
        return 0;   // editing comes with 9.16a2
    }
    return 0;
}

static int context(ui_widget *w, hexv *h, const ui_context *c)
{
    if (ui_emit(w, UI_CONTEXT, (void *)c) == 1)
        return 1;
    if (!ui_widget_has_focus(w))
        ui_widget_focus(w);
    if (ui__clip_menu(w, c, false, h->cur != h->anchor, false) == 0)
        h->own_menu = true;
    return 1;
}

// ---- Keys ----------------------------------------------------------------------------

static bool key_down(ui_widget *w, hexv *h, const ui_key *k)
{
    if (k->mods & ~(UI_MOD_SHIFT | UI_MOD_CTRL))
        return false;
    int cmd = ui__clip_key(k);
    if (cmd >= 0) {
        edit_cmd(w, h, (ui_edit_cmd)cmd);
        return true;
    }
    bool shift = k->mods & UI_MOD_SHIFT, ctrl = k->mods & UI_MOD_CTRL;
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
    if (b == a) {
        h->anchor = h->cur = a;
    } else if (b > a) {
        h->anchor = a;
        h->cur = b + 1 > h->n ? h->n : b + 1;
    } else {
        h->anchor = a + 1 > h->n ? h->n : a + 1;
        h->cur = b;
    }
    show_cursor(w, h);
    ui_widget_invalidate(w);
    ui_emit(w, UI_HEX_CURSOR, NULL);
}

// ---- The proc ------------------------------------------------------------------------

static int hex_proc(ui_widget *w, int msg, void *arg)
{
    hexv *h = data_of(w);
    switch (msg) {
    case UI_MSG_DESTROY:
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

int ui_hex_select(ui_widget *w, size_t start, size_t end)
{
    hexv *h = hex_of(w, "ui_hex_select");
    if (h == NULL)
        return -1;
    h->anchor = start > h->n ? h->n : start;
    h->cur = end > h->n ? h->n : end;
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
