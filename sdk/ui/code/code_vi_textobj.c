// code_vi_textobj.c: the vi engine's text objects (iw aw iW aW, brackets,
// quotes) and the % match (9.2.19c2). Pure: they read the buffer and return
// a charwise range [a, e); the caller applies the operator. Words and quotes
// stay on the cursor's line (vim: quotes only); brackets nest across lines.
#include "code_vi.h"

#include <string.h>

#include "ui_internal.h"   // ui__utf8_next, ui__utf8_prev

#define SCAN_LINES 10000   // the farthest a partner is looked for

static const char OPENERS[] = "([{<";
static const char CLOSERS[] = ")]}>";

static ui_code_pos P(int line, int col)
{
    return (ui_code_pos){line, col};
}

static bool skipped(code_vi_skip_fn skip, void *u, int line, int col)
{
    return skip != NULL && skip(u, P(line, col));
}

// ---- Words --------------------------------------------------------------------------

// 0 blank, 1 punctuation, 2 word character (big: 1 for any non-blank).
static int cls(const char *s, size_t i, bool big)
{
    unsigned char c = (unsigned char)s[i];
    if (c == ' ' || c == '\t')
        return 0;
    if (big)
        return 1;
    return c >= 0x80 || c == '_' || (c >= '0' && c <= '9') || ((c | 0x20) >= 'a' && (c | 0x20) <= 'z') ? 2 : 1;
}

// The end of the run of one class that starts at i.
static size_t run_end(const char *s, size_t len, size_t i, bool big)
{
    int c = cls(s, i, big);
    while (i < len && cls(s, i, big) == c)
        i = ui__utf8_next(s, i);
    return i;
}

static bool word_obj(const code_buf *b, ui_code_pos cur, bool around, bool big, int count,
                     ui_code_pos *a, ui_code_pos *e)
{
    size_t len;
    const char *s = code_buf_line(b, cur.line, &len);
    if (s == NULL)
        return false;
    if (len == 0) {   // an empty line is the whole object
        *a = *e = P(cur.line, 0);
        return true;
    }
    size_t start = (size_t)cur.col;
    if (start >= len)
        start = ui__utf8_prev(s, len);
    int c0 = cls(s, start, big);
    while (start > 0) {
        size_t p = ui__utf8_prev(s, start);
        if (cls(s, p, big) != c0)
            break;
        start = p;
    }
    size_t end = start;
    if (!around) {
        for (int k = 0; k < count && end < len; k++)
            end = run_end(s, len, end, big);
    } else {
        for (int k = 0; k < count && end < len; k++) {
            if (cls(s, end, big) == 0) {   // blanks, then the word after them
                end = run_end(s, len, end, big);
                if (end < len)
                    end = run_end(s, len, end, big);
            } else {                       // the word, then the blanks after it
                end = run_end(s, len, end, big);
                if (end < len && cls(s, end, big) == 0)
                    end = run_end(s, len, end, big);
            }
        }
        // A word with no blank after it takes the blanks before it.
        if (c0 != 0 && end > 0 && cls(s, ui__utf8_prev(s, end), big) != 0) {
            while (start > 0) {
                size_t p = ui__utf8_prev(s, start);
                if (cls(s, p, big) != 0)
                    break;
                start = p;
            }
        }
    }
    *a = P(cur.line, (int)start);
    *e = P(cur.line, (int)end);
    return true;
}

// ---- Brackets -----------------------------------------------------------------------

// From p (exclusive), in dir, the first unmatched bracket of kind k that
// closes the nesting: an opener when dir < 0, a closer when dir > 0.
static bool scan(const code_buf *b, ui_code_pos p, int dir, int k, code_vi_skip_fn skip, void *u,
                 ui_code_pos *out)
{
    char mine = dir > 0 ? OPENERS[k] : CLOSERS[k], theirs = dir > 0 ? CLOSERS[k] : OPENERS[k];
    int depth = 0, n = code_buf_lines(b);
    for (int l = p.line; l >= 0 && l < n && (l - p.line) * dir <= SCAN_LINES; l += dir) {
        size_t len;
        const char *s = code_buf_line(b, l, &len);
        long i = l == p.line ? p.col + dir : dir > 0 ? 0 : (long)len - 1;
        for (; i >= 0 && (size_t)i < len; i += dir) {
            if (s[i] != mine && s[i] != theirs)
                continue;
            if (skipped(skip, u, l, (int)i))
                continue;
            if (s[i] == mine) {
                depth++;
            } else if (depth == 0) {
                *out = P(l, (int)i);
                return true;
            } else {
                depth--;
            }
        }
    }
    return false;
}

static int kind_of(char c, bool *opener)
{
    const char *o = c != '\0' ? strchr(OPENERS, c) : NULL, *x = c != '\0' ? strchr(CLOSERS, c) : NULL;
    if (o != NULL) {
        *opener = true;
        return (int)(o - OPENERS);
    }
    if (x != NULL) {
        *opener = false;
        return (int)(x - CLOSERS);
    }
    return -1;
}

static int object_kind(uint32_t obj)
{
    switch (obj) {
    case '(': case ')': case 'b': return 0;
    case '[': case ']': return 1;
    case '{': case '}': case 'B': return 2;
    case '<': case '>': return 3;
    }
    return -1;
}

static bool bracket_obj(const code_buf *b, ui_code_pos cur, int k, bool around, int count,
                        code_vi_skip_fn skip, void *u, ui_code_pos *a, ui_code_pos *e)
{
    size_t len;
    const char *s = code_buf_line(b, cur.line, &len);
    if (s == NULL)
        return false;
    ui_code_pos open, close;
    char c = (size_t)cur.col < len ? s[cur.col] : '\0';
    bool opener = false;
    int ck = c != '\0' && !skipped(skip, u, cur.line, cur.col) ? kind_of(c, &opener) : -1;
    if (ck == k && opener) {
        open = cur;
    } else if (ck == k && !opener) {
        if (!scan(b, cur, -1, k, skip, u, &open))
            return false;
    } else if (!scan(b, cur, -1, k, skip, u, &open)) {
        return false;
    }
    for (int i = 1; i < count; i++)   // outer levels
        if (!scan(b, open, -1, k, skip, u, &open))
            return false;
    if (!scan(b, open, 1, k, skip, u, &close))
        return false;
    if (around) {
        *a = open;
        *e = code_buf_next(b, close);
        return true;
    }
    *a = code_buf_next(b, open);
    *e = close;
    // "{" last on its line: the object starts on the next line; "}" alone on
    // its line (blanks before it): it ends with the line before (vim).
    size_t olen;
    code_buf_line(b, open.line, &olen);
    if ((size_t)a->col >= olen && close.line > open.line)
        *a = P(open.line + 1, 0);
    int fnb = code_vi__first_nonblank(b, close.line);
    if (close.col == fnb && close.line > a->line)
        *e = P(close.line - 1, code_vi__line_len(b, close.line - 1));
    if (code_buf_cmp(*a, *e) > 0)
        *e = *a;
    return true;
}

// ---- Quotes -------------------------------------------------------------------------

static bool quote_obj(const code_buf *b, ui_code_pos cur, char q, bool around, ui_code_pos *a,
                      ui_code_pos *e)
{
    size_t len;
    const char *s = code_buf_line(b, cur.line, &len);
    if (s == NULL)
        return false;
    // The quotes on the line, paired in order; a backslash escapes one.
    long open = -1, pa = -1, pb = -1;
    for (size_t i = 0; i < len; i++) {
        if (s[i] == '\\') {
            i++;
            continue;
        }
        if (s[i] != q)
            continue;
        if (open < 0) {
            open = (long)i;
            continue;
        }
        if ((long)i >= (long)cur.col) {   // the pair under the cursor, or the first after it
            pa = open;
            pb = (long)i;
            break;
        }
        open = -1;
    }
    if (pa < 0)
        return false;
    if (!around) {
        *a = P(cur.line, (int)pa + 1);
        *e = P(cur.line, (int)pb);
        return true;
    }
    long end = pb + 1, start = pa;
    if ((size_t)end < len && (s[end] == ' ' || s[end] == '\t')) {
        while ((size_t)end < len && (s[end] == ' ' || s[end] == '\t'))
            end++;
    } else {
        while (start > 0 && (s[start - 1] == ' ' || s[start - 1] == '\t'))
            start--;
    }
    *a = P(cur.line, (int)start);
    *e = P(cur.line, (int)end);
    return true;
}

// ---- Entry points -------------------------------------------------------------------

bool code_vi__textobj(const code_buf *b, ui_code_pos cur, uint32_t obj, bool around, int count,
                      code_vi_skip_fn skip, void *u, ui_code_pos *a, ui_code_pos *e)
{
    if (count < 1)
        count = 1;
    switch (obj) {
    case 'w':
    case 'W':
        return word_obj(b, cur, around, obj == 'W', count, a, e);
    case '"':
    case '\'':
    case '`':
        return quote_obj(b, cur, (char)obj, around, a, e);
    }
    int k = object_kind(obj);
    return k >= 0 && bracket_obj(b, cur, k, around, count, skip, u, a, e);
}

bool code_vi__match(const code_buf *b, ui_code_pos cur, code_vi_skip_fn skip, void *u,
                    ui_code_pos *out)
{
    size_t len;
    const char *s = code_buf_line(b, cur.line, &len);
    if (s == NULL)
        return false;
    for (size_t i = (size_t)cur.col; i < len; i++) {
        bool opener;
        int k = kind_of(s[i], &opener);
        if (k < 0 || k == 3 || skipped(skip, u, cur.line, (int)i))   // % does not pair <>
            continue;
        return scan(b, P(cur.line, (int)i), opener ? 1 : -1, k, skip, u, out);
    }
    return false;
}
