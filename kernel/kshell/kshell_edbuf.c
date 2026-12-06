#include "kshell_edbuf.h"

#include <string.h>

// A UTF-8 continuation byte: part of the character before it.
static bool is_cont(char c)
{
    return ((unsigned char)c & 0xC0) == 0x80;
}

// The offset after the character at pos.
static size_t char_end(const kshell_edbuf_t *b, size_t pos)
{
    pos++;
    while (pos < b->len && is_cont(b->text[pos]))
        pos++;
    return pos;
}

// The offset of the character before pos.
static size_t char_start_before(const kshell_edbuf_t *b, size_t pos)
{
    pos--;
    while (pos > 0 && is_cont(b->text[pos]))
        pos--;
    return pos;
}

// Cells the character c takes when it starts at column col.
static size_t cells(char c, size_t col)
{
    return c == '\t' ? KSHELL_EDBUF_TAB - col % KSHELL_EDBUF_TAB : 1;
}

void kshell_edbuf_init(kshell_edbuf_t *b, char *storage, size_t cap, size_t len)
{
    b->text = storage;
    b->len = len;
    b->cap = cap;
    b->cursor = 0;
    b->goal = 0;
    b->changed = false;
}

size_t kshell_edbuf_line_start(const kshell_edbuf_t *b, size_t pos)
{
    while (pos > 0 && b->text[pos - 1] != '\n')
        pos--;
    return pos;
}

size_t kshell_edbuf_line_end(const kshell_edbuf_t *b, size_t pos)
{
    while (pos < b->len && b->text[pos] != '\n')
        pos++;
    return pos;
}

bool kshell_edbuf_next_line(const kshell_edbuf_t *b, size_t start, size_t *next)
{
    size_t end = kshell_edbuf_line_end(b, start);
    if (end == b->len)
        return false;
    *next = end + 1;
    return true;
}

bool kshell_edbuf_prev_line(const kshell_edbuf_t *b, size_t start, size_t *prev)
{
    if (start == 0)
        return false;
    *prev = kshell_edbuf_line_start(b, start - 1);
    return true;
}

size_t kshell_edbuf_line_of(const kshell_edbuf_t *b, size_t pos)
{
    size_t line = 0;
    for (size_t i = 0; i < pos && i < b->len; i++)
        if (b->text[i] == '\n')
            line++;
    return line;
}

size_t kshell_edbuf_lines(const kshell_edbuf_t *b)
{
    return kshell_edbuf_line_of(b, b->len) + 1;
}

size_t kshell_edbuf_column(const kshell_edbuf_t *b, size_t pos)
{
    size_t col = 0;
    for (size_t i = kshell_edbuf_line_start(b, pos); i < pos; i = char_end(b, i))
        col += cells(b->text[i], col);
    return col;
}

// The character in the line starting at start that covers column goal, or
// the line's end if the line is shorter.
static size_t at_column(const kshell_edbuf_t *b, size_t start, size_t goal)
{
    size_t end = kshell_edbuf_line_end(b, start);
    size_t col = 0, pos = start;
    while (pos < end) {
        size_t next_col = col + cells(b->text[pos], col);
        if (next_col > goal)
            break;
        col = next_col;
        pos = char_end(b, pos);
    }
    return pos;
}

static void set_cursor(kshell_edbuf_t *b, size_t pos)
{
    b->cursor = pos;
    b->goal = kshell_edbuf_column(b, pos);
}

bool kshell_edbuf_insert(kshell_edbuf_t *b, const char *bytes, size_t len)
{
    if (len > b->cap - b->len)
        return false;
    memmove(b->text + b->cursor + len, b->text + b->cursor, b->len - b->cursor);
    memcpy(b->text + b->cursor, bytes, len);
    b->len += len;
    b->changed = true;
    set_cursor(b, b->cursor + len);
    return true;
}

// Remove the bytes from..to.
static void cut(kshell_edbuf_t *b, size_t from, size_t to)
{
    memmove(b->text + from, b->text + to, b->len - to);
    b->len -= to - from;
    b->changed = true;
    set_cursor(b, from);
}

bool kshell_edbuf_backspace(kshell_edbuf_t *b)
{
    if (b->cursor == 0)
        return false;
    cut(b, char_start_before(b, b->cursor), b->cursor);
    return true;
}

bool kshell_edbuf_delete(kshell_edbuf_t *b)
{
    if (b->cursor == b->len)
        return false;
    cut(b, b->cursor, char_end(b, b->cursor));
    return true;
}

void kshell_edbuf_left(kshell_edbuf_t *b)
{
    if (b->cursor > 0)
        set_cursor(b, char_start_before(b, b->cursor));
}

void kshell_edbuf_right(kshell_edbuf_t *b)
{
    if (b->cursor < b->len)
        set_cursor(b, char_end(b, b->cursor));
}

void kshell_edbuf_home(kshell_edbuf_t *b)
{
    set_cursor(b, kshell_edbuf_line_start(b, b->cursor));
}

void kshell_edbuf_end(kshell_edbuf_t *b)
{
    set_cursor(b, kshell_edbuf_line_end(b, b->cursor));
}

void kshell_edbuf_up(kshell_edbuf_t *b, size_t count)
{
    size_t start = kshell_edbuf_line_start(b, b->cursor);
    size_t moved = 0;
    while (moved < count && kshell_edbuf_prev_line(b, start, &start))
        moved++;
    if (moved == 0)
        set_cursor(b, start);
    else
        b->cursor = at_column(b, start, b->goal);
}

void kshell_edbuf_down(kshell_edbuf_t *b, size_t count)
{
    size_t start = kshell_edbuf_line_start(b, b->cursor);
    size_t moved = 0;
    while (moved < count && kshell_edbuf_next_line(b, start, &start))
        moved++;
    if (moved == 0)
        set_cursor(b, kshell_edbuf_line_end(b, start));
    else
        b->cursor = at_column(b, start, b->goal);
}

size_t kshell_edbuf_render(const kshell_edbuf_t *b, size_t start, size_t left, size_t width,
                           char *out)
{
    size_t end = kshell_edbuf_line_end(b, start);
    size_t used = 0, col = 0;
    for (size_t pos = start; pos < end && col < left + width; pos = char_end(b, pos)) {
        char c = b->text[pos];
        size_t w = cells(c, col);
        for (size_t cell = col; cell < col + w; cell++) {
            if (cell < left || cell >= left + width)
                continue;
            if (c == '\t') {
                out[used++] = ' ';
            } else if ((unsigned char)c < ' ' || c == 0x7f) {
                out[used++] = '?';
            } else {
                size_t n = char_end(b, pos) - pos;
                if (n > 4) {   // not UTF-8: a run of stray continuation bytes
                    out[used++] = '?';
                } else {
                    memcpy(out + used, b->text + pos, n);
                    used += n;
                }
            }
        }
        col += w;
    }
    out[used] = '\0';
    return used;
}
