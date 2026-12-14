// code_vi_motion.c: the vi engine's position helpers and word motions
// (9.2.19c1). The word motions follow vim's search.c (fwd_word, bck_word,
// end_word) step for step: they walk every position, line ends included, and
// a line end counts as a blank. Pure.
#include "code_vi.h"

#include <string.h>

#include "ui_internal.h"   // ui__utf8_next, ui__utf8_prev

int code_vi__line_len(const code_buf *b, int line)
{
    size_t len = 0;
    return code_buf_line(b, line, &len) != NULL ? (int)len : 0;
}

int code_vi__first_nonblank(const code_buf *b, int line)
{
    size_t len;
    const char *s = code_buf_line(b, line, &len);
    int i = 0;
    if (s != NULL)
        while ((size_t)i < len && (s[i] == ' ' || s[i] == '\t'))
            i++;
    return i;
}

ui_code_pos code_vi__last_char(const code_buf *b, ui_code_pos p)
{
    p = code_buf_clamp(b, p);
    size_t len;
    const char *s = code_buf_line(b, p.line, &len);
    if (len > 0 && (size_t)p.col >= len)
        p.col = (int)ui__utf8_prev(s, len);
    return p;
}

static int cp_cells(char c, int cell, int tab)
{
    return c == '\t' ? tab - cell % tab : 1;
}

int code_vi__cell(const code_buf *b, int tab, ui_code_pos p)
{
    size_t len;
    const char *s = code_buf_line(b, p.line, &len);
    int cell = 0;
    for (size_t i = 0; s != NULL && i < len && i < (size_t)p.col; i = ui__utf8_next(s, i))
        cell += cp_cells(s[i], cell, tab);
    return cell;
}

int code_vi__col_at_cell(const code_buf *b, int tab, int line, int cell)
{
    size_t len;
    const char *s = code_buf_line(b, line, &len);
    int c = 0;
    size_t i = 0;
    while (s != NULL && i < len) {
        c += cp_cells(s[i], c, tab);
        if (c > cell)
            break;
        i = ui__utf8_next(s, i);
    }
    return (int)i;
}

int code_vi__indent_cells(const code_buf *b, int tab, int line, int *bytes)
{
    size_t len;
    const char *s = code_buf_line(b, line, &len);
    int cell = 0, i = 0;
    while (s != NULL && (size_t)i < len && (s[i] == ' ' || s[i] == '\t'))
        cell += cp_cells(s[i++], cell, tab);
    if (bytes != NULL)
        *bytes = i;
    return cell;
}

// ---- Walking like vim's inc_cursor/dec_cursor --------------------------------

// 0 moved within the line onto a character, 2 moved onto the line end, 1 moved
// to the next line, -1 at the end of the text (no move).
static int inc(const code_buf *b, ui_code_pos *p)
{
    size_t len;
    const char *s = code_buf_line(b, p->line, &len);
    if ((size_t)p->col < len) {
        p->col = (int)ui__utf8_next(s, (size_t)p->col);
        return (size_t)p->col < len ? 0 : 2;
    }
    if (p->line + 1 < code_buf_lines(b)) {
        p->line++;
        p->col = 0;
        return 1;
    }
    return -1;
}

// 0 within the line, 1 to the previous line's end, -1 at the start of the text.
static int dec(const code_buf *b, ui_code_pos *p)
{
    if (p->col > 0) {
        const char *s = code_buf_line(b, p->line, NULL);
        p->col = (int)ui__utf8_prev(s, (size_t)p->col);
        return 0;
    }
    if (p->line > 0) {
        p->line--;
        p->col = code_vi__line_len(b, p->line);
        return 1;
    }
    return -1;
}

// vim's cls(): 0 blank or line end, 1 punctuation, 2 word character (letters,
// digits, '_' and every non-ASCII character); big words: blank or not.
static int cls(const code_buf *b, ui_code_pos p, bool big)
{
    size_t len;
    const char *s = code_buf_line(b, p.line, &len);
    if ((size_t)p.col >= len)
        return 0;
    unsigned char c = (unsigned char)s[p.col];
    if (c == ' ' || c == '\t')
        return 0;
    if (big)
        return 1;
    if (c >= 0x80 || c == '_' || (c >= '0' && c <= '9') || ((c | 0x20) >= 'a' && (c | 0x20) <= 'z'))
        return 2;
    return 1;
}

static bool empty_line(const code_buf *b, ui_code_pos p)
{
    return p.col == 0 && code_vi__line_len(b, p.line) == 0;
}

bool code_vi__fwd_word(const code_buf *b, ui_code_pos *p, int count, bool big, bool eol)
{
    int last = code_buf_lines(b) - 1;
    while (--count >= 0) {
        int sclass = cls(b, *p, big);
        bool last_line = p->line == last;
        int i = inc(b, p);
        if (i == -1 || (i >= 1 && last_line))
            return false;   // started at the last character (an operator still uses the move)
        if (i >= 1 && eol && count == 0)
            return true;
        if (sclass != 0)
            while (cls(b, *p, big) == sclass) {
                i = inc(b, p);
                if (i == -1 || (i >= 1 && eol && count == 0))
                    return true;
            }
        while (cls(b, *p, big) == 0) {
            if (empty_line(b, *p))
                break;
            i = inc(b, p);
            if (i == -1 || (i >= 1 && eol && count == 0))
                return true;
        }
    }
    return true;
}

static bool skip_back(const code_buf *b, ui_code_pos *p, int c, bool big)
{
    while (cls(b, *p, big) == c)
        if (dec(b, p) == -1)
            return true;
    return false;
}

bool code_vi__bck_word(const code_buf *b, ui_code_pos *p, int count, bool big)
{
    while (--count >= 0) {
        if (dec(b, p) == -1)
            return false;
        while (cls(b, *p, big) == 0) {   // blanks before the word; an empty line stops
            if (empty_line(b, *p))
                goto finished;
            if (dec(b, p) == -1)
                return true;
        }
        if (skip_back(b, p, cls(b, *p, big), big))
            return true;
        inc(b, p);   // overshot: one forward
    finished:;
    }
    return true;
}

static bool skip_fwd(const code_buf *b, ui_code_pos *p, int c, bool big)
{
    while (cls(b, *p, big) == c)
        if (inc(b, p) == -1)
            return true;
    return false;
}

bool code_vi__end_word(const code_buf *b, ui_code_pos *p, int count, bool big, bool stop)
{
    while (--count >= 0) {
        int sclass = cls(b, *p, big);
        if (inc(b, p) == -1)
            return false;
        if (cls(b, *p, big) == sclass && sclass != 0) {   // inside a word: to its end
            if (skip_fwd(b, p, sclass, big))
                return false;
        } else if (!stop || sclass == 0) {   // at a word's end: to the next word's end
            while (cls(b, *p, big) == 0)
                if (inc(b, p) == -1)
                    return false;
            if (skip_fwd(b, p, cls(b, *p, big), big))
                return false;
        }
        dec(b, p);   // overshot: one back
        stop = false;
    }
    return true;
}
