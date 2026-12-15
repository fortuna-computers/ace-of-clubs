// Text field (task 9.2.5): one line of UTF-8 with a cursor, a selection,
// a password mode and a blinking cursor. The buffer logic is ui_edit.c
// (pure); this file maps keys and the mouse to it and draws the result.
//
// The text lives in w->text (so ui_widget_text works); the ui_edit borrows
// that pointer for each message (`sync_in`) and hands it back after a
// change (`sync_out`). One code point is one font cell (font 0 is fixed
// width), so the view works in cells: `scroll` is the first visible cell.
#include "ui_internal.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define HID_ENTER 0x28
#define HID_BACKSPACE 0x2A
#define HID_A 0x04
#define HID_HOME 0x4A
#define HID_DELETE 0x4C
#define HID_END 0x4D
#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define HID_KP_ENTER 0x58

#define PAD 3                 // between the bevel and the text
#define DEFAULT_MAX 255
#define DEFAULT_CELLS 20

typedef struct {
    ui_edit ed;
    bool password;
    bool dragging;            // the left button went down on the field
    bool by_word;             // ... with a double-click: the drag extends by words
    size_t word_from, word_to;   // the double-clicked word (bytes)
    bool blink_on;            // the cursor is in its visible half
    int timer;                // the blink timer's id; 0: none
    size_t scroll;            // first visible cell
    bool own_menu;            // the built-in Cut/Copy/Paste menu is open
} field;

static field *sync_in(ui_widget *w)
{
    field *f = ui_widget_data(w);
    f->ed.text = w->text;
    return f;
}

static void sync_out(ui_widget *w, field *f)
{
    w->text = f->ed.text;
}

static int cell_w(ui_widget *w)
{
    int cw = ui_text_width(w, "0");
    return cw > 0 ? cw : 1;
}

// Whole cells that fit between the paddings (at least 1).
static size_t visible(ui_widget *w)
{
    int n = (w->w - 2 * PAD) / cell_w(w);
    return n < 1 ? 1 : (size_t)n;
}

// The cell of byte offset `byte` in s.
static size_t cell_of(const char *s, size_t byte)
{
    size_t n = 0;
    for (size_t i = 0; i < byte && s[i] != '\0'; i = ui__utf8_next(s, i))
        n++;
    return n;
}

// The byte offset of cell `cell` (the end when past it).
static size_t byte_of(const char *s, size_t cell)
{
    size_t i = 0;
    while (cell-- > 0 && s[i] != '\0')
        i = ui__utf8_next(s, i);
    return i;
}

// Move the scroll only as much as needed to show the cursor, and not
// further right than the text's end needs.
static void fix_scroll(ui_widget *w, field *f)
{
    const char *s = ui__edit_str(&f->ed);
    size_t count = ui__utf8_count(s), vis = visible(w), cc = cell_of(s, f->ed.cur);
    size_t max_scroll = count > vis ? count - vis : 0;
    if (f->scroll > max_scroll)
        f->scroll = max_scroll;
    if (cc < f->scroll)
        f->scroll = cc;
    else if (cc > f->scroll + vis)
        f->scroll = cc - vis;
}

// ---- Blink ------------------------------------------------------------------------

static void blink_tick(int id, void *user)
{
    (void)id;
    ui_widget *w = user;
    if (w->dying)
        return;   // the destroy cancels the timer
    field *f = ui_widget_data(w);
    if (!ui_widget_has_focus(w)) {
        ui_timer_cancel(f->timer);
        f->timer = 0;
        ui_widget_invalidate(w);
        return;
    }
    f->blink_on = !f->blink_on;
    ui_widget_invalidate(w);
}

// The timer runs only while the field has the focus and its window the
// keyboard; restart shows the cursor and starts a new period.
static void blink_sync(ui_widget *w, field *f, bool restart)
{
    bool want = ui_widget_has_focus(w) && ui_widget_enabled(w);
    if (!want || restart) {
        if (f->timer != 0)
            ui_timer_cancel(f->timer);
        f->timer = 0;
    }
    if (!want)
        return;
    if (restart || f->timer == 0)
        f->blink_on = true;
    if (f->timer == 0) {
        int id = ui_timer(UI_CURSOR_BLINK_MS, true, blink_tick, w);
        f->timer = id > 0 ? id : 0;
    }
}

// ---- Painting -------------------------------------------------------------------------

// Draw cells [from, to) of s (already limited to the visible ones) at cell
// position `at` of the view.
static void draw_cells(ui_widget *w, const char *s, size_t from, size_t to, size_t first,
                       int fg)
{
    if (to <= from)
        return;
    size_t b0 = byte_of(s, from), b1 = byte_of(s, to);
    char *piece = malloc(b1 - b0 + 1);
    if (piece == NULL)
        return;
    memcpy(piece, s + b0, b1 - b0);
    piece[b1 - b0] = '\0';
    ui_draw_text(w, PAD + (int)(from - first) * cell_w(w), (w->h - ui_font_height(w)) / 2, piece,
                 fg, -1);
    free(piece);
}

static void paint(ui_widget *w, field *f)
{
    bool enabled = ui_widget_enabled(w);
    blink_sync(w, f, false);
    fix_scroll(w, f);
    int cw = cell_w(w), fh = ui_font_height(w), ty = (w->h - fh) / 2;
    ui_draw_rect(w, 0, 0, w->w, w->h, ui_color(enabled ? UI_COLOR_FIELD : UI_COLOR_FACE), true);
    ui_draw_bevel(w, 0, 0, w->w, w->h, true);

    const char *real = ui__edit_str(&f->ed);
    size_t count = ui__utf8_count(real);
    char *stars = NULL;
    const char *s = real;
    if (f->password) {
        stars = malloc(count + 1);
        if (stars == NULL)
            return;
        memset(stars, '*', count);
        stars[count] = '\0';
        s = stars;
    }
    size_t first = f->scroll, last = first + visible(w);
    if (last > count)
        last = count;
    bool focused = enabled && ui_widget_has_focus(w);
    size_t sa = 0, sb = 0;
    if (focused) {
        size_t a, b;
        ui__edit_range(&f->ed, &a, &b);
        sa = cell_of(real, a);
        sb = cell_of(real, b);
        sa = sa < first ? first : sa > last ? last : sa;
        sb = sb < first ? first : sb > last ? last : sb;
    } else {
        sa = sb = last;
    }
    int fg = ui_color(enabled ? UI_COLOR_FIELD_TEXT : UI_COLOR_TEXT_DISABLED);
    if (sb > sa)
        ui_draw_rect(w, PAD + (int)(sa - first) * cw, ty, (int)(sb - sa) * cw, fh,
                     ui_color(UI_COLOR_HIGHLIGHT), true);
    draw_cells(w, s, first, sa, first, fg);
    draw_cells(w, s, sa, sb, first, ui_color(UI_COLOR_HIGHLIGHT_TEXT));
    draw_cells(w, s, sb, last, first, fg);
    free(stars);
    if (focused && f->blink_on) {
        int x = PAD + (int)(cell_of(real, f->ed.cur) - first) * cw;
        ui_draw_line(w, x, ty, x, ty + fh - 1, ui_color(UI_COLOR_FIELD_TEXT));
    }
}

// ---- Editing -------------------------------------------------------------------------

// After a change by the user: hand the text back, keep the cursor in view,
// show it, and tell the program if the text changed (last: the callback may
// destroy the widget).
static void done(ui_widget *w, field *f, bool changed)
{
    sync_out(w, f);
    fix_scroll(w, f);
    blink_sync(w, f, true);
    ui_widget_invalidate(w);
    if (changed)
        ui_emit(w, UI_CHANGED, NULL);
}

static void out_of_memory(void)
{
    ui__fail("ui_field", ENOMEM, "out of memory");
}

static void put(ui_widget *w, field *f, const char *utf8, bool typed)
{
    int err = typed ? ui__edit_type(&f->ed, utf8) : ui__edit_insert(&f->ed, utf8);
    if (err == ENOMEM)
        out_of_memory();
    sync_out(w, f);
    done(w, f, err == 0);
}

// ---- Clipboard ---------------------------------------------------------------------

static int paste(ui_widget *w, field *f)
{
    ui_edit *e = &f->ed;
    size_t a, b;
    ui__edit_range(e, &a, &b);
    size_t room = e->max == 0 ? SIZE_MAX : e->max - (ui__edit_len(e) - (b - a));
    char *text = ui__clip_paste_text(false, room);
    if (text == NULL)
        return -1;
    int r = 0;
    if (text[0] != '\0') {
        put(w, f, text, false);
        r = 1;
    }
    free(text);
    return r;
}

// UI_MSG_EDIT: 1 done, 0 not applicable, -1 a clipboard error (logged).
static int edit_cmd(ui_widget *w, field *f, ui_edit_cmd cmd)
{
    ui_edit *e = &f->ed;
    size_t a, b;
    ui__edit_range(e, &a, &b);
    switch (cmd) {
    case UI_EDIT_CUT:
    case UI_EDIT_COPY: {
        if (f->password || a == b)
            return 0;
        if (ui_clip_set_text(ui__edit_str(e) + a, b - a) < 0)
            return -1;
        if (cmd == UI_EDIT_COPY)
            return 1;
        bool changed = false;
        if (ui__edit_delete(e, 1, false, &changed) == ENOMEM)
            out_of_memory();
        done(w, f, changed);
        return 1;
    }
    case UI_EDIT_PASTE:
        return paste(w, f);
    case UI_EDIT_SELECT_ALL:
        ui__edit_select(e, 0, ui__edit_len(e));
        done(w, f, false);
        return 1;
    case UI_EDIT_UNDO:
    case UI_EDIT_REDO: {
        bool changed = false;
        int err = cmd == UI_EDIT_UNDO ? ui__edit_undo(e, &changed) : ui__edit_redo(e, &changed);
        if (err == ENOMEM)
            out_of_memory();
        if (!changed)
            return 0;
        done(w, f, true);
        return 1;
    }
    }
    return 0;
}

// UI_MSG_CAN_EDIT: would edit_cmd do something now?
static int can_edit(const field *f, ui_edit_cmd cmd)
{
    bool sel = ui__edit_has_selection(&f->ed);
    switch (cmd) {
    case UI_EDIT_CUT:
    case UI_EDIT_COPY:
        return sel && !f->password;
    case UI_EDIT_PASTE:
    case UI_EDIT_SELECT_ALL:
        return 1;
    case UI_EDIT_UNDO:
        return ui__edit_can_undo(&f->ed);
    case UI_EDIT_REDO:
        return ui__edit_can_redo(&f->ed);
    }
    return 0;
}

// UI_MSG_CONTEXT: the program's UI_CONTEXT callback, or the built-in menu.
static int context(ui_widget *w, field *f, const ui_context *c)
{
    if (ui_emit(w, UI_CONTEXT, (void *)c) == 1)
        return 1;
    if (!ui_widget_has_focus(w))
        ui_widget_focus(w);
    bool sel = ui__edit_has_selection(&f->ed) && !f->password;
    if (ui__clip_menu_undo(w, c, can_edit(f, UI_EDIT_UNDO), sel, sel, true) == 0)
        f->own_menu = true;
    return 1;
}

static bool key_down(ui_widget *w, field *f, const ui_key *k)
{
    ui_edit *e = &f->ed;
    int cmd = ui__undo_key(k);
    if (cmd < 0 && !(k->mods & ~(UI_MOD_SHIFT | UI_MOD_CTRL)))
        cmd = ui__clip_key(k);
    if (cmd >= 0) {
        edit_cmd(w, f, (ui_edit_cmd)cmd);
        return true;
    }
    if (k->mods & ~(UI_MOD_SHIFT | UI_MOD_CTRL))
        return false;
    bool shift = k->mods & UI_MOD_SHIFT, ctrl = k->mods & UI_MOD_CTRL;
    const char *s = ui__edit_str(e);
    size_t a, b;
    ui__edit_range(e, &a, &b);
    bool changed = false;
    switch (k->hid) {
    case HID_LEFT:
        if (!shift && !ctrl && a != b)
            ui__edit_move(e, a, false);
        else
            ui__edit_move(e, ctrl ? ui__edit_word_prev(e, e->cur) : ui__utf8_prev(s, e->cur),
                          shift);
        break;
    case HID_RIGHT:
        if (!shift && !ctrl && a != b)
            ui__edit_move(e, b, false);
        else
            ui__edit_move(e, ctrl ? ui__edit_word_next(e, e->cur) : ui__utf8_next(s, e->cur),
                          shift);
        break;
    case HID_HOME:
        ui__edit_move(e, 0, shift);
        break;
    case HID_END:
        ui__edit_move(e, ui__edit_len(e), shift);
        break;
    case HID_BACKSPACE:
    case HID_DELETE:
        if (ui__edit_delete(e, k->hid == HID_BACKSPACE ? -1 : 1, ctrl, &changed) == ENOMEM)
            out_of_memory();
        break;
    case HID_A:
        if (!ctrl || shift)
            return false;
        ui__edit_select(e, 0, ui__edit_len(e));
        break;
    case HID_ENTER:
    case HID_KP_ENTER:
        // With a program callback Enter stops here, otherwise it goes on to
        // the window's default widget.
        return k->mods == 0 && ui_emit(w, UI_ACTIVATE, NULL) > 0;
    default:
        return false;
    }
    done(w, f, changed);
    return true;
}

static bool is_printable(uint32_t ch)
{
    return ch >= 0x20 && ch != 0x7F && !(ch >= 0x80 && ch < 0xA0);
}

// The cell under pointer column x: with round, the nearest boundary (a
// cursor place), else the character under it. Past an edge, one cell beyond
// the view, so dragging scrolls a cell per motion event.
static size_t cell_at(ui_widget *w, field *f, int x, bool round)
{
    const char *s = ui__edit_str(&f->ed);
    size_t count = ui__utf8_count(s), vis = visible(w), cell;
    int cw = cell_w(w);
    if (x < PAD)
        cell = f->scroll > 0 ? f->scroll - 1 : 0;
    else if (x >= w->w - PAD)
        cell = f->scroll + vis + (round ? 1 : 0);
    else
        cell = f->scroll + (size_t)((x - PAD + (round ? cw / 2 : 0)) / cw);
    return cell > count ? count : cell;
}

static void mouse(ui_widget *w, field *f, const ui_mouse *m, bool extend)
{
    ui__edit_move(&f->ed, byte_of(ui__edit_str(&f->ed), cell_at(w, f, m->x, true)), extend);
    done(w, f, false);
}

// The word-class run (ui__edit_word_at) of the character under the pointer.
static void word_under(ui_widget *w, field *f, const ui_mouse *m, size_t *from, size_t *to)
{
    size_t i = byte_of(ui__edit_str(&f->ed), cell_at(w, f, m->x, false));
    ui__edit_word_at(&f->ed, i, from, to);
}

// A double-click: select the word under the pointer, cursor at its end.
static void mouse_double(ui_widget *w, field *f, const ui_mouse *m)
{
    word_under(w, f, m, &f->word_from, &f->word_to);
    ui__edit_select(&f->ed, f->word_from, f->word_to);
    f->by_word = true;
    done(w, f, false);
}

// A drag after a double-click: the selection grows by whole words and always
// holds the double-clicked one.
static void mouse_word_drag(ui_widget *w, field *f, const ui_mouse *m)
{
    size_t a, b;
    word_under(w, f, m, &a, &b);
    if (a < f->word_from)
        ui__edit_select(&f->ed, f->word_to, a);
    else if (b > f->word_to)
        ui__edit_select(&f->ed, f->word_from, b);
    else
        ui__edit_select(&f->ed, f->word_from, f->word_to);
    done(w, f, false);
}

static int field_proc(ui_widget *w, int msg, void *arg)
{
    field *f = sync_in(w);
    switch (msg) {
    case UI_MSG_CREATE:
        f->ed.max = DEFAULT_MAX;
        return 1;
    case UI_MSG_DESTROY:
        if (f->timer != 0)
            ui_timer_cancel(f->timer);
        f->timer = 0;
        ui__edit_free(&f->ed);
        return 1;
    case UI_MSG_FIT: {
        ui_size *s = arg;
        s->w = DEFAULT_CELLS * cell_w(w) + 2 * PAD;
        s->h = ui_font_height(w) + 2 * PAD;
        return 1;
    }
    case UI_MSG_PAINT:
        paint(w, f);
        return 1;
    case UI_MSG_SET_TEXT: {
        ui_set_text *st = arg;
        int err = ui__edit_set(&f->ed, st->text);
        if (err != 0) {
            st->error = err;
            return 1;
        }
        sync_out(w, f);
        fix_scroll(w, f);
        ui_widget_invalidate(w);
        return 1;
    }
    case UI_MSG_RESIZE:
        fix_scroll(w, f);
        break;
    case UI_MSG_FOCUS_IN:
        // By Tab (or ui_widget_focus) the whole text is selected; a click
        // that follows puts the cursor where it landed.
        ui__edit_select(&f->ed, 0, ui__edit_len(&f->ed));
        fix_scroll(w, f);
        blink_sync(w, f, true);
        return 1;
    case UI_MSG_FOCUS_OUT:
    case UI_MSG_ENABLE:
        f->dragging = false;
        f->by_word = false;
        blink_sync(w, f, false);
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_MOUSE_DOWN: {
        const ui_mouse *m = arg;
        if (m->button != UI_BUTTON_LEFT)
            return 0;
        f->dragging = true;
        f->by_word = false;
        if (m->double_click)
            mouse_double(w, f, m);
        else
            mouse(w, f, m, m->mods & UI_MOD_SHIFT);
        return 1;
    }
    case UI_MSG_MOUSE_MOVE:
        if (f->dragging && f->by_word)
            mouse_word_drag(w, f, arg);
        else if (f->dragging)
            mouse(w, f, arg, true);
        return 1;
    case UI_MSG_MOUSE_UP:
        if (((ui_mouse *)arg)->button != UI_BUTTON_LEFT)
            return 0;
        f->dragging = false;
        f->by_word = false;
        return 1;
    case UI_MSG_KEY_DOWN:
        return key_down(w, f, arg);
    case UI_MSG_CHAR: {
        const ui_key *k = arg;
        if ((k->mods & (UI_MOD_CTRL | UI_MOD_ALT | UI_MOD_SUPER)) || !is_printable(k->ch))
            return 0;
        put(w, f, k->utf8, true);
        return 1;
    }
    case UI_MSG_EDIT:
        return edit_cmd(w, f, *(ui_edit_cmd *)arg);
    case UI_MSG_CAN_EDIT:
        return can_edit(f, *(ui_edit_cmd *)arg);
    case UI_MSG_CONTEXT:
        return context(w, f, arg);
    case UI_MSG_MENU: {
        int cmd = ui__clip_menu_cmd(*(int *)arg);
        if (!f->own_menu || cmd < 0)
            break;
        f->own_menu = false;
        edit_cmd(w, f, (ui_edit_cmd)cmd);
        return 1;
    }
    case UI_MSG_MENU_CLOSED:
        f->own_menu = false;
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

ui_widget *ui_field_new(ui_widget *parent, int x, int y, int w, int h)
{
    return ui__text_widget_new("ui_field_new", parent, field_proc, x, y, w, h, "",
                               sizeof(field), UI_FOCUSABLE);
}

static field *field_of(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return NULL;
    if (w->proc != field_proc) {
        ui__fail(fn, EINVAL, "not a text field");
        return NULL;
    }
    return sync_in(w);
}

int ui_field_set_password(ui_widget *w, bool on)
{
    field *f = field_of(w, "ui_field_set_password");
    if (f == NULL)
        return -1;
    f->password = on;
    f->ed.one_word = on;
    ui__undo_clear(&f->ed.undo);   // nothing typed should linger
    ui_widget_invalidate(w);
    return 0;
}

int ui_field_set_max_length(ui_widget *w, size_t bytes)
{
    field *f = field_of(w, "ui_field_set_max_length");
    if (f == NULL)
        return -1;
    int err = ui__edit_set_max(&f->ed, bytes);
    sync_out(w, f);
    if (err != 0)
        return ui__fail("ui_field_set_max_length", err, "cutting the text: %s", strerror(err));
    fix_scroll(w, f);
    ui_widget_invalidate(w);
    return 0;
}

int ui_field_select(ui_widget *w, size_t start, size_t end)
{
    field *f = field_of(w, "ui_field_select");
    if (f == NULL)
        return -1;
    ui__edit_select(&f->ed, start, end);
    fix_scroll(w, f);
    ui_widget_invalidate(w);
    return 0;
}

int ui_field_selection(ui_widget *w, size_t *start, size_t *end)
{
    field *f = field_of(w, "ui_field_selection");
    if (f == NULL)
        return -1;
    size_t a, b;
    ui__edit_range(&f->ed, &a, &b);
    if (start != NULL)
        *start = a;
    if (end != NULL)
        *end = b;
    return 0;
}
