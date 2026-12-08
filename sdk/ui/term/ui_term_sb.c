// The terminal's scrollback (task 9.3b): a ring of rows that scrolled off the
// top of the main screen, kept compact. A row is one malloc'd record: its text
// (one UTF-8 character per column, trailing blanks of the default pen cut)
// and the runs of cells that share a pen. About 100 bytes for an 80-column
// row of plain text. Pure: no widget in sight (libvterm's types only).
//
// A combining character is dropped (the first of a cell's characters stays);
// the right half of a wide character is a NUL byte.
#include <stdlib.h>
#include <string.h>

#include "ui_term_internal.h"

typedef struct {
    uint16_t start;                 // first column of the run
    VTermColor fg, bg;
    VTermScreenCellAttrs attrs;
} run;

typedef struct {
    uint16_t cols;                  // the width it was pushed with
    uint16_t used;                  // columns stored (the rest are blank)
    uint16_t text_len;              // bytes of text
    uint16_t nruns;
    // text, then the runs (aligned: the text is padded to run's alignment)
} row;

struct ui_term_sb {
    row **rows;                     // the ring
    int cap, head, count;           // head: the oldest
    long dropped;                   // rows that left the ring, by overflow or clear
};

ui_term_sb *ui_term__sb_new(int capacity)
{
    ui_term_sb *sb = calloc(1, sizeof *sb);
    if (sb == NULL)
        return NULL;
    sb->cap = capacity < 0 ? 0 : capacity;
    if (sb->cap > 0) {
        sb->rows = calloc((size_t)sb->cap, sizeof *sb->rows);
        if (sb->rows == NULL) {
            free(sb);
            return NULL;
        }
    }
    return sb;
}

void ui_term__sb_free(ui_term_sb *sb)
{
    if (sb == NULL)
        return;
    ui_term__sb_clear(sb);
    free(sb->rows);
    free(sb);
}

void ui_term__sb_clear(ui_term_sb *sb)
{
    for (int i = 0; i < sb->count; i++)
        free(sb->rows[(sb->head + i) % sb->cap]);
    sb->dropped += sb->count;
    sb->count = 0;
    sb->head = 0;
}

int ui_term__sb_count(const ui_term_sb *sb)
{
    return sb->count;
}

long ui_term__sb_dropped(const ui_term_sb *sb)
{
    return sb->dropped;
}

static size_t runs_offset(size_t text_len)
{
    size_t a = _Alignof(run);
    return (sizeof(row) + text_len + a - 1) / a * a;
}

static const run *runs_of(const row *r)
{
    return (const run *)((const char *)r + runs_offset(r->text_len));
}

// The character at s (well formed: we wrote it); n gets its length.
static uint32_t decode(const unsigned char *s, size_t *n)
{
    if (s[0] < 0x80) {
        *n = 1;
        return s[0];
    }
    if (s[0] < 0xE0) {
        *n = 2;
        return (uint32_t)(s[0] & 0x1F) << 6 | (s[1] & 0x3F);
    }
    if (s[0] < 0xF0) {
        *n = 3;
        return (uint32_t)(s[0] & 0x0F) << 12 | (uint32_t)(s[1] & 0x3F) << 6 | (s[2] & 0x3F);
    }
    *n = 4;
    return (uint32_t)(s[0] & 0x07) << 18 | (uint32_t)(s[1] & 0x3F) << 12
           | (uint32_t)(s[2] & 0x3F) << 6 | (s[3] & 0x3F);
}

void ui_term__blank_cell(VTermScreenCell *c)
{
    memset(c, 0, sizeof *c);
    c->width = 1;
    c->fg.type = VTERM_COLOR_DEFAULT_FG;
    c->bg.type = VTERM_COLOR_DEFAULT_BG;
}

static bool same_attrs(const VTermScreenCellAttrs *a, const VTermScreenCellAttrs *b)
{
    // Field by field: the bits between them are not defined.
    return a->bold == b->bold && a->underline == b->underline && a->italic == b->italic
           && a->blink == b->blink && a->reverse == b->reverse && a->conceal == b->conceal
           && a->strike == b->strike && a->font == b->font && a->dwl == b->dwl
           && a->dhl == b->dhl && a->small == b->small && a->baseline == b->baseline;
}

// The default colors carry whatever RGB the program set as default: they are
// the same color whatever it was.
static bool same_color(const VTermColor *a, const VTermColor *b)
{
    if (a->type != b->type)
        return false;
    return (a->type & VTERM_COLOR_DEFAULT_MASK) != 0 || vterm_color_is_equal(a, b);
}

static bool same_pen(const VTermScreenCell *a, const VTermScreenCell *b)
{
    return same_color(&a->fg, &b->fg) && same_color(&a->bg, &b->bg)
           && same_attrs(&a->attrs, &b->attrs);
}

static bool is_blank(const VTermScreenCell *c)
{
    return c->chars[0] == 0 || c->chars[0] == ' ';
}

int ui_term__sb_push(ui_term_sb *sb, int cols, const VTermScreenCell *cells)
{
    if (sb->cap == 0) {
        sb->dropped++;
        return 0;
    }
    // Trailing blanks in the default pen are not stored.
    VTermScreenCell blank;
    ui_term__blank_cell(&blank);
    int used = cols;
    while (used > 0 && is_blank(&cells[used - 1]) && same_pen(&cells[used - 1], &blank))
        used--;
    size_t text_len = 0;
    int nruns = 0;
    for (int i = 0; i < used; i++) {
        char tmp[4];
        text_len += cells[i].chars[0] == (uint32_t)-1 ? 1 : ui_term__utf8(tmp, cells[i].chars[0] ? cells[i].chars[0] : ' ');
        if (i == 0 || !same_pen(&cells[i - 1], &cells[i]))
            nruns++;
    }
    row *r = malloc(runs_offset(text_len) + (size_t)nruns * sizeof(run));
    if (r == NULL)
        return -1;
    *r = (row){ .cols = (uint16_t)cols, .used = (uint16_t)used, .text_len = (uint16_t)text_len, .nruns = (uint16_t)nruns };
    char *text = (char *)(r + 1);
    run *runs = (run *)((char *)r + runs_offset(text_len));
    size_t at = 0;
    int k = -1;
    for (int i = 0; i < used; i++) {
        const VTermScreenCell *c = &cells[i];
        bool new_run = i == 0 || !same_pen(&cells[i - 1], c);
        if (c->chars[0] == (uint32_t)-1)
            text[at++] = '\0';
        else
            at += ui_term__utf8(text + at, c->chars[0] ? c->chars[0] : ' ');
        if (new_run) {
            k++;
            runs[k] = (run){ .start = (uint16_t)i, .fg = c->fg, .bg = c->bg, .attrs = c->attrs };
        }
    }
    int slot;
    if (sb->count == sb->cap) {   // the oldest goes
        free(sb->rows[sb->head]);
        slot = sb->head;
        sb->head = (sb->head + 1) % sb->cap;
        sb->dropped++;
    } else {
        slot = (sb->head + sb->count) % sb->cap;
        sb->count++;
    }
    sb->rows[slot] = r;
    return 0;
}

// The row's cells in cols columns: cut, or padded with blanks.
static void expand(const row *r, int cols, VTermScreenCell *cells)
{
    const unsigned char *text = (const unsigned char *)(r + 1);
    const run *runs = runs_of(r);
    size_t at = 0;
    int k = 0, col = 0;
    for (; col < cols && col < r->used; col++) {
        while (k + 1 < r->nruns && runs[k + 1].start <= col)
            k++;
        VTermScreenCell *c = &cells[col];
        ui_term__blank_cell(c);
        c->fg = runs[k].fg;
        c->bg = runs[k].bg;
        c->attrs = runs[k].attrs;
        if (text[at] == '\0') {   // the right half of a wide character
            c->chars[0] = (uint32_t)-1;
            at++;
            continue;
        }
        size_t n;
        c->chars[0] = decode(text + at, &n);
        at += n;
        if (col + 1 < r->used && text[at] == '\0')
            c->width = 2;
    }
    for (; col < cols; col++)
        ui_term__blank_cell(&cells[col]);
}

bool ui_term__sb_get(const ui_term_sb *sb, int n, int cols, VTermScreenCell *cells)
{
    if (n < 0 || n >= sb->count)
        return false;
    expand(sb->rows[(sb->head + n) % sb->cap], cols, cells);
    return true;
}

// Whether the row filled its whole width: it probably wrapped (libvterm's
// scrollback callbacks don't say, and a row of exactly the width is rare).
bool ui_term__sb_full(const ui_term_sb *sb, int n)
{
    if (n < 0 || n >= sb->count)
        return false;
    const row *r = sb->rows[(sb->head + n) % sb->cap];
    return r->used == r->cols;
}

// Changes the capacity; the newest rows that fit stay.
int ui_term__sb_set_capacity(ui_term_sb *sb, int capacity)
{
    capacity = capacity < 0 ? 0 : capacity;
    row **rows = capacity > 0 ? calloc((size_t)capacity, sizeof *rows) : NULL;
    if (capacity > 0 && rows == NULL)
        return -1;
    int keep = sb->count < capacity ? sb->count : capacity;
    for (int i = 0; i < sb->count; i++) {
        row *r = sb->rows[(sb->head + i) % sb->cap];
        if (i >= sb->count - keep)
            rows[i - (sb->count - keep)] = r;
        else
            free(r);
    }
    sb->dropped += sb->count - keep;
    free(sb->rows);
    sb->rows = rows;
    sb->cap = capacity;
    sb->head = 0;
    sb->count = keep;
    return 0;
}

bool ui_term__sb_pop(ui_term_sb *sb, int cols, VTermScreenCell *cells)
{
    if (sb->count == 0)
        return false;
    int slot = (sb->head + sb->count - 1) % sb->cap;
    expand(sb->rows[slot], cols, cells);
    free(sb->rows[slot]);
    sb->rows[slot] = NULL;
    sb->count--;
    return true;
}
