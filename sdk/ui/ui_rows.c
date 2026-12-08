// The text area's layout (task 9.2.11): a string cut into rows, with no
// widgets and no drawing, so the host tests need no backend. One code point
// is one cell; a '\t' goes to the next multiple of 8 cells from the row's
// start. Byte offsets always sit on code point starts.
#include "ui_internal.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define TAB_CELLS 8

static int add_row(ui_rows *r, size_t start)
{
    if (r->n == r->cap) {
        int cap = r->cap == 0 ? 16 : r->cap * 2;
        size_t *v = realloc(r->start, (size_t)cap * sizeof *v);
        if (v == NULL)
            return ENOMEM;
        r->start = v;
        r->cap = cap;
    }
    r->start[r->n++] = start;
    return 0;
}

static int width_at(char c, int col)
{
    return c == '\t' ? TAB_CELLS - col % TAB_CELLS : 1;
}

// Cells of s[from, to) laid out from column 0.
static int cells_between(const char *s, size_t from, size_t to)
{
    int col = 0;
    for (size_t i = from; i < to; i = ui__utf8_next(s, i))
        col += width_at(s[i], col);
    return col;
}

int ui__rows_layout(ui_rows *r, const char *s, int cells, bool wrap)
{
    r->n = 0;
    r->widest = 0;
    int err = add_row(r, 0);
    size_t i = 0, rs = 0, brk = 0;   // brk: just after the row's last space (0: none)
    int col = 0;
    while (err == 0 && s[i] != '\0') {
        if (s[i] == '\n') {
            if (col > r->widest)
                r->widest = col;
            i++;
            rs = i;
            brk = 0;
            col = 0;
            err = add_row(r, i);
            continue;
        }
        int wd = width_at(s[i], col);
        if (wrap && s[i] != ' ' && i > rs && col + wd > cells) {
            // Break after the last space, or cut the word here.
            size_t at = brk > rs ? brk : i;
            if (col > r->widest)
                r->widest = col;
            err = add_row(r, at);
            rs = at;
            brk = 0;
            col = cells_between(s, rs, i);
            continue;
        }
        col += wd;
        size_t next = ui__utf8_next(s, i);
        if (s[i] == ' ' || s[i] == '\t')
            brk = next;
        i = next;
    }
    if (col > r->widest)
        r->widest = col;
    return err;
}

void ui__rows_free(ui_rows *r)
{
    free(r->start);
    memset(r, 0, sizeof *r);
}

int ui__rows_find(const ui_rows *r, const char *s, size_t byte, bool row_end)
{
    int lo = 0, hi = r->n - 1;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (r->start[mid] <= byte)
            lo = mid;
        else
            hi = mid - 1;
    }
    // A wrap break: the byte also ends the row before (a '\n' before it
    // means a hard break, where the byte only starts its row).
    if (row_end && lo > 0 && r->start[lo] == byte && s[byte - 1] != '\n')
        lo--;
    return lo;
}

int ui__rows_col(const ui_rows *r, const char *s, int row, size_t byte)
{
    return cells_between(s, r->start[row], byte);
}

size_t ui__rows_end(const ui_rows *r, const char *s, int row)
{
    if (row + 1 >= r->n)
        return strlen(s);
    size_t next = r->start[row + 1];
    return s[next - 1] == '\n' ? next - 1 : next;
}

size_t ui__rows_byte(const ui_rows *r, const char *s, int row, int col)
{
    size_t end = ui__rows_end(r, s, row), i = r->start[row];
    int c = 0;
    while (i < end) {
        int wd = width_at(s[i], c);
        if (col < c + wd)
            return (col - c) * 2 < wd ? i : ui__utf8_next(s, i);
        c += wd;
        i = ui__utf8_next(s, i);
    }
    return end;
}
