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
#include "ui_term_internal.h"

#define BLINK_MS 500   // cursor and blinking text
#define FLASH_MS 100   // the visual bell
#define MAX_CELLS 500  // rows or columns

typedef struct {
    VTerm *vt;
    VTermScreen *screen;
    int rows, cols;
    int fg, bg, gray;            // default colors, and what ANSI 8 shows as
    VTermPos cursor;
    bool cursor_visible;         // the program's choice (DECTCEM)
    bool cursor_blink;
    int cursor_shape;            // VTERM_PROP_CURSORSHAPE_*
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
} term;

static int term_proc(ui_widget *w, int msg, void *arg);

static void cell_size(ui_widget *w, int *cw, int *ch)
{
    if (!ui__font_cell(w->font, cw, ch))
        *cw = *ch = 1;   // unreachable: set_font accepts only the built-in fonts
}

static void invalidate_cells(ui_widget *w, int row0, int row1, int col0, int col1)
{
    int cw, ch;
    cell_size(w, &cw, &ch);
    ui_widget_invalidate_rect(w, col0 * cw, row0 * ch, (col1 - col0) * cw, (row1 - row0) * ch);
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

static int on_damage(VTermRect r, void *user)
{
    invalidate_cells(user, r.start_row, r.end_row, r.start_col, r.end_col);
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
    .movecursor = on_movecursor,
    .settermprop = on_settermprop,
    .bell = on_bell,
};

static void on_output(const char *s, size_t len, void *user)
{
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
        return t->fg;
    if (VTERM_COLOR_IS_DEFAULT_BG(&c))
        return t->bg;
    if (VTERM_COLOR_IS_INDEXED(&c) && c.indexed.idx < 16)
        return ui_term__ansi((uint8_t)(c.indexed.idx + (bright && c.indexed.idx < 8 ? 8 : 0)),
                             (uint8_t)t->gray);
    vterm_screen_convert_color_to_rgb(t->screen, &c);   // 256 colors, true color
    return ui_term__rgb(c.rgb.red, c.rgb.green, c.rgb.blue, (uint8_t)t->gray);
}

// block: the cell under a block cursor.
static pen pen_of(term *t, const VTermScreenCell *c, bool block)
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
    if (c->attrs.blink) {
        t->blink_text_seen = true;
        if (!t->blink_on) {   // the off phase: the text is gone
            p.fg = p.bg;
            p.underline = p.strike = false;
        }
    }
    if (block) {
        p.fg = p.bg;
        p.bg = TERM_LIME;
    }
    return p;
}

static size_t put_utf8(char *out, uint32_t ch)
{
    if (ch < 0x80) {
        out[0] = (char)ch;
        return 1;
    }
    if (ch < 0x800) {
        out[0] = (char)(0xC0 | ch >> 6);
        out[1] = (char)(0x80 | (ch & 0x3F));
        return 2;
    }
    if (ch < 0x10000) {
        out[0] = (char)(0xE0 | ch >> 12);
        out[1] = (char)(0x80 | (ch >> 6 & 0x3F));
        out[2] = (char)(0x80 | (ch & 0x3F));
        return 3;
    }
    out[0] = (char)(0xF0 | ch >> 18);
    out[1] = (char)(0x80 | (ch >> 12 & 0x3F));
    out[2] = (char)(0x80 | (ch >> 6 & 0x3F));
    out[3] = (char)(0x80 | (ch & 0x3F));
    return 4;
}

// The cell's character as UTF-8. A wide character (both halves) is the font's
// replacement character: the fonts are Latin-only, and the width stays visible.
static size_t glyph_of(const VTermScreenCell *c, bool right_half, char *out)
{
    if (right_half || c->width == 2)
        return put_utf8(out, 0xFFFD);
    uint32_t ch = c->chars[0];
    if (ch == 0 || ch < 0x20 || ch == 0x7F || ch > 0x10FFFF)
        ch = ' ';
    return put_utf8(out, ch);
}

static bool cursor_shows(ui_widget *w, const term *t)
{
    // Unfocused: hollow and steady.
    return t->cursor_visible && (!ui_widget_has_focus(w) || t->blink_on || !t->cursor_blink);
}

static void paint_run(ui_widget *w, int row, int col, int n, const pen *p, size_t bytes)
{
    int cw, ch;
    cell_size(w, &cw, &ch);
    term *t = ui_widget_data(w);
    t->run[bytes] = '\0';
    int x = col * cw, y = row * ch;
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
    for (int col = col0; col < col1; col++) {
        VTermScreenCell c;
        if (!vterm_screen_get_cell(t->screen, (VTermPos){ .row = row, .col = col }, &c))
            continue;
        // The right half of a wide character has no pen of its own.
        bool right_half = c.chars[0] == (uint32_t)-1;
        if (right_half && col > 0)
            vterm_screen_get_cell(t->screen, (VTermPos){ .row = row, .col = col - 1 }, &c);
        bool under = show && focus && block && row == t->cursor.row && col == t->cursor.col;
        pen p = pen_of(t, &c, under);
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
        int x = t->cursor.col * cw, y = row * ch;
        if (t->cursor_shape == VTERM_PROP_CURSORSHAPE_UNDERLINE)
            ui_draw_rect(w, x, y + ch - 2, cw, 2, TERM_LIME, true);
        else if (t->cursor_shape == VTERM_PROP_CURSORSHAPE_BAR_LEFT)
            ui_draw_rect(w, x, y, 2, ch, TERM_LIME, true);
        else if (block && !focus)
            ui_draw_rect(w, x, y, cw, ch, TERM_LIME, false);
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
    int right = t->cols * cw, bottom = t->rows * ch;
    if (w->w > right)
        ui_draw_rect(w, right, 0, w->w - right, w->h, bg, true);
    if (w->h > bottom)
        ui_draw_rect(w, 0, bottom, right, w->h - bottom, bg, true);
    int row0 = p->y / ch, row1 = (p->y + p->h - 1) / ch;
    int col0 = p->x / cw, col1 = (p->x + p->w - 1) / cw;
    row1 = row1 < t->rows - 1 ? row1 : t->rows - 1;
    col1 = col1 < t->cols - 1 ? col1 : t->cols - 1;
    for (int row = row0; row <= row1; row++)
        paint_row(w, t, row, col0, col1 + 1);
}

// ---- The proc ------------------------------------------------------------------

static int set_rows_cols(ui_widget *w, term *t, int rows, int cols)
{
    char *run = realloc(t->run, (size_t)cols * 4 + 1);
    if (run == NULL)
        return ENOMEM;
    t->run = run;
    t->rows = rows;
    t->cols = cols;
    vterm_set_size(t->vt, rows, cols);
    vterm_screen_flush_damage(t->screen);
    if (t->cursor.row >= rows || t->cursor.col >= cols)
        t->cursor = (VTermPos){ .row = rows - 1 < t->cursor.row ? rows - 1 : t->cursor.row,
                                .col = cols - 1 < t->cursor.col ? cols - 1 : t->cursor.col };
    ui_widget_invalidate(w);
    return 0;
}

static int create(ui_widget *w, term *t)
{
    *t = (term){ .rows = 25, .cols = 80, .fg = TERM_WHITE, .bg = TERM_BLACK, .gray = TERM_SKY_BLUE,
                 .cursor_visible = true, .cursor_blink = true,
                 .cursor_shape = VTERM_PROP_CURSORSHAPE_BLOCK, .blink_on = true,
                 .blink_timer = -1, .flash_timer = -1 };
    t->run = malloc((size_t)t->cols * 4 + 1);
    t->vt = vterm_new(t->rows, t->cols);
    if (t->run == NULL || t->vt == NULL) {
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
    if (t->flash_timer >= 0)
        ui_timer_cancel(t->flash_timer);
    if (t->vt != NULL)
        vterm_free(t->vt);
    free(t->run);
    t->vt = NULL;
    t->run = NULL;
    t->blink_timer = t->flash_timer = -1;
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
        int cols = s->w / cw < 1 ? 1 : s->w / cw, rows = s->h / ch < 1 ? 1 : s->h / ch;
        cols = cols > MAX_CELLS ? MAX_CELLS : cols;
        rows = rows > MAX_CELLS ? MAX_CELLS : rows;
        if (t->vt == NULL || (rows == t->rows && cols == t->cols)) {
            ui_widget_invalidate(w);   // the strip's size changed
            return 1;
        }
        if (set_rows_cols(w, t, rows, cols) != 0)
            ui__fail("ui_term", ENOMEM, "resize to %dx%d: out of memory", rows, cols);
        else
            ui_emit(w, UI_TERM_RESIZED, NULL);
        return 1;
    }
    case UI_MSG_FOCUS_IN:
    case UI_MSG_FOCUS_OUT:
        invalidate_cursor(w, t);   // hollow or solid; the paint starts or stops the blink
        return 1;
    case UI_MSG_KEY_DOWN:
        if (t->vt != NULL) {
            blink_restart(w, t);
            ui_term__key(t->vt, arg);
        }
        return 1;   // a terminal takes every key: Tab, Enter and Esc too
    case UI_MSG_KEY_UP:
        return 1;
    case UI_MSG_MOUSE_DOWN:   // the click focused it; selection and reports are 9.3b
    case UI_MSG_MOUSE_UP:
    case UI_MSG_MOUSE_MOVE:
        return 1;
    case UI_MSG_CONTEXT: {
        // Shift+F10 is the program's F10; the Menu key shares the message and
        // sends it too. No menu yet (9.3b).
        const ui_context *c = arg;
        if (c->keyboard && t->vt != NULL)
            vterm_keyboard_key(t->vt, VTERM_KEY_FUNCTION(10), VTERM_MOD_SHIFT);
        return 1;
    }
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
    vterm_input_write(t->vt, bytes, len);
    vterm_screen_flush_damage(t->screen);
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
    if (!ui__alive(w, "ui_term_pixels"))
        return (ui_size){ 0, 0 };
    cell_size(w, &cw, &ch);
    return (ui_size){ cols * cw, rows * ch };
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
