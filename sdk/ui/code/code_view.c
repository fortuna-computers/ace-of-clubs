// The code editor's keys, mouse and clipboard (9.2.19a2): what the user does,
// mapped to the buffer (code_buf.c) and the view's state (ui_code.c). Every
// action ends in user_done, which tells the program: UI_CHANGED after an
// edit, UI_CODE_CURSOR after the cursor or selection moved.
#include "code_internal.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HID_A 0x04
#define HID_F 0x09
#define HID_H 0x0B
#define HID_Y 0x1C
#define HID_Z 0x1D
#define HID_ENTER 0x28
#define HID_BACKSPACE 0x2A
#define HID_TAB 0x2B
#define HID_LBRACKET 0x2F
#define HID_RBRACKET 0x30
#define HID_SLASH 0x38
#define HID_F3 0x3C
#define HID_HOME 0x4A
#define HID_PAGEUP 0x4B
#define HID_DELETE 0x4C
#define HID_END 0x4D
#define HID_PAGEDOWN 0x4E
#define HID_RIGHT 0x4F
#define HID_LEFT 0x50
#define HID_DOWN 0x51
#define HID_UP 0x52
#define HID_KP_ENTER 0x58

// Lay out, scroll and repaint after a user action, then tell the program
// (last: a callback may destroy the widget).
static void user_done(ui_widget *w, code_view *v, const code_snap *s, bool changed,
                      bool vertical)
{
    if (!vertical)
        v->goal = -1;
    bool moved = code__finish(w, v, s);
    if (changed)
        ui_emit(w, UI_CHANGED, NULL);
    if (moved || changed)
        ui_emit(w, UI_CODE_CURSOR, NULL);
}

static ui_code_pos line_end(const code_view *v, int n)
{
    size_t len;
    code_buf_line(v->buf, n, &len);
    return (ui_code_pos){ n, (int)len };
}

static ui_code_pos text_end(const code_view *v)
{
    return line_end(v, code_buf_lines(v->buf) - 1);
}

// Bytes of leading blanks (spaces and tabs) of line n.
static int indent_of(const code_view *v, int n)
{
    const char *s = code_buf_line(v->buf, n, NULL);
    int i = 0;
    while (s != NULL && (s[i] == ' ' || s[i] == '\t'))
        i++;
    return i;
}

// Replace the selection (or insert at the cursor) with s, as the user.
static void put(ui_widget *w, code_view *v, const char *s, int kind)
{
    code_snap snap;
    code__snap(v, &snap);
    ui_code_pos a, b;
    code__sel(v, &a, &b);
    bool ok = code__replace(v, a, b, s, kind) == 0;
    user_done(w, v, &snap, ok, false);
}

// Delete [a, b) as the user (nothing when empty).
static void erase(ui_widget *w, code_view *v, ui_code_pos a, ui_code_pos b, int kind)
{
    code_snap snap;
    code__snap(v, &snap);
    bool ok = code_buf_cmp(a, b) < 0 && code__replace(v, a, b, "", kind) == 0;
    user_done(w, v, &snap, ok, false);
}

// ---- Selected text and the clipboard -------------------------------------------------

// The text of [a, b), malloc'd; NULL: out of memory.
static char *range_text(const code_view *v, ui_code_pos a, ui_code_pos b, size_t *out_len)
{
    size_t total = 0;
    for (int l = a.line; l <= b.line; l++) {
        size_t len;
        code_buf_line(v->buf, l, &len);
        total += len + 1;
    }
    char *t = malloc(total + 1), *d = t;
    if (t == NULL)
        return NULL;
    for (int l = a.line; l <= b.line; l++) {
        size_t len;
        const char *s = code_buf_line(v->buf, l, &len);
        size_t from = l == a.line ? (size_t)a.col : 0, to = l == b.line ? (size_t)b.col : len;
        memcpy(d, s + from, to - from);
        d += to - from;
        if (l < b.line)
            *d++ = '\n';
    }
    *d = '\0';
    *out_len = (size_t)(d - t);
    return t;
}

int code__edit_cmd(ui_widget *w, code_view *v, ui_edit_cmd cmd)
{
    ui_code_pos a, b;
    bool sel = code__sel(v, &a, &b);
    switch (cmd) {
    case UI_EDIT_CUT:
    case UI_EDIT_COPY: {
        if (!sel || (cmd == UI_EDIT_CUT && v->readonly))
            return 0;
        size_t len;
        char *t = range_text(v, a, b, &len);
        if (t == NULL) {
            code__out_of_memory();
            return -1;
        }
        int r = ui_clip_set_text(t, len);
        free(t);
        if (r < 0)
            return -1;
        if (cmd == UI_EDIT_CUT) {
            code_buf_break_run(v->buf);
            erase(w, v, a, b, CODE_EDIT_BLOCK);
        }
        return 1;
    }
    case UI_EDIT_PASTE: {
        if (v->readonly)
            return 0;
        char *t = ui__clip_paste_text(true, SIZE_MAX);
        if (t == NULL)
            return -1;
        int r = 0;
        if (t[0] != '\0') {
            code_buf_break_run(v->buf);
            put(w, v, t, CODE_EDIT_BLOCK);
            r = 1;
        }
        free(t);
        return r;
    }
    case UI_EDIT_SELECT_ALL: {
        code_snap snap;
        code__snap(v, &snap);
        v->anchor = (ui_code_pos){ 0, 0 };
        v->cur = text_end(v);
        code_buf_break_run(v->buf);
        user_done(w, v, &snap, false, false);
        return 1;
    }
    case UI_EDIT_UNDO:
    case UI_EDIT_REDO:
        return 0;   // the code editor has its own undo keys
    }
    return 0;
}

int code__context(ui_widget *w, code_view *v, const ui_context *c)
{
    if (ui_emit(w, UI_CONTEXT, (void *)c) == 1)
        return 1;
    if (!ui_widget_has_focus(w))
        ui_widget_focus(w);
    ui_code_pos a, b;
    bool sel = code__sel(v, &a, &b);
    if (ui__clip_menu(w, c, sel && !v->readonly, sel, !v->readonly) == 0)
        v->own_menu = true;
    return 1;
}

// ---- Editing keys --------------------------------------------------------------------

static void key_backspace(ui_widget *w, code_view *v, bool ctrl)
{
    ui_code_pos a, b;
    if (code__sel(v, &a, &b)) {
        erase(w, v, a, b, CODE_EDIT_DELETE);
        return;
    }
    ui_code_pos p = v->cur, from = code_buf_prev(v->buf, p);
    if (ctrl) {
        from = code_buf_word_prev(v->buf, p);
    } else if (v->spaces && p.col > 0) {
        // Inside the leading spaces: back to the previous tab stop.
        const char *s = code_buf_line(v->buf, p.line, NULL);
        int i = 0;
        while (i < p.col && s[i] == ' ')
            i++;
        if (i == p.col)
            from = (ui_code_pos){ p.line, (p.col - 1) / v->tab_w * v->tab_w };
    }
    erase(w, v, from, p, CODE_EDIT_DELETE);
}

static void key_delete(ui_widget *w, code_view *v, bool ctrl)
{
    ui_code_pos a, b;
    if (code__sel(v, &a, &b))
        erase(w, v, a, b, CODE_EDIT_DELETE);
    else
        erase(w, v, v->cur,
              ctrl ? code_buf_word_next(v->buf, v->cur) : code_buf_next(v->buf, v->cur),
              CODE_EDIT_DELETE);
}

// Enter: a line break and the line's leading blanks (up to the cursor).
static void key_enter(ui_widget *w, code_view *v)
{
    ui_code_pos a, b;
    code__sel(v, &a, &b);
    int ind = v->auto_indent ? indent_of(v, a.line) : 0;
    ind = ind < a.col ? ind : a.col;
    char *s = malloc((size_t)ind + 2);
    if (s == NULL) {
        code__out_of_memory();
        return;
    }
    s[0] = '\n';
    memcpy(s + 1, code_buf_line(v->buf, a.line, NULL), (size_t)ind);
    s[ind + 1] = '\0';
    put(w, v, s, CODE_EDIT_TYPE);
    free(s);
}

// The lines a multi-line selection covers (its last line not when the
// selection ends at its column 0). false: no multi-line selection.
static bool sel_lines(const code_view *v, int *first, int *last)
{
    ui_code_pos a, b;
    code__sel(v, &a, &b);
    *first = a.line;
    *last = b.line > a.line && b.col == 0 ? b.line - 1 : b.line;
    return a.line != b.line;
}

// The cursor and anchor shift by delta bytes where on line l past column 0
// (an end at column 0 keeps the whole line selected), never below 0.
static void shift_ends(code_view *v, int l, int delta)
{
    ui_code_pos *ps[] = { &v->cur, &v->anchor };
    for (int i = 0; i < 2; i++) {
        if (ps[i]->line != l || ps[i]->col == 0)
            continue;
        ps[i]->col += delta;
        if (ps[i]->col < 0)
            ps[i]->col = 0;
    }
}

// Indent (dir 1: one tab or tab-width spaces before each non-empty line) or
// outdent (dir -1: one tab, or up to tab-width leading spaces) lines
// first..last, as one undo step.
static void indent_lines(ui_widget *w, code_view *v, int first, int last, int dir)
{
    code_snap snap;
    code__snap(v, &snap);
    char unit[17];
    int ulen = v->spaces ? v->tab_w : 1;
    memset(unit, v->spaces ? ' ' : '\t', (size_t)ulen);
    unit[ulen] = '\0';
    bool changed = false;
    code_buf_break_run(v->buf);
    code_buf_group_begin(v->buf);
    for (int l = first; l <= last; l++) {
        size_t len;
        const char *s = code_buf_line(v->buf, l, &len);
        int n = 0;
        if (dir > 0 && len > 0)
            n = ulen;
        else if (dir < 0 && s[0] == '\t')
            n = 1;
        else if (dir < 0)
            while (n < v->tab_w && s[n] == ' ')
                n++;
        if (n == 0)
            continue;
        ui_code_pos at = { l, 0 }, to = { l, dir > 0 ? 0 : n };
        if (code_buf_replace(v->buf, at, to, dir > 0 ? unit : "", CODE_EDIT_BLOCK, NULL) != 0) {
            code__out_of_memory();
            break;
        }
        changed = true;
        shift_ends(v, l, dir * n);
    }
    code_buf_group_end(v->buf);
    code_buf_break_run(v->buf);
    user_done(w, v, &snap, changed, false);
}

static void key_tab(ui_widget *w, code_view *v, bool shift)
{
    int first, last;
    bool multi = sel_lines(v, &first, &last);
    if (shift) {
        indent_lines(w, v, first, last, -1);
        return;
    }
    if (multi) {
        indent_lines(w, v, first, last, 1);
        return;
    }
    if (!v->spaces) {
        put(w, v, "\t", CODE_EDIT_TYPE);
        return;
    }
    ui_code_pos a, b;
    code__sel(v, &a, &b);
    int cell = code__cell_of(v, a.line, a.col), n = v->tab_w - cell % v->tab_w;
    char sp[17];
    memset(sp, ' ', (size_t)n);
    sp[n] = '\0';
    put(w, v, sp, CODE_EDIT_TYPE);
}

// ---- Moving keys ---------------------------------------------------------------------

// dr rows up or down (folded lines are one row) at the goal cell (taken from
// the cursor when none).
static ui_code_pos vmove(code_view *v, int dr)
{
    if (v->goal < 0)
        v->goal = code__cell_of(v, v->cur.line, v->cur.col);
    int r = code__row_of(v, v->cur.line) + dr, n = code__rows(v);
    int l = code__line_of(v, r < 0 ? 0 : r >= n ? n - 1 : r);
    return (ui_code_pos){ l, code__col_at(v, l, v->goal, true) };
}

// Home: to the first non-blank, or, when already there, column 0.
static ui_code_pos smart_home(const code_view *v)
{
    int ind = indent_of(v, v->cur.line);
    return (ui_code_pos){ v->cur.line, v->cur.col == ind ? 0 : ind };
}

// The cursor goes to p (Shift: the selection extends) as the user.
static void move_to(ui_widget *w, code_view *v, const code_snap *snap, ui_code_pos p,
                    bool extend, bool vertical)
{
    v->cur = p;
    if (!extend)
        v->anchor = p;
    code_buf_break_run(v->buf);
    user_done(w, v, snap, false, vertical);
}

static bool user_undo(ui_widget *w, code_view *v, bool redo)
{
    if (code__undo(w, v, redo) == 1) {
        ui_emit(w, UI_CHANGED, NULL);
        ui_emit(w, UI_CODE_CURSOR, NULL);
    }
    return true;
}

static bool user_find(ui_widget *w, code_view *v, bool backward)
{
    code_snap snap;
    code__snap(v, &snap);
    if (code__find(w, v, true, backward) == 1
        && (code_buf_cmp(snap.cur, v->cur) != 0 || code_buf_cmp(snap.anchor, v->anchor) != 0))
        ui_emit(w, UI_CODE_CURSOR, NULL);
    return true;
}

// ---- Toggle comment -------------------------------------------------------------------

// Where the text after the blanks starts in line l, or -1 when it is blank.
static int first_text(const code_view *v, int l)
{
    size_t len;
    const char *s = code_buf_line(v->buf, l, &len);
    size_t i = 0;
    while (i < len && (s[i] == ' ' || s[i] == '\t'))
        i++;
    return i < len ? (int)i : -1;
}

// A position on line l past column c moves by delta (at c too for an insert).
static void shift_at(ui_code_pos *p, int l, int c, int delta)
{
    if (p->line != l)
        return;
    if (delta > 0 ? p->col >= c : p->col > c)
        p->col = delta > 0 || p->col + delta > c ? p->col + delta : c;
}

int code__toggle_comment(ui_widget *w, code_view *v)
{
    const code_lang *lang = code_syn_lang(v->syn);
    if (lang == NULL || lang->line_comment == NULL)
        return 0;
    char marker[8];
    snprintf(marker, sizeof marker, "%s", lang->line_comment);
    size_t mlen = strlen(marker), tlen = mlen;
    while (tlen > 0 && marker[tlen - 1] == ' ')
        tlen--;
    int first, last;
    ui_code_pos a, b;
    code__sel(v, &a, &b);
    first = a.line;
    last = b.line > a.line && b.col == 0 ? b.line - 1 : b.line;
    bool all = true, any = false;
    int indent = -1;
    for (int l = first; l <= last; l++) {
        int c = first_text(v, l);
        if (c < 0)
            continue;
        size_t len;
        const char *s = code_buf_line(v->buf, l, &len);
        any = true;
        if (strncmp(s + c, marker, tlen) != 0)
            all = false;
        if (indent < 0 || c < indent)
            indent = c;
    }
    if (!any)
        return 0;
    code_snap snap;
    code__snap(v, &snap);
    code_buf_break_run(v->buf);
    code_buf_group_begin(v->buf);
    int rc = 1;
    for (int l = first; l <= last && rc > 0; l++) {
        int c = first_text(v, l);
        if (c < 0)
            continue;
        size_t len;
        const char *s = code_buf_line(v->buf, l, &len);
        int at = all ? c : indent, delta;
        int r;
        if (all) {
            int rm = (int)tlen + (c + (int)tlen < (int)len && s[c + tlen] == ' ' ? 1 : 0);
            r = code_buf_replace(v->buf, (ui_code_pos){ l, at }, (ui_code_pos){ l, at + rm }, "",
                                 CODE_EDIT_BLOCK, NULL);
            delta = -rm;
        } else {
            r = code_buf_replace(v->buf, (ui_code_pos){ l, at }, (ui_code_pos){ l, at }, marker,
                                 CODE_EDIT_BLOCK, NULL);
            delta = (int)mlen;
        }
        if (r != 0) {
            code__out_of_memory();
            rc = -1;
            break;
        }
        shift_at(&v->cur, l, at, delta);
        shift_at(&v->anchor, l, at, delta);
    }
    code_buf_group_end(v->buf);
    code_buf_break_run(v->buf);
    v->goal = -1;
    code__finish(w, v, &snap);
    return rc;
}

// Ctrl+Enter: UI_ACTIVATE when the program listens, else it bubbles.
static bool activate(ui_widget *w)
{
    return ui_emit(w, UI_ACTIVATE, NULL) > 0;
}

bool code__key_down(ui_widget *w, code_view *v, const ui_key *k)
{
    if (v->vh != NULL) {
        if (code__vi_key(w, v, k))
            return true;
        // vi has no use for it: insert mode keeps the widget's own keys (arrows,
        // Home, End, Page keys, clipboard); the other modes only the fold keys.
        bool fold = (k->hid == HID_LBRACKET || k->hid == HID_RBRACKET)
                    && k->mods == (UI_MOD_CTRL | UI_MOD_SHIFT);
        if (!code__vi_insertish(v) && !fold)
            return false;
    }
    if (k->mods & ~(UI_MOD_SHIFT | UI_MOD_CTRL))
        return false;
    bool shift = k->mods & UI_MOD_SHIFT, ctrl = k->mods & UI_MOD_CTRL;
    int cmd = ui__clip_key(k);
    if (cmd >= 0) {
        code__edit_cmd(w, v, (ui_edit_cmd)cmd);
        return true;
    }
    code_snap snap;
    code__snap(v, &snap);
    ui_code_pos a, b;
    bool sel = code__sel(v, &a, &b);
    int page = code__vis_rows(w, v) - 1 > 0 ? code__vis_rows(w, v) - 1 : 1;
    switch (k->hid) {
    case HID_LEFT:
        if (!shift && !ctrl && sel)
            move_to(w, v, &snap, a, false, false);
        else
            move_to(w, v, &snap,
                    ctrl ? code_buf_word_prev(v->buf, v->cur) : code_buf_prev(v->buf, v->cur),
                    shift, false);
        return true;
    case HID_RIGHT:
        if (!shift && !ctrl && sel)
            move_to(w, v, &snap, b, false, false);
        else
            move_to(w, v, &snap,
                    ctrl ? code_buf_word_next(v->buf, v->cur) : code_buf_next(v->buf, v->cur),
                    shift, false);
        return true;
    case HID_UP:
    case HID_DOWN:
        if (ctrl)
            return false;
        move_to(w, v, &snap, vmove(v, k->hid == HID_UP ? -1 : 1), shift, true);
        return true;
    case HID_PAGEUP:
    case HID_PAGEDOWN: {
        if (ctrl)
            return false;
        int dir = k->hid == HID_PAGEUP ? -1 : 1;
        ui_code_pos p = vmove(v, dir * page);
        code__set_top(w, v, v->top + dir * page);
        move_to(w, v, &snap, p, shift, true);
        return true;
    }
    case HID_HOME:
        move_to(w, v, &snap, ctrl ? (ui_code_pos){ 0, 0 } : smart_home(v), shift, false);
        return true;
    case HID_END:
        move_to(w, v, &snap, ctrl ? text_end(v) : line_end(v, v->cur.line), shift, false);
        return true;
    case HID_BACKSPACE:
    case HID_DELETE:
        if (shift || v->readonly)
            return false;
        if (k->hid == HID_BACKSPACE)
            key_backspace(w, v, ctrl);
        else
            key_delete(w, v, ctrl);
        return true;
    case HID_A:
        if (!ctrl || shift)
            return false;
        code__edit_cmd(w, v, UI_EDIT_SELECT_ALL);
        return true;
    case HID_Z:
        if (!ctrl || v->readonly)
            return false;
        return user_undo(w, v, shift);
    case HID_Y:
        if (!ctrl || shift || v->readonly)
            return false;
        return user_undo(w, v, true);
    case HID_F:
    case HID_H:
        if (!ctrl || shift)
            return false;
        ui_emit(w, k->hid == HID_F ? UI_CODE_FIND : UI_CODE_REPLACE, NULL);
        return true;
    case HID_SLASH:
        if (!ctrl || shift || v->readonly)
            return false;
        if (code__toggle_comment(w, v) == 1) {
            ui_emit(w, UI_CHANGED, NULL);
            ui_emit(w, UI_CODE_CURSOR, NULL);
        }
        return true;
    case HID_LBRACKET:
    case HID_RBRACKET:
        if (!ctrl || !shift)
            return false;
        code__fold_cursor(w, v, k->hid == HID_LBRACKET);
        return true;
    case HID_F3:
        if (ctrl)
            return false;
        return user_find(w, v, shift);
    case HID_ENTER:
    case HID_KP_ENTER:
        if (ctrl)
            return activate(w);
        if (v->readonly || shift)
            return false;
        key_enter(w, v);
        return true;
    case HID_TAB:
        if (ctrl || v->readonly)
            return false;
        key_tab(w, v, shift);
        return true;
    }
    return false;
}

static bool is_printable(uint32_t ch)
{
    return ch >= 0x20 && ch != 0x7F && !(ch >= 0x80 && ch < 0xA0);
}

bool code__char(ui_widget *w, code_view *v, const ui_key *k)
{
    if (v->vh != NULL)   // vi took every character in KEY_DOWN
        return false;
    if (v->readonly || (k->mods & (UI_MOD_CTRL | UI_MOD_ALT | UI_MOD_SUPER))
        || !is_printable(k->ch))
        return false;
    put(w, v, k->utf8, CODE_EDIT_TYPE);
    return true;
}

// ---- Mouse ---------------------------------------------------------------------------

// The row under the pointer, unclamped: one beyond the view past the top or
// bottom edge (so a drag scrolls a step per motion event).
static int hit_row(ui_widget *w, const code_view *v, const ui_mouse *m)
{
    if (m->y < CODE_PAD)
        return v->top - 1;
    if (m->y >= code__text_bottom(w, v))
        return v->top + code__vis_rows(w, v);
    return v->top + (m->y - CODE_PAD) / ui_font_height(w);
}

// The line under the pointer, clamped to the text.
static int hit_line(ui_widget *w, const code_view *v, const ui_mouse *m)
{
    int row = hit_row(w, v, m);
    return code__line_of(v, row < 0 ? 0 : row >= code__rows(v) ? code__rows(v) - 1 : row);
}

// The place under the pointer: with round, the nearest boundary (a cursor
// place), else the code point under it. Past a side edge: one cell beyond;
// above the text its start, below it its end.
static ui_code_pos hit(ui_widget *w, const code_view *v, const ui_mouse *m, bool round)
{
    int row = hit_row(w, v, m), cw = code__cell_w(w), tx = code__text_x(w, v);
    if (row < 0)
        return (ui_code_pos){ 0, 0 };
    if (row >= code__rows(v))
        return text_end(v);
    int line = code__line_of(v, row), cell;
    if (m->x < tx)
        cell = v->left > 0 ? v->left - 1 : 0;
    else if (m->x >= code__text_right(w, v))
        cell = v->left + code__vis_cells(w, v) + (round ? 1 : 0);
    else
        cell = v->left + (m->x - tx + (round ? cw / 2 : 0)) / cw;
    return (ui_code_pos){ line, code__col_at(v, line, cell, round) };
}

// Lines a..b (any order), whole, the cursor at the far end from `from`.
static void select_lines(code_view *v, int from, int to)
{
    int n = code_buf_lines(v->buf);
    int lo = from < to ? from : to, hi = from < to ? to : from;
    ui_code_pos start = { lo, 0 }, end = hi + 1 < n ? (ui_code_pos){ hi + 1, 0 } : line_end(v, hi);
    v->anchor = to < from ? end : start;
    v->cur = to < from ? start : end;
}

static void select_words(code_view *v, ui_code_pos from, ui_code_pos to)
{
    if (code_buf_cmp(from, v->word_from) < 0) {
        v->anchor = v->word_to;
        v->cur = from;
    } else if (code_buf_cmp(to, v->word_to) > 0) {
        v->anchor = v->word_from;
        v->cur = to;
    } else {
        v->anchor = v->word_from;
        v->cur = v->word_to;
    }
}

// vi mode, outside insert: a click puts the cursor on the character, a
// double click selects the word (visual), a drag selects (visual). True when
// the click was taken.
static bool vi_mouse_down(ui_widget *w, code_view *v, const ui_mouse *m, bool gutter)
{
    if (code__vi_insertish(v))
        return false;
    if (code__vi_is_cmdline(v)) {   // the line is being typed
        v->dragging = false;
        return true;
    }
    ui_code_pos p = gutter ? (ui_code_pos){ hit_line(w, v, m), 0 } : hit(w, v, m, false);
    p = code__vi_clamp(v, p);
    if (m->double_click && !gutter) {
        ui_code_pos from, to;
        code_buf_word_at(v->buf, p, &from, &to);
        v->anchor = from;
        v->cur = code_buf_cmp(from, to) < 0 ? code_buf_prev(v->buf, to) : from;
        code__vi_enter(v, true);
        v->dragging = false;
        return true;
    }
    code__vi_enter(v, false);
    v->cur = v->anchor = p;
    return true;
}

// A drag in vi mode: the first move away from the click starts visual mode.
static bool vi_mouse_move(ui_widget *w, code_view *v, const ui_mouse *m)
{
    if (code__vi_insertish(v))
        return false;
    ui_code_pos p = code__vi_clamp(v, hit(w, v, m, false));
    if (!code__vi_is_visual(v)) {
        if (code_buf_cmp(p, v->cur) == 0)
            return true;
        code__vi_enter(v, true);
    }
    v->cur = p;
    return true;
}

void code__mouse_down(ui_widget *w, code_view *v, const ui_mouse *m)
{
    code_snap snap;
    code__snap(v, &snap);
    v->dragging = true;
    v->by_word = v->by_line = false;
    bool gutter = code__gutter_on(v) && m->x < code__text_x(w, v) - code__cell_w(w) / 2;
    int fx = code__fold_x(w, v);
    if (gutter && fx >= 0 && m->x >= fx && m->x < fx + CODE_FOLD_W && m->y >= CODE_PAD
        && m->y < code__text_bottom(w, v)) {
        code__fold_sync(v);
        if (code__fold_toggle(w, v, hit_line(w, v, m))) {
            v->dragging = false;
            return;
        }
    }
    if (v->vh != NULL && vi_mouse_down(w, v, m, gutter)) {
        // taken
    } else if (gutter) {
        v->by_line = true;
        v->line_from = hit_line(w, v, m);
        select_lines(v, v->line_from, v->line_from);
    } else if (m->double_click) {
        v->by_word = true;
        code_buf_word_at(v->buf, hit(w, v, m, false), &v->word_from, &v->word_to);
        v->anchor = v->word_from;
        v->cur = v->word_to;
    } else {
        v->cur = hit(w, v, m, true);
        if (!(m->mods & UI_MOD_SHIFT))
            v->anchor = v->cur;
    }
    code_buf_break_run(v->buf);
    user_done(w, v, &snap, false, false);
    code__vi_status_sync(w, v);
}

void code__mouse_move(ui_widget *w, code_view *v, const ui_mouse *m)
{
    if (!v->dragging)
        return;
    code_snap snap;
    code__snap(v, &snap);
    if (v->vh != NULL && vi_mouse_move(w, v, m)) {
        // taken
    } else if (v->by_line) {
        select_lines(v, v->line_from, hit_line(w, v, m));
    } else if (v->by_word) {
        ui_code_pos from, to;
        code_buf_word_at(v->buf, hit(w, v, m, false), &from, &to);
        select_words(v, from, to);
    } else {
        v->cur = hit(w, v, m, true);
    }
    user_done(w, v, &snap, false, false);
    code__vi_status_sync(w, v);
}
