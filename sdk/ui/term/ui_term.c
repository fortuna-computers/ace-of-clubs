// The terminal widget (task 9.3a): libvterm's screen drawn with ui_draw_text,
// its keys and replies emitted as UI_TERM_INPUT. Modeled on the graphics
// card's terminal mode (fortuna-graphics-card src/terminal/terminal.c, same
// author and license): same colors, cursor and attributes; the drawing differs
// because a window repaints from its state (damage invalidates cells, PAINT
// draws them), where the card draws into its framebuffer at once.
#include "ui_term.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "ui_internal.h"
#include "ui_hid.h"
#include "ui_term_internal.h"

#define BLINK_MS 500   // cursor and blinking text
#define FLASH_MS 100   // the visual bell
#define MAX_CELLS 500  // rows or columns
#define MAX_SCROLLBACK 100000
#define DEFAULT_SCROLLBACK 1000
#define WHEEL_LINES 3
#define AUTOSCROLL_MS 50   // while a selection is dragged past the top or bottom edge


enum { DRAG_NONE, DRAG_SELECT, DRAG_REPORT };
enum { MENU_COPY = UI_EDIT_COPY + 1, MENU_PASTE = UI_EDIT_PASTE + 1,
       MENU_SELECT_ALL = UI_EDIT_SELECT_ALL + 1, MENU_CLEAR = 10 };

typedef struct {
    VTerm *vt;
    VTermScreen *screen;
    int rows, cols;
    int fg, bg, gray;            // default colors, and what ANSI 8 shows as
    VTermPos cursor;
    bool cursor_visible;         // the program's choice (DECTCEM)
    bool cursor_blink;
    int cursor_shape;            // VTERM_PROP_CURSORSHAPE_*
    int cursor_color;            // card palette number
    bool blink_on;               // the phase of the cursor and blinking text
    bool blink_text_seen;        // a blinking cell was painted: the tick repaints all
    int blink_timer, flash_timer;   // ids, -1: none
    bool flash;                  // the visual bell: colors inverted
    bool bell_pending;           // events sent when the write is done
    bool title_pending;
    char title[WM_TITLE_MAX + 1];
    size_t title_len;
    bool title_cut;
    char *run;                   // one painted run of cells as UTF-8
    VTermScreenCell *rowbuf;     // one row of cells, for painting and the selection
    ui_widget *bar;              // the scrollbar
    int bar_state[3];            // what it shows now: rows in the scrollback, screen rows, offset
    ui_term_sb *sb;              // the rows that scrolled off the top
    int offset;                  // rows the view is scrolled back (0: at the bottom)
    bool altscreen;              // no scrollback there
    int mouse;                   // VTERM_PROP_MOUSE_*: what the program asked for
    ui_term_sel sel;
    int drag;                    // DRAG_* while a button is down
    int drag_button;             // the button reported to the program
    int autoscroll_timer, autoscroll_dir;
    int pointer_col;             // the pointer's column while dragging
    bool menu_ok;                // the right press may open the menu
    bool own_menu;               // our context menu is open
    bool sent;                   // a key just produced output
    char *collect;               // output gathered into one event (a paste)
    size_t collect_len, collect_cap;
    bool collecting;
    int inset_h, inset_v;        // empty pixels left and right, above and below the cells
    bool themed;                 // a text theme is on (ui_term_set_theme)
    int sel_fg, sel_bg;          // the theme's selection colors
    int bold_color;              // the theme's color for bold text on the default foreground; -1: none
    int spacing;                 // extra px under every row (the theme's)
} term;

static int term_proc(ui_widget *w, int msg, void *arg);

static void cell_size(ui_widget *w, int *cw, int *ch)
{
    if (!ui__font_cell(w->font, cw, ch))
        *cw = *ch = 1;   // unreachable: set_font accepts only the built-in fonts
    const term *t = ui_widget_data(w);
    if (t != NULL)
        *ch += t->spacing;   // a row is the font's cell plus the theme's spacing
}

// The text's width: what the scrollbar leaves.
static int text_width(const ui_widget *w)
{
    return w->w > UI_SCROLL_SIZE ? w->w - UI_SCROLL_SIZE : 0;
}

static void invalidate_text(ui_widget *w)
{
    ui_widget_invalidate_rect(w, 0, 0, text_width(w), w->h);
}

// Screen cells (a scrolled-back view shows them lower: all of it is repainted).
static void invalidate_cells(ui_widget *w, int row0, int row1, int col0, int col1)
{
    term *t = ui_widget_data(w);
    int cw, ch;
    cell_size(w, &cw, &ch);
    if (t->offset > 0)
        invalidate_text(w);
    else
        ui_widget_invalidate_rect(w, t->inset_h + col0 * cw, t->inset_v + row0 * ch, (col1 - col0) * cw,
                                  (row1 - row0) * ch);
}

// ---- Rows: the scrollback and the screen ---------------------------------------
//
// A line number counts the rows that ever scrolled off the top of the main
// screen, so a row keeps its number as it scrolls: the scrollback's rows are
// dropped + 0 .. dropped + count - 1, the screen's follow.

static long first_line(const term *t)
{
    return ui_term__sb_dropped(t->sb);
}

static long screen_line(const term *t, int row)
{
    return first_line(t) + ui_term__sb_count(t->sb) + row;
}

// The line shown at the view's row.
static long view_line(const term *t, int row)
{
    return screen_line(t, row) - t->offset;
}

static void line_cells(void *ctx, long line, VTermScreenCell *cells)
{
    term *t = ctx;
    long v = line - first_line(t);
    if (v >= 0 && v < ui_term__sb_count(t->sb)) {
        ui_term__sb_get(t->sb, (int)v, t->cols, cells);
        return;
    }
    int row = (int)(v - ui_term__sb_count(t->sb));
    for (int col = 0; col < t->cols; col++)
        if (row < 0 || !vterm_screen_get_cell(t->screen, (VTermPos){ .row = row, .col = col },
                                              &cells[col]))
            ui_term__blank_cell(&cells[col]);
}

static bool line_continued(void *ctx, long line)
{
    term *t = ctx;
    long v = line - first_line(t);
    int count = ui_term__sb_count(t->sb);
    if (v <= 0)
        return false;
    if (v < count)
        return ui_term__sb_full(t->sb, (int)v - 1);
    if (v - count >= t->rows)
        return false;
    return vterm_state_get_lineinfo(vterm_obtain_state(t->vt), (int)(v - count))->continuation;
}

static const ui_term_rows line_source = { line_cells, line_continued };

// ---- The view: scrollback offset and scrollbar ---------------------------------

static void bar_update(term *t)
{
    int count = t->altscreen ? 0 : ui_term__sb_count(t->sb);
    int state[3] = { count, t->rows, t->offset };
    if (t->bar != NULL && memcmp(state, t->bar_state, sizeof state) != 0) {
        memcpy(t->bar_state, state, sizeof state);
        ui_scroll_set(t->bar, 0, count + t->rows, t->rows, count - t->offset);
    }
}

// The view goes to this offset (clamped); repaints when it moves.
static void set_offset(ui_widget *w, term *t, int offset)
{
    int max = t->altscreen ? 0 : ui_term__sb_count(t->sb);
    offset = offset < 0 ? 0 : offset > max ? max : offset;
    if (offset != t->offset) {
        t->offset = offset;
        invalidate_text(w);
    }
    bar_update(t);
}

static void bar_changed(ui_widget *bar, int event, void *arg, void *user)
{
    (void)event;
    (void)arg;
    ui_widget *w = user;
    term *t = ui_widget_data(w);
    int count = t->altscreen ? 0 : ui_term__sb_count(t->sb);
    set_offset(w, t, count - ui_scroll_value(bar));
}

static void invalidate_cursor(ui_widget *w, const term *t)
{
    invalidate_cells(w, t->cursor.row, t->cursor.row + 1, t->cursor.col, t->cursor.col + 1);
}

// ---- Blink and flash -----------------------------------------------------------

static void blink_tick(int id, void *user)
{
    (void)id;
    ui_widget *w = user;
    term *t = ui_widget_data(w);
    t->blink_on = !t->blink_on;
    if (t->blink_text_seen)
        ui_widget_invalidate(w);
    else
        invalidate_cursor(w, t);
}

static void blink_stop(term *t)
{
    if (t->blink_timer >= 0)
        ui_timer_cancel(t->blink_timer);
    t->blink_timer = -1;
}

// The cursor shows from the start of a new phase: after a key, or the focus.
static void blink_restart(ui_widget *w, term *t)
{
    blink_stop(t);
    t->blink_on = true;
    t->blink_timer = ui_timer(BLINK_MS, true, blink_tick, w);   // failure: it just doesn't blink
    invalidate_cursor(w, t);
}

// The timer runs only while the widget has the keyboard. Painting is where the
// library lets a widget know (the window losing the keyboard sends no message).
static void blink_sync(ui_widget *w, term *t)
{
    bool focused = ui_widget_has_focus(w);
    if (focused && t->blink_timer < 0) {
        t->blink_on = true;
        t->blink_timer = ui_timer(BLINK_MS, true, blink_tick, w);
    } else if (!focused && t->blink_timer >= 0) {
        blink_stop(t);
        t->blink_on = true;   // unfocused: the cursor is steady
    }
}

static void flash_end(int id, void *user)
{
    (void)id;
    ui_widget *w = user;
    term *t = ui_widget_data(w);
    t->flash_timer = -1;
    t->flash = false;
    ui_widget_invalidate(w);
}

static void flash_start(ui_widget *w, term *t)
{
    if (t->flash_timer >= 0)
        ui_timer_cancel(t->flash_timer);   // a bell during a flash makes it last longer
    t->flash_timer = ui_timer(FLASH_MS, false, flash_end, w);
    t->flash = t->flash_timer >= 0;
    ui_widget_invalidate(w);
}

// ---- libvterm's callbacks ------------------------------------------------------

// New output over the selected text takes the selection away.
static void sel_touched(ui_widget *w, term *t, int row0, int row1)
{
    if (ui_term__sel_touches(&t->sel, screen_line(t, row0), screen_line(t, row1))) {
        ui_term__sel_clear(&t->sel);
        invalidate_text(w);
    }
}

// A selection that reaches rows the scrollback let go of is gone.
static void sel_gone(ui_widget *w, term *t)
{
    ui_term_pos lo, hi;
    if (ui_term__sel_range(&t->sel, &lo, &hi) && lo.line < first_line(t)) {
        ui_term__sel_clear(&t->sel);
        invalidate_text(w);
    }
}

static int on_damage(VTermRect r, void *user)
{
    term *t = ui_widget_data(user);
    sel_touched(user, t, r.start_row, r.end_row);
    invalidate_cells(user, r.start_row, r.end_row, r.start_col, r.end_col);
    return 1;
}

// Rows scrolled: the text moved, and libvterm doesn't damage it. A scroll of
// the whole screen from the top is the scrollback taking the rows: they keep
// their line numbers, so the selection stays.
static int on_moverect(VTermRect dest, VTermRect src, void *user)
{
    ui_widget *w = user;
    term *t = ui_widget_data(w);
    bool into_scrollback = dest.start_row == 0 && dest.start_col == 0 && dest.end_col == t->cols
                           && !t->altscreen;
    if (!into_scrollback) {
        sel_touched(w, t, src.start_row < dest.start_row ? src.start_row : dest.start_row,
                    src.end_row > dest.end_row ? src.end_row : dest.end_row);
    }
    invalidate_cells(w, dest.start_row, dest.end_row, dest.start_col, dest.end_col);
    return 1;
}

static int on_sb_pushline(int cols, const VTermScreenCell *cells, void *user)
{
    term *t = ui_widget_data(user);
    if (ui_term__sb_push(t->sb, cols, cells) < 0)
        ui__fail("ui_term", ENOMEM, "scrollback: out of memory, a row is lost");
    return 1;
}

static int on_sb_popline(int cols, VTermScreenCell *cells, void *user)
{
    term *t = ui_widget_data(user);
    return ui_term__sb_pop(t->sb, cols, cells) ? 1 : 0;
}

static int on_sb_clear(void *user)
{
    ui_widget *w = user;
    term *t = ui_widget_data(w);
    ui_term__sb_clear(t->sb);
    sel_gone(w, t);
    set_offset(w, t, 0);
    return 1;
}

static int on_movecursor(VTermPos pos, VTermPos old, int visible, void *user)
{
    (void)visible;   // DECTCEM arrives as VTERM_PROP_CURSORVISIBLE
    ui_widget *w = user;
    term *t = ui_widget_data(w);
    (void)old;
    invalidate_cursor(w, t);
    t->cursor = pos;
    invalidate_cursor(w, t);
    return 1;
}

static void title_piece(term *t, VTermStringFragment f)
{
    if (f.initial) {
        t->title_len = 0;
        t->title_cut = false;
    }
    size_t room = WM_TITLE_MAX - t->title_len;
    size_t n = f.len < room ? f.len : room;
    memcpy(t->title + t->title_len, f.str, n);
    t->title_len += n;
    if (n < f.len)
        t->title_cut = true;
    if (f.final) {
        if (t->title_cut) {   // not in the middle of a code point
            while (t->title_len > 0 && ((unsigned char)t->title[t->title_len - 1] & 0xC0) == 0x80)
                t->title_len--;
            if (t->title_len > 0 && (unsigned char)t->title[t->title_len - 1] >= 0xC0)
                t->title_len--;
        }
        t->title[t->title_len] = '\0';
        t->title_pending = true;
    }
}

static int on_settermprop(VTermProp prop, VTermValue *val, void *user)
{
    ui_widget *w = user;
    term *t = ui_widget_data(w);
    switch (prop) {
    case VTERM_PROP_CURSORVISIBLE:
        t->cursor_visible = val->boolean;
        invalidate_cursor(w, t);
        break;
    case VTERM_PROP_CURSORBLINK:
        t->cursor_blink = val->boolean;
        invalidate_cursor(w, t);
        break;
    case VTERM_PROP_CURSORSHAPE:
        t->cursor_shape = val->number;
        invalidate_cursor(w, t);
        break;
    case VTERM_PROP_TITLE:
        title_piece(t, val->string);
        break;
    case VTERM_PROP_ALTSCREEN:
        t->altscreen = val->boolean;
        ui_term__sel_clear(&t->sel);   // another screen: the rows are not the same
        set_offset(w, t, 0);
        invalidate_text(w);
        break;
    case VTERM_PROP_MOUSE:
        t->mouse = val->number;
        break;
    default:
        break;   // the icon name, the alternate screen...: nothing to show
    }
    return 1;
}

static int on_bell(void *user)
{
    term *t = ui_widget_data(user);
    t->bell_pending = true;
    return 1;
}

static const VTermScreenCallbacks screen_callbacks = {
    .damage = on_damage,
    .moverect = on_moverect,
    .sb_pushline = on_sb_pushline,
    .sb_popline = on_sb_popline,
    .sb_clear = on_sb_clear,
    .movecursor = on_movecursor,
    .settermprop = on_settermprop,
    .bell = on_bell,
};

static int collect_add(term *t, const char *s, size_t len)
{
    if (t->collect_len + len > t->collect_cap) {
        size_t cap = t->collect_cap ? t->collect_cap * 2 : 256;
        while (cap < t->collect_len + len)
            cap *= 2;
        char *p = realloc(t->collect, cap);
        if (p == NULL)
            return -1;
        t->collect = p;
        t->collect_cap = cap;
    }
    memcpy(t->collect + t->collect_len, s, len);
    t->collect_len += len;
    return 0;
}

// What libvterm sends: keys, replies and mouse reports go out as one event
// each; a paste gathers its bytes (and the bracketing it adds) into one.
static void on_output(const char *s, size_t len, void *user)
{
    term *t = ui_widget_data(user);
    t->sent = true;
    if (t->collecting) {
        if (collect_add(t, s, len) < 0)
            ui__fail("ui_term", ENOMEM, "out of memory: part of the output is lost");
        return;
    }
    ui_term_data d = { s, len };
    ui_emit(user, UI_TERM_INPUT, &d);
}

// ---- Painting ------------------------------------------------------------------

// What a run of cells shares.
typedef struct {
    int fg, bg;
    bool underline, strike;
} pen;

static bool same_pen(const pen *a, const pen *b)
{
    return a->fg == b->fg && a->bg == b->bg && a->underline == b->underline
           && a->strike == b->strike;
}

static int card_color(const term *t, VTermColor c, bool bright)
{
    if (VTERM_COLOR_IS_DEFAULT_FG(&c))
        return bright && t->bold_color >= 0 ? t->bold_color : t->fg;
    if (VTERM_COLOR_IS_DEFAULT_BG(&c))
        return t->bg;
    if (VTERM_COLOR_IS_INDEXED(&c) && c.indexed.idx < 16)
        return ui_term__ansi((uint8_t)(c.indexed.idx + (bright && c.indexed.idx < 8 ? 8 : 0)),
                             (uint8_t)t->gray);
    vterm_screen_convert_color_to_rgb(t->screen, &c);   // 256 colors, true color
    return ui_term__rgb(c.rgb.red, c.rgb.green, c.rgb.blue, (uint8_t)t->gray);
}

// block: the cell under a block cursor. selected: inverted.
static pen pen_of(term *t, const VTermScreenCell *c, bool block, bool selected)
{
    pen p = {
        .fg = card_color(t, c->fg, c->attrs.bold),
        .bg = card_color(t, c->bg, false),
        .underline = c->attrs.underline != 0,
        .strike = c->attrs.strike,
    };
    if (c->attrs.reverse != t->flash) {   // the bell inverts the screen
        int swap = p.fg;
        p.fg = p.bg;
        p.bg = swap;
    }
    if (selected && t->themed) {
        p.fg = t->sel_fg;
        p.bg = t->sel_bg;
    } else if (selected) {
        int swap = p.fg;
        p.fg = p.bg;
        p.bg = swap;
    }
    if (c->attrs.blink) {
        t->blink_text_seen = true;
        if (!t->blink_on) {   // the off phase: the text is gone
            p.fg = p.bg;
            p.underline = p.strike = false;
        }
    }
    if (block) {
        p.fg = t->bg;
        p.bg = t->cursor_color;
    }
    return p;
}

// The cell's character as UTF-8. A wide character (both halves) is the font's
// replacement character: the fonts are Latin-only, and the width stays visible.
static size_t glyph_of(const VTermScreenCell *c, bool right_half, char *out)
{
    if (right_half || c->width == 2)
        return ui_term__utf8(out, 0xFFFD);
    uint32_t ch = c->chars[0];
    if (ch == 0 || ch < 0x20 || ch == 0x7F || ch > 0x10FFFF)
        ch = ' ';
    return ui_term__utf8(out, ch);
}

static bool cursor_shows(ui_widget *w, const term *t)
{
    // Unfocused: hollow and steady. Scrolled back, the cursor is out of view.
    return t->cursor_visible && t->offset == 0 && (!ui_widget_has_focus(w) || t->blink_on || !t->cursor_blink);
}

static void paint_run(ui_widget *w, int row, int col, int n, const pen *p, size_t bytes)
{
    int cw, ch;
    cell_size(w, &cw, &ch);
    term *t = ui_widget_data(w);
    t->run[bytes] = '\0';
    int x = t->inset_h + col * cw, y = t->inset_v + row * ch;
    ui_draw_text(w, x, y, t->run, p->fg, p->bg);
    if (p->underline)
        ui_draw_rect(w, x, y + ch - 2, n * cw, 1, p->fg, true);
    if (p->strike)
        ui_draw_rect(w, x, y + ch / 2, n * cw, 1, p->fg, true);
}

static void paint_row(ui_widget *w, term *t, int row, int col0, int col1)
{
    bool block = t->cursor_shape == VTERM_PROP_CURSORSHAPE_BLOCK;
    bool show = cursor_shows(w, t);
    bool focus = ui_widget_has_focus(w);
    pen cur = { 0 };
    int start = col0, n = 0;
    size_t bytes = 0;
    long line = view_line(t, row);
    line_cells(t, line, t->rowbuf);
    for (int col = col0; col < col1; col++) {
        VTermScreenCell c = t->rowbuf[col];
        // The right half of a wide character has no pen of its own.
        bool right_half = c.chars[0] == (uint32_t)-1;
        if (right_half && col > 0)
            c = t->rowbuf[col - 1];
        bool under = show && focus && block && row == t->cursor.row && col == t->cursor.col;
        bool selected = ui_term__sel_has(&t->sel, line, col)
                        || (right_half && ui_term__sel_has(&t->sel, line, col - 1))
                        || (!right_half && c.width == 2 && ui_term__sel_has(&t->sel, line, col + 1));
        pen p = pen_of(t, &c, under, selected);
        if (n > 0 && !same_pen(&p, &cur)) {
            paint_run(w, row, start, n, &cur, bytes);
            n = 0;
            bytes = 0;
        }
        if (n == 0) {
            start = col;
            cur = p;
        }
        bytes += glyph_of(&c, right_half, t->run + bytes);
        n++;
    }
    if (n > 0)
        paint_run(w, row, start, n, &cur, bytes);
    // The cursor's other shapes, over the cell.
    if (show && row == t->cursor.row && t->cursor.col >= col0 && t->cursor.col < col1) {
        int cw, ch;
        cell_size(w, &cw, &ch);
        int x = t->inset_h + t->cursor.col * cw, y = t->inset_v + row * ch;
        if (t->cursor_shape == VTERM_PROP_CURSORSHAPE_UNDERLINE)
            ui_draw_rect(w, x, y + ch - 2, cw, 2, t->cursor_color, true);
        else if (t->cursor_shape == VTERM_PROP_CURSORSHAPE_BAR_LEFT)
            ui_draw_rect(w, x, y, 2, ch, t->cursor_color, true);
        else if (block && !focus)
            ui_draw_rect(w, x, y, cw, ch, t->cursor_color, false);
    }
}

static void paint(ui_widget *w, term *t, const ui_paint *p)
{
    int cw, ch;
    cell_size(w, &cw, &ch);
    blink_sync(w, t);
    t->blink_text_seen = false;
    // The strips beside and below the whole cells.
    int bg = t->flash ? t->fg : t->bg;
    int left = t->inset_h, top = t->inset_v;
    int right = left + t->cols * cw, bottom = top + t->rows * ch, edge = text_width(w);
    if (left > 0)
        ui_draw_rect(w, 0, 0, left < edge ? left : edge, w->h, bg, true);
    if (top > 0)
        ui_draw_rect(w, left, 0, right - left, top, bg, true);
    if (edge > right)
        ui_draw_rect(w, right, 0, edge - right, w->h, bg, true);
    if (w->h > bottom)
        ui_draw_rect(w, left, bottom, right - left, w->h - bottom, bg, true);
    // The damage rect is in widget pixels: to cells, from the grid's origin.
    int px0 = p->x - left < 0 ? 0 : p->x - left, py0 = p->y - top < 0 ? 0 : p->y - top;
    int px1 = p->x + p->w - 1 - left, py1 = p->y + p->h - 1 - top;
    if (px1 < 0 || py1 < 0)
        return;
    int row0 = py0 / ch, row1 = py1 / ch;
    int col0 = px0 / cw, col1 = px1 / cw;
    row1 = row1 < t->rows - 1 ? row1 : t->rows - 1;
    col1 = col1 < t->cols - 1 ? col1 : t->cols - 1;
    for (int row = row0; row <= row1; row++)
        paint_row(w, t, row, col0, col1 + 1);
}

// ---- Selection, clipboard, paste ----------------------------------------------

// The cell under a pointer, clamped to the grid; dir is -1 above the grid, 1
// below it, else 0.
static void cell_at(ui_widget *w, int x, int y, int *row, int *col, int *dir)
{
    term *t = ui_widget_data(w);
    int cw, ch;
    cell_size(w, &cw, &ch);
    y -= t->inset_v;
    x -= t->inset_h;
    int r = y < 0 ? -1 : y / ch, c = x < 0 ? 0 : x / cw;
    if (dir != NULL)
        *dir = r < 0 ? -1 : r >= t->rows ? 1 : 0;
    *row = r < 0 ? 0 : r >= t->rows ? t->rows - 1 : r;
    *col = c >= t->cols ? t->cols - 1 : c;
}

static void invalidate_lines(ui_widget *w, term *t, long l0, long l1)
{
    if (l1 < l0) {
        long swap = l0;
        l0 = l1;
        l1 = swap;
    }
    long top = view_line(t, 0);
    if (l1 < top || l0 > top + t->rows - 1)
        return;
    int r0 = l0 < top ? 0 : (int)(l0 - top), r1 = l1 > top + t->rows - 1 ? t->rows - 1 : (int)(l1 - top);
    int cw, ch;
    cell_size(w, &cw, &ch);
    ui_widget_invalidate_rect(w, t->inset_h, t->inset_v + r0 * ch, t->cols * cw, (r1 - r0 + 1) * ch);
}

// 1 when a selection went to the clipboard, 0 when there is none, -1 on error.
static int copy_selection(term *t)
{
    if (!t->sel.active)
        return 0;
    char *text = ui_term__sel_text(&t->sel, t->cols, &line_source, t);
    if (text == NULL) {
        ui__fail("ui_term", ENOMEM, "copy: out of memory");
        return -1;
    }
    int r = ui_clip_set_text(text, strlen(text));
    free(text);
    return r < 0 ? -1 : 1;
}

// The clipboard to the program, as libvterm's paste: bracketed when the
// program turned that on, else raw with line breaks as Enter. Control
// characters are dropped (an Escape in the text could end the bracket early).
// 1 done, 0 nothing to paste, -1 on error.
static int paste(ui_widget *w, term *t)
{
    char *text = ui_clip_text();
    if (text == NULL)
        return -1;
    if (text[0] == '\0') {
        free(text);
        return 0;
    }
    t->collecting = true;
    t->collect_len = 0;
    vterm_keyboard_start_paste(t->vt);
    bool bracketed = t->collect_len > 0;   // libvterm sent the opening bracket
    for (const char *p = text; *p != '\0'; p++) {
        unsigned char c = (unsigned char)*p;
        char out = (char)c;
        if (c == '\r' || c == '\n') {
            if (c == '\r' && p[1] == '\n')
                p++;
            out = bracketed ? '\n' : '\r';
        } else if (c < 0x20 && c != '\t') {
            continue;
        } else if (c == 0x7F) {
            continue;
        }
        collect_add(t, &out, 1);
    }
    vterm_keyboard_end_paste(t->vt);
    t->collecting = false;
    free(text);
    set_offset(w, t, 0);   // what goes to the program snaps the view to the bottom
    ui_term_data d = { t->collect, t->collect_len };
    if (d.len > 0)
        ui_emit(w, UI_TERM_INPUT, &d);
    return 1;
}

static void select_all(ui_widget *w, term *t)
{
    int count = t->altscreen ? 0 : ui_term__sb_count(t->sb);
    ui_term__sel_all(&t->sel, screen_line(t, 0) - count, screen_line(t, t->rows - 1), t->cols);
    invalidate_text(w);
}

static void clear_scrollback(ui_widget *w, term *t)
{
    ui_term__sb_clear(t->sb);
    sel_gone(w, t);
    set_offset(w, t, 0);
}

// UI_MSG_EDIT: 1 done, 0 not applicable, -1 an error.
static int edit_cmd(ui_widget *w, term *t, ui_edit_cmd cmd)
{
    switch (cmd) {
    case UI_EDIT_COPY:
        return copy_selection(t);
    case UI_EDIT_PASTE:
        return paste(w, t);
    case UI_EDIT_SELECT_ALL:
        select_all(w, t);
        return 1;
    case UI_EDIT_CUT:
    case UI_EDIT_UNDO:
    case UI_EDIT_REDO:
        break;   // the screen is not editable
    }
    return 0;
}

// ---- The mouse --------------------------------------------------------------------

// The program takes the mouse, unless Shift is held.
static bool reporting(const term *t, unsigned mods)
{
    return t->mouse != VTERM_PROP_MOUSE_NONE && !(mods & UI_MOD_SHIFT);
}

static int vterm_button(int button)
{
    return button == UI_BUTTON_LEFT ? 1 : button == UI_BUTTON_MIDDLE ? 2 : 3;
}

static void autoscroll_stop(term *t)
{
    if (t->autoscroll_timer >= 0)
        ui_timer_cancel(t->autoscroll_timer);
    t->autoscroll_timer = -1;
}

// The selection's moving end goes to the view's row and column.
static void extend(ui_widget *w, term *t, int row, int col)
{
    long line = view_line(t, row);
    ui_term_pos a = t->sel.a, b = t->sel.b;
    if (t->sel.words) {
        int lo, hi;
        line_cells(t, line, t->rowbuf);
        ui_term__word_bounds(t->rowbuf, t->cols, col, &lo, &hi);
        ui_term__sel_drag_word(&t->sel, (ui_term_pos){ line, lo }, (ui_term_pos){ line, hi });
    } else {
        ui_term__sel_drag(&t->sel, (ui_term_pos){ line, col });
    }
    long lo = a.line, hi = a.line;
    ui_term_pos ends[] = { b, t->sel.a, t->sel.b };
    for (int i = 0; i < 3; i++) {
        lo = ends[i].line < lo ? ends[i].line : lo;
        hi = ends[i].line > hi ? ends[i].line : hi;
    }
    invalidate_lines(w, t, lo, hi);
}

static void autoscroll_tick(int id, void *user)
{
    (void)id;
    ui_widget *w = user;
    term *t = ui_widget_data(w);
    set_offset(w, t, t->offset - t->autoscroll_dir);
    extend(w, t, t->autoscroll_dir < 0 ? 0 : t->rows - 1, t->pointer_col);
}

static void drag_to(ui_widget *w, term *t, int x, int y)
{
    int row, col, dir;
    cell_at(w, x, y, &row, &col, &dir);
    t->pointer_col = col;
    t->autoscroll_dir = dir;
    if (dir == 0)
        autoscroll_stop(t);
    else if (t->autoscroll_timer < 0)
        t->autoscroll_timer = ui_timer(AUTOSCROLL_MS, true, autoscroll_tick, w);
    extend(w, t, row, col);
}

static void report_move(ui_widget *w, term *t, const ui_mouse *m)
{
    int row, col;
    cell_at(w, m->x, m->y, &row, &col, NULL);
    vterm_mouse_move(t->vt, row, col, ui_term__vmods(m->mods));
}

// The clicked row's text for UI_TERM_CLICK. Returns false when it can't be made.
static bool emit_click(ui_widget *w, term *t, int row, int col)
{
    VTermScreenCell *cells = t->rowbuf;
    line_cells(t, view_line(t, row), cells);
    int last = t->cols - 1;
    while (last >= 0 && (cells[last].chars[0] == 0 || cells[last].chars[0] == ' '))
        last--;
    char *text = malloc((size_t)(last + 1) * 4 * VTERM_MAX_CHARS_PER_CELL + 1);
    if (text == NULL) {
        ui__fail("ui_term", ENOMEM, "click: out of memory");
        return false;
    }
    size_t len = 0;
    int at = -1, prev = 0;
    for (int c = 0; c <= last; c++) {
        if (cells[c].chars[0] == (uint32_t)-1) {   // right half of a wide character
            if (c == col)
                at = prev;
            continue;
        }
        prev = (int)len;
        if (c == col)
            at = (int)len;
        if (cells[c].chars[0] == 0) {
            text[len++] = ' ';
            continue;
        }
        for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && cells[c].chars[i] != 0; i++)
            len += (size_t)ui_term__utf8(text + len, cells[c].chars[i]);
    }
    text[len] = '\0';
    ui_term_click ck = { text, len, at < 0 ? (int)len : at };
    ui_emit(w, UI_TERM_CLICK, &ck);
    free(text);
    return true;
}

static void mouse_down(ui_widget *w, term *t, const ui_mouse *m)
{
    t->menu_ok = false;
    // Ctrl+click is a link click, not a selection (Ctrl+Shift when the program has the mouse).
    bool ctrl_click = m->button == UI_BUTTON_LEFT && !m->double_click && (m->mods & UI_MOD_CTRL)
                      && (t->mouse == VTERM_PROP_MOUSE_NONE ? !(m->mods & UI_MOD_SHIFT)
                                                            : (m->mods & UI_MOD_SHIFT) != 0);
    if (ctrl_click) {
        int row, col;
        cell_at(w, m->x, m->y, &row, &col, NULL);
        emit_click(w, t, row, col);
        return;
    }
    if (reporting(t, m->mods)) {
        report_move(w, t, m);
        t->drag = DRAG_REPORT;
        t->drag_button = vterm_button(m->button);
        vterm_mouse_button(t->vt, t->drag_button, true, ui_term__vmods(m->mods));
        return;
    }
    if (m->button == UI_BUTTON_RIGHT)
        t->menu_ok = true;   // UI_MSG_CONTEXT follows
    else if (m->button == UI_BUTTON_MIDDLE)
        paste(w, t);
    else if (m->button == UI_BUTTON_LEFT) {
        int row, col;
        cell_at(w, m->x, m->y, &row, &col, NULL);
        long line = view_line(t, row);
        bool had = t->sel.active;
        if (m->double_click) {
            int lo, hi;
            line_cells(t, line, t->rowbuf);
            ui_term__word_bounds(t->rowbuf, t->cols, col, &lo, &hi);
            ui_term__sel_start_word(&t->sel, (ui_term_pos){ line, lo }, (ui_term_pos){ line, hi });
        } else {
            ui_term__sel_start(&t->sel, (ui_term_pos){ line, col });
        }
        t->drag = DRAG_SELECT;
        if (had || t->sel.active)
            invalidate_text(w);
    }
}

static void mouse_up(ui_widget *w, term *t, const ui_mouse *m)
{
    if (t->drag == DRAG_REPORT) {
        report_move(w, t, m);
        vterm_mouse_button(t->vt, t->drag_button, false, ui_term__vmods(m->mods));
        t->drag = DRAG_NONE;
    } else if (t->drag == DRAG_SELECT && m->button == UI_BUTTON_LEFT) {
        autoscroll_stop(t);
        t->drag = DRAG_NONE;
        t->sel.held = false;
        copy_selection(t);   // copy on select
    }
}

static void mouse_move(ui_widget *w, term *t, const ui_mouse *m)
{
    if (t->drag == DRAG_REPORT)
        report_move(w, t, m);
    else if (t->drag == DRAG_SELECT)
        drag_to(w, t, m->x, m->y);
}

static void wheel(ui_widget *w, term *t, const ui_mouse *m)
{
    if (reporting(t, m->mods)) {
        report_move(w, t, m);
        vterm_mouse_button(t->vt, m->wheel > 0 ? 4 : 5, true, ui_term__vmods(m->mods));
    } else if (!t->altscreen) {
        set_offset(w, t, t->offset + m->wheel * WHEEL_LINES);
    }
}

// ---- Menu ---------------------------------------------------------------------------

// UI_MSG_CONTEXT: the program's UI_CONTEXT callback, or the built-in menu.
static int context(ui_widget *w, term *t, const ui_context *c)
{
    if (c->keyboard) {
        // Shift+F10 is the program's F10; the Menu key shares the message and
        // sends it too.
        vterm_keyboard_key(t->vt, VTERM_KEY_FUNCTION(10), VTERM_MOD_SHIFT);
        return 1;
    }
    if (!t->menu_ok)
        return 1;   // the program has the mouse
    if (ui_emit(w, UI_CONTEXT, (void *)c) == 1)
        return 1;
    if (!ui_widget_has_focus(w))
        ui_widget_focus(w);
    const unsigned both = WM_MOD_CTRL | WM_MOD_SHIFT;
    wm_menu_item items[] = {
        { .id = MENU_COPY, .flags = t->sel.active ? 0 : WM_MENU_DISABLED, .mods = both,
          .key = 'C', .label = "Copy" },
        { .id = MENU_PASTE, .mods = both, .key = 'V', .label = "Paste" },
        { .id = MENU_SELECT_ALL, .label = "Select All" },
        { .flags = WM_MENU_SEPARATOR },
        { .id = MENU_CLEAR, .label = "Clear Scrollback" },
    };
    if (ui_popup_menu(w, c->x, c->y, items, sizeof items / sizeof items[0]) == 0)
        t->own_menu = true;
    return 1;
}

static int menu_pick(ui_widget *w, term *t, int id)
{
    if (!t->own_menu)
        return 0;
    switch (id) {
    case MENU_COPY:
    case MENU_PASTE:
    case MENU_SELECT_ALL:
        edit_cmd(w, t, (ui_edit_cmd)(id - 1));
        break;
    case MENU_CLEAR:
        clear_scrollback(w, t);
        break;
    default:
        return 0;
    }
    t->own_menu = false;
    return 1;
}

// ---- Keys ---------------------------------------------------------------------------

// Keys of ours; the rest go to the program. true: taken.
static bool own_key(ui_widget *w, term *t, const ui_key *k)
{
    if (k->mods == (UI_MOD_CTRL | UI_MOD_SHIFT) && (k->hid == HID_C || k->hid == HID_V)) {
        edit_cmd(w, t, k->hid == HID_C ? UI_EDIT_COPY : UI_EDIT_PASTE);
        return true;
    }
    if (k->mods == UI_MOD_SHIFT && !t->altscreen) {
        switch (k->hid) {
        case HID_PAGEUP:
            set_offset(w, t, t->offset + t->rows);
            return true;
        case HID_PAGEDOWN:
            set_offset(w, t, t->offset - t->rows);
            return true;
        case HID_UP:
            set_offset(w, t, t->offset + 1);
            return true;
        case HID_DOWN:
            set_offset(w, t, t->offset - 1);
            return true;
        }
    }
    return false;
}

// ---- The proc ------------------------------------------------------------------

static int set_rows_cols(ui_widget *w, term *t, int rows, int cols)
{
    char *run = realloc(t->run, (size_t)cols * 4 + 1);
    if (run == NULL)
        return ENOMEM;
    t->run = run;
    VTermScreenCell *rowbuf = realloc(t->rowbuf, (size_t)cols * sizeof *rowbuf);
    if (rowbuf == NULL)
        return ENOMEM;
    t->rowbuf = rowbuf;
    t->rows = rows;
    t->cols = cols;
    ui_term__sel_clear(&t->sel);   // the rows reflow
    vterm_set_size(t->vt, rows, cols);
    vterm_screen_flush_damage(t->screen);
    set_offset(w, t, t->offset);   // the scrollback may have grown or shrunk
    if (t->cursor.row >= rows || t->cursor.col >= cols)
        t->cursor = (VTermPos){ .row = rows - 1 < t->cursor.row ? rows - 1 : t->cursor.row,
                                .col = cols - 1 < t->cursor.col ? cols - 1 : t->cursor.col };
    ui_widget_invalidate(w);
    return 0;
}

static int create(ui_widget *w, term *t)
{
    *t = (term){ .rows = 25, .cols = 80, .bold_color = -1, .fg = TERM_WHITE, .bg = TERM_BLACK, .gray = TERM_SKY_BLUE,
                 .cursor_visible = true, .cursor_blink = true,
                 .cursor_shape = VTERM_PROP_CURSORSHAPE_BLOCK, .cursor_color = TERM_LIME,
                 .blink_on = true,
                 .blink_timer = -1, .flash_timer = -1, .autoscroll_timer = -1 };
    t->run = malloc((size_t)t->cols * 4 + 1);
    t->rowbuf = malloc((size_t)t->cols * sizeof *t->rowbuf);
    t->sb = ui_term__sb_new(DEFAULT_SCROLLBACK);
    t->vt = vterm_new(t->rows, t->cols);
    if (t->run == NULL || t->rowbuf == NULL || t->sb == NULL || t->vt == NULL) {
        ui__fail("ui_term_new", ENOMEM, "out of memory");
        return -1;
    }
    vterm_set_utf8(t->vt, 1);
    vterm_output_set_callback(t->vt, on_output, w);
    t->screen = vterm_obtain_screen(t->vt);
    vterm_screen_set_callbacks(t->screen, &screen_callbacks, w);
    vterm_screen_set_damage_merge(t->screen, VTERM_DAMAGE_SCROLL);   // flushed after each write
    vterm_screen_enable_altscreen(t->screen, 1);
    vterm_screen_reset(t->screen, 1);
    vterm_screen_flush_damage(t->screen);
    return 0;
}

static void destroy(term *t)
{
    blink_stop(t);
    autoscroll_stop(t);
    if (t->flash_timer >= 0)
        ui_timer_cancel(t->flash_timer);
    if (t->vt != NULL)
        vterm_free(t->vt);
    ui_term__sb_free(t->sb);
    free(t->run);
    free(t->rowbuf);
    free(t->collect);
    t->vt = NULL;
    t->run = NULL;
    t->rowbuf = NULL;
    t->sb = NULL;
    t->collect = NULL;
    t->blink_timer = t->flash_timer = t->autoscroll_timer = -1;
}

// Rows and columns for a widget of w x h pixels (whole cells inside the inset and
// the bar; at least one): resize the screen and say so when they change.
static void fit_cells(ui_widget *w, term *t, int width, int height)
{
    int cw, ch;
    cell_size(w, &cw, &ch);
    int cols = (width - UI_SCROLL_SIZE - 2 * t->inset_h) / cw;
    int rows = (height - 2 * t->inset_v) / ch;
    cols = cols < 1 ? 1 : cols > MAX_CELLS ? MAX_CELLS : cols;
    rows = rows < 1 ? 1 : rows > MAX_CELLS ? MAX_CELLS : rows;
    if (t->vt == NULL || (rows == t->rows && cols == t->cols)) {
        ui_widget_invalidate(w);   // the strips' size changed
        return;
    }
    if (set_rows_cols(w, t, rows, cols) != 0)
        ui__fail("ui_term", ENOMEM, "resize to %dx%d: out of memory", rows, cols);
    else
        ui_emit(w, UI_TERM_RESIZED, NULL);
}

static int term_proc(ui_widget *w, int msg, void *arg)
{
    term *t = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_CREATE:
        if (create(w, t) < 0)
            destroy(t);   // ui_term_new sees vt NULL and gives up
        return 1;
    case UI_MSG_DESTROY:
        destroy(t);
        return 1;
    case UI_MSG_PAINT:
        if (t->vt != NULL)
            paint(w, t, arg);
        return 1;
    case UI_MSG_RESIZE: {   // whole cells; at least one
        const ui_size *s = arg;
        int cw, ch;
        cell_size(w, &cw, &ch);
        if (t->bar != NULL)
            ui_widget_move(t->bar, s->w > UI_SCROLL_SIZE ? s->w - UI_SCROLL_SIZE : 0, 0, UI_SCROLL_SIZE,
                           s->h);
        fit_cells(w, t, s->w, s->h);
        return 1;
    }
    case UI_MSG_FOCUS_IN:
    case UI_MSG_FOCUS_OUT:
        invalidate_cursor(w, t);   // hollow or solid; the paint starts or stops the blink
        return 1;
    case UI_MSG_KEY_DOWN:
        if (t->vt != NULL && !own_key(w, t, arg)) {
            blink_restart(w, t);
            t->sent = false;
            ui_term__key(t->vt, arg);
            if (t->sent)
                set_offset(w, t, 0);   // what the program gets snaps the view to the bottom
        }
        return 1;   // a terminal takes every key: Tab, Enter and Esc too
    case UI_MSG_KEY_UP:
        return 1;
    case UI_MSG_MOUSE_DOWN:   // the click focused it
        if (t->vt != NULL)
            mouse_down(w, t, arg);
        return 1;
    case UI_MSG_MOUSE_UP:
        if (t->vt != NULL)
            mouse_up(w, t, arg);
        return 1;
    case UI_MSG_MOUSE_MOVE:
        if (t->vt != NULL)
            mouse_move(w, t, arg);
        return 1;
    case UI_MSG_WHEEL:
        if (t->vt != NULL)
            wheel(w, t, arg);
        return 1;
    case UI_MSG_CONTEXT:
        return t->vt != NULL ? context(w, t, arg) : 1;
    case UI_MSG_EDIT:
        return t->vt != NULL ? edit_cmd(w, t, *(ui_edit_cmd *)arg) : 0;
    case UI_MSG_MENU:
        if (t->vt != NULL && menu_pick(w, t, *(int *)arg))
            return 1;
        break;
    case UI_MSG_MENU_CLOSED:
        t->own_menu = false;
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

// ---- The interface -------------------------------------------------------------

static term *get(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return NULL;
    if (w->proc != term_proc) {
        ui__fail(fn, EINVAL, "not a terminal");
        return NULL;
    }
    return ui_widget_data(w);
}

ui_widget *ui_term_new(ui_widget *parent, int x, int y, int rows, int cols)
{
    if (rows < 1 || cols < 1 || rows > MAX_CELLS || cols > MAX_CELLS) {
        ui__fail("ui_term_new", EINVAL, "size %dx%d: 1..%d rows and columns", rows, cols,
                 MAX_CELLS);
        return NULL;
    }
    ui_widget *w = ui_widget_new(parent, term_proc, x, y, 0, 0, sizeof(term));
    if (w == NULL)
        return NULL;
    term *t = ui_widget_data(w);
    if (t->vt == NULL) {   // CREATE failed
        ui_widget_destroy(w);
        return NULL;
    }
    ui_widget_set_flags(w, UI_FOCUSABLE);
    t->bar = ui_scroll_new(w, 0, 0, UI_SCROLL_SIZE, UI_SCROLL_SIZE, true);
    if (t->bar == NULL) {
        ui_widget_destroy(w);
        return NULL;
    }
    ui_on(t->bar, UI_CHANGED, bar_changed, w);
    // The size by the widget's own RESIZE, as a program's later resizes.
    ui_size px = ui_term_pixels(w, rows, cols);
    ui_widget_move(w, x, y, px.w, px.h);
    return w;
}

int ui_term_write(ui_widget *w, const void *bytes, size_t len)
{
    term *t = get(w, "ui_term_write");
    if (t == NULL)
        return -1;
    if (bytes == NULL && len > 0)
        return ui__fail("ui_term_write", EINVAL, "no bytes (NULL)");
    if (len > 0)
        set_offset(w, t, 0);   // output snaps the view to the bottom
    vterm_input_write(t->vt, bytes, len);
    vterm_screen_flush_damage(t->screen);
    sel_gone(w, t);
    bar_update(t);
    // The events wait until libvterm is done: a handler may write again.
    if (t->bell_pending) {
        t->bell_pending = false;
        flash_start(w, t);
        ui_emit(w, UI_TERM_BELL, NULL);
    }
    if (t->title_pending) {
        t->title_pending = false;
        char title[WM_TITLE_MAX + 1];
        memcpy(title, t->title, sizeof title);
        ui_emit(w, UI_TERM_TITLE, title);
    }
    return 0;
}

void ui_term_size(ui_widget *w, int *rows, int *cols)
{
    term *t = get(w, "ui_term_size");
    *rows = t != NULL ? t->rows : 0;
    *cols = t != NULL ? t->cols : 0;
}

ui_size ui_term_pixels(ui_widget *w, int rows, int cols)
{
    int cw, ch;
    term *t = get(w, "ui_term_pixels");
    if (t == NULL)
        return (ui_size){ 0, 0 };
    cell_size(w, &cw, &ch);
    return (ui_size){ cols * cw + 2 * t->inset_h + UI_SCROLL_SIZE, rows * ch + 2 * t->inset_v };
}

int ui_term_set_inset(ui_widget *w, int h, int v)
{
    term *t = get(w, "ui_term_set_inset");
    if (t == NULL)
        return -1;
    if (h < 0 || h > 255 || v < 0 || v > 255)
        return ui__fail("ui_term_set_inset", EINVAL, "inset %d,%d out of range 0-255", h, v);
    if (h == t->inset_h && v == t->inset_v)
        return 0;
    t->inset_h = h;
    t->inset_v = v;
    fit_cells(w, t, w->w, w->h);
    return 0;
}

int ui_term_set_theme(ui_widget *w, const ui_text_theme *th)
{
    term *t = get(w, "ui_term_set_theme");
    if (t == NULL)
        return -1;
    t->themed = th != NULL;
    t->bold_color = -1;
    if (th == NULL) {
        t->spacing = 0;
        ui_widget_invalidate(w);
        return 0;
    }
    t->fg = th->fg;
    t->bg = th->bg;
    t->sel_fg = th->sel_fg;
    t->sel_bg = th->sel_bg;
    t->bold_color = th->bold;
    t->spacing = th->spacing < 0 ? 0 : th->spacing;
    t->inset_h = t->inset_v = th->margin < 0 ? 0 : th->margin;
    ui__theme_font(w, th->font);
    fit_cells(w, t, w->w, w->h);
    ui_widget_invalidate(w);
    return 0;
}

int ui_term_set_colors(ui_widget *w, int fg, int bg)
{
    term *t = get(w, "ui_term_set_colors");
    if (t == NULL)
        return -1;
    if (fg < 0 || fg > 15 || bg < 0 || bg > 15)
        return ui__fail("ui_term_set_colors", EINVAL, "colors %d, %d: 0..15", fg, bg);
    t->fg = fg;
    t->bg = bg;
    ui_widget_invalidate(w);
    return 0;
}

int ui_term_set_cursor(ui_widget *w, int color, int shape, bool blink)
{
    term *t = get(w, "ui_term_set_cursor");
    if (t == NULL)
        return -1;
    if (color < 0 || color > 15 || shape < UI_TERM_CURSOR_BLOCK || shape > UI_TERM_CURSOR_BAR)
        return ui__fail("ui_term_set_cursor", EINVAL, "color %d (0..15), shape %d (0..2)", color, shape);
    static const int vshape[] = { VTERM_PROP_CURSORSHAPE_BLOCK, VTERM_PROP_CURSORSHAPE_UNDERLINE,
                                  VTERM_PROP_CURSORSHAPE_BAR_LEFT };
    invalidate_cursor(w, t);
    t->cursor_color = color;
    t->cursor_shape = vshape[shape];
    t->cursor_blink = blink;
    invalidate_cursor(w, t);
    return 0;
}

int ui_term_set_scrollback(ui_widget *w, int lines)
{
    term *t = get(w, "ui_term_set_scrollback");
    if (t == NULL)
        return -1;
    if (lines < 0 || lines > MAX_SCROLLBACK)
        return ui__fail("ui_term_set_scrollback", EINVAL, "%d lines: 0..%d", lines, MAX_SCROLLBACK);
    if (ui_term__sb_set_capacity(t->sb, lines) < 0)
        return ui__fail("ui_term_set_scrollback", ENOMEM, "%d lines: out of memory", lines);
    sel_gone(w, t);
    set_offset(w, t, t->offset);
    return 0;
}

void ui_term_clear_scrollback(ui_widget *w)
{
    term *t = get(w, "ui_term_clear_scrollback");
    if (t != NULL)
        clear_scrollback(w, t);
}
