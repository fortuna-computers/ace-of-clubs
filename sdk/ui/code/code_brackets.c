// Bracket matching for the code editor (9.2.19a2): pure, on the buffer.
// The highlighter (9.2.19b) passes a skip callback so brackets in strings
// and comments don't count.
#include "code_internal.h"

#include <string.h>

static const char OPENERS[] = "([{";
static const char CLOSERS[] = ")]}";

static bool skipped(code_skip_fn skip, void *u, int line, int col)
{
    return skip != NULL && skip(u, (ui_code_pos){ line, col });
}

// The bracket at byte col of line n (index into OPENERS/CLOSERS and *opener),
// or -1.
static int bracket_at(const code_buf *b, int n, int col, bool *opener)
{
    size_t len;
    const char *s = code_buf_line(b, n, &len);
    if (s == NULL || col < 0 || (size_t)col >= len || s[col] == '\0')
        return -1;
    const char *o = strchr(OPENERS, s[col]), *c = strchr(CLOSERS, s[col]);
    if (o != NULL) {
        *opener = true;
        return (int)(o - OPENERS);
    }
    if (c != NULL) {
        *opener = false;
        return (int)(c - CLOSERS);
    }
    return -1;
}

// Scan from (line, col), exclusive, in dir for the partner of kind k.
static bool scan(const code_buf *b, int line, int col, int dir, int k, code_skip_fn skip,
                 void *u, ui_code_pos *out)
{
    char mine = dir > 0 ? OPENERS[k] : CLOSERS[k], theirs = dir > 0 ? CLOSERS[k] : OPENERS[k];
    int depth = 0, n = code_buf_lines(b);
    for (int l = line; l >= 0 && l < n && (l - line) * dir <= CODE_BRACKET_LINES; l += dir) {
        size_t len;
        const char *s = code_buf_line(b, l, &len);
        int i = l == line ? col + dir : dir > 0 ? 0 : (int)len - 1;
        for (; i >= 0 && (size_t)i < len; i += dir) {
            if (s[i] != mine && s[i] != theirs)
                continue;
            if (skipped(skip, u, l, i))
                continue;
            if (s[i] == mine) {
                depth++;
            } else if (depth == 0) {
                *out = (ui_code_pos){ l, i };
                return true;
            } else {
                depth--;
            }
        }
    }
    return false;
}

int code_bracket_match(const code_buf *b, ui_code_pos p, code_skip_fn skip, void *u,
                       ui_code_pos *open, ui_code_pos *close)
{
    p = code_buf_clamp(b, p);
    bool opener;
    int col = p.col, k = bracket_at(b, p.line, col, &opener);
    if (k < 0 || skipped(skip, u, p.line, col)) {
        col = p.col - 1;
        k = bracket_at(b, p.line, col, &opener);
        if (k < 0 || skipped(skip, u, p.line, col))
            return 0;
    }
    ui_code_pos here = { p.line, col }, there;
    if (!scan(b, p.line, col, opener ? 1 : -1, k, skip, u, &there))
        return 0;
    *open = opener ? here : there;
    *close = opener ? there : here;
    return 1;
}
