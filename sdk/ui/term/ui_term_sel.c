// The terminal's selection (task 9.3b): the model (two ends, reading order),
// word bounds and the text of the selected cells. Pure: rows come through a
// callback, so the screen and the scrollback look the same. Adapted from the
// graphics card's terminal (fortuna-graphics-card src/terminal/selection.c,
// same author and license): the same word classes and the same copied text.
#include <stdlib.h>
#include <string.h>

#include "ui_term_internal.h"

static bool before(ui_term_pos a, ui_term_pos b)
{
    return a.line < b.line || (a.line == b.line && a.col < b.col);
}

static bool same(ui_term_pos a, ui_term_pos b)
{
    return a.line == b.line && a.col == b.col;
}

// ---- The model -------------------------------------------------------------------

void ui_term__sel_clear(ui_term_sel *s)
{
    *s = (ui_term_sel){ 0 };
}

void ui_term__sel_start(ui_term_sel *s, ui_term_pos at)
{
    *s = (ui_term_sel){ .held = true, .a = at, .b = at };
}

void ui_term__sel_drag(ui_term_sel *s, ui_term_pos to)
{
    s->b = to;
    s->active = !same(s->a, s->b);
}

void ui_term__sel_start_word(ui_term_sel *s, ui_term_pos lo, ui_term_pos hi)
{
    *s = (ui_term_sel){ .active = true, .held = true, .words = true, .a = lo, .b = hi,
                        .w0 = lo, .w1 = hi };
}

void ui_term__sel_drag_word(ui_term_sel *s, ui_term_pos lo, ui_term_pos hi)
{
    if (before(lo, s->w0)) {   // above the first word: it is the far end
        s->a = s->w1;
        s->b = lo;
    } else {
        s->a = s->w0;
        s->b = hi;
    }
}

void ui_term__sel_all(ui_term_sel *s, long first, long last, int cols)
{
    *s = (ui_term_sel){ .active = true, .a = { first, 0 }, .b = { last, cols - 1 } };
}

bool ui_term__sel_range(const ui_term_sel *s, ui_term_pos *lo, ui_term_pos *hi)
{
    if (!s->active)
        return false;
    *lo = before(s->b, s->a) ? s->b : s->a;
    *hi = before(s->b, s->a) ? s->a : s->b;
    return true;
}

bool ui_term__sel_has(const ui_term_sel *s, long line, int col)
{
    ui_term_pos lo, hi, p = { line, col };
    return ui_term__sel_range(s, &lo, &hi) && !before(p, lo) && !before(hi, p);
}

bool ui_term__sel_touches(const ui_term_sel *s, long line0, long line1)
{
    ui_term_pos lo, hi;
    return ui_term__sel_range(s, &lo, &hi) && lo.line < line1 && hi.line >= line0;
}

// ---- Words -----------------------------------------------------------------------

enum { CLASS_WORD = 1, CLASS_BLANK, CLASS_OTHER };

static int class_of(const VTermScreenCell *c)
{
    uint32_t ch = c->chars[0];
    if (ch == 0 || ch == ' ')
        return CLASS_BLANK;
    if (ch >= 0x80 || (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'z')
        || (ch >= 'A' && ch <= 'Z') || strchr("_-./~:@+%#=?&", (int)ch) != NULL)
        return CLASS_WORD;
    return CLASS_OTHER;
}

static bool right_half(const VTermScreenCell *c)
{
    return c->chars[0] == (uint32_t)-1;
}

void ui_term__word_bounds(const VTermScreenCell *cells, int cols, int col, int *lo, int *hi)
{
    if (col > 0 && right_half(&cells[col]))
        col--;
    int cls = class_of(&cells[col]);
    int a = col, b = col;
    while (a > 0 && class_of(&cells[a - 1] ) == cls)
        a--;
    // A wide character's right half has the class of its left half.
    while (b + 1 < cols && (class_of(&cells[b + 1]) == cls || right_half(&cells[b + 1])))
        b++;
    if (right_half(&cells[a]) && a > 0)
        a--;
    *lo = a;
    *hi = b;
}

// ---- The text --------------------------------------------------------------------

typedef struct {
    char *s;
    size_t len, cap;
    bool failed;
} strbuf;

static void put_bytes(strbuf *b, const char *p, size_t n)
{
    if (b->failed)
        return;
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 256;
        while (cap < b->len + n + 1)
            cap *= 2;
        char *s = realloc(b->s, cap);
        if (s == NULL) {
            b->failed = true;
            return;
        }
        b->s = s;
        b->cap = cap;
    }
    memcpy(b->s + b->len, p, n);
    b->len += n;
    b->s[b->len] = '\0';
}

size_t ui_term__utf8(char *out, uint32_t ch)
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

static bool blank_cell(const VTermScreenCell *c)
{
    return c->chars[0] == 0 || c->chars[0] == ' ';
}

// Columns first..last of a row; trailing blanks dropped unless the text goes on
// in the next row (wrapped: they are part of it).
static void put_row(strbuf *b, const VTermScreenCell *cells, int first, int last, bool trim)
{
    if (first > 0 && right_half(&cells[first]))
        first--;   // a wide character selected by its right half comes whole
    while (trim && last >= first && blank_cell(&cells[last]))
        last--;
    for (int col = first; col <= last; col++) {
        const VTermScreenCell *c = &cells[col];
        if (right_half(c))
            continue;
        char tmp[4];
        if (c->chars[0] == 0) {
            put_bytes(b, " ", 1);
            continue;
        }
        for (int i = 0; i < VTERM_MAX_CHARS_PER_CELL && c->chars[i] != 0; i++)
            put_bytes(b, tmp, ui_term__utf8(tmp, c->chars[i]));
    }
}

char *ui_term__sel_text(const ui_term_sel *s, int cols, const ui_term_rows *src, void *ctx)
{
    ui_term_pos lo, hi;
    if (!ui_term__sel_range(s, &lo, &hi))
        return strdup("");
    VTermScreenCell *cells = malloc((size_t)cols * sizeof *cells);
    if (cells == NULL)
        return NULL;
    strbuf b = { 0 };
    for (long line = lo.line; line <= hi.line; line++) {
        src->row(ctx, line, cells);
        int first = line == lo.line ? lo.col : 0;
        int last = line == hi.line ? hi.col : cols - 1;
        if (line > lo.line && !src->continued(ctx, line))
            put_bytes(&b, "\n", 1);
        put_row(&b, cells, first, last, line == hi.line || !src->continued(ctx, line + 1));
    }
    free(cells);
    if (b.failed) {
        free(b.s);
        return NULL;
    }
    return b.s != NULL ? b.s : strdup("");
}
