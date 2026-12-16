// ide_defscan.c -- see ide_defscan.h.
#include "ide_defscan.h"

#include <ctype.h>
#include <string.h>

static bool id_start(int c) { return isalpha(c) || c == '_'; }
static bool id_char(int c) { return isalnum(c) || c == '_'; }

size_t ide_defscan_word(const char *line, size_t len, size_t col, char *out, size_t size)
{
    if (col > len)
        return 0;
    size_t s = col;
    if (s == len || !id_char((unsigned char)line[s]))   // just past the end of a word
        if (s == 0 || !id_char((unsigned char)line[s - 1]))
            return 0;
    while (s > 0 && id_char((unsigned char)line[s - 1]))
        s--;
    size_t e = col > s ? col : s;
    while (e < len && id_char((unsigned char)line[e]))
        e++;
    if (!id_start((unsigned char)line[s]) || e - s + 1 > size)
        return 0;
    memcpy(out, line + s, e - s);
    out[e - s] = '\0';
    return e - s;
}

// ---- One line ----------------------------------------------------------------------------

typedef struct {
    const char *p, *e;     // the cursor and the end of the line
    const char *word;
    size_t wlen;
    const char *hit;       // where the word was found
} lx;

static void blanks(lx *x)
{
    while (x->p < x->e && (*x->p == ' ' || *x->p == '\t'))
        x->p++;
}

// An identifier at the cursor: its start and length, the cursor moved past it; false: none.
static bool ident(lx *x, const char **s, size_t *n)
{
    blanks(x);
    if (x->p >= x->e || !id_start((unsigned char)*x->p))
        return false;
    *s = x->p;
    while (x->p < x->e && id_char((unsigned char)*x->p))
        x->p++;
    *n = (size_t)(x->p - *s);
    return true;
}

static bool is(const char *s, size_t n, const char *kw) { return strlen(kw) == n && memcmp(s, kw, n) == 0; }

static bool is_word(const lx *x, const char *s, size_t n) { return n == x->wlen && memcmp(s, x->word, n) == 0; }

// A name list "a, b <const>, c": true when W is among them (x->hit set); the cursor is after it.
static bool name_list(lx *x)
{
    bool found = false;
    for (;;) {
        const char *s;
        size_t n;
        if (!ident(x, &s, &n))
            return found;
        if (!found && is_word(x, s, n)) {
            found = true;
            x->hit = s;
        }
        blanks(x);
        if (x->p < x->e && *x->p == '<') {   // an attribute: <const>, <close>
            while (x->p < x->e && *x->p != '>')
                x->p++;
            if (x->p < x->e)
                x->p++;
            blanks(x);
        }
        if (x->p < x->e && *x->p == ',')
            x->p++;
        else
            return found;
    }
}

// "A.B:C": true when the last component is W.
static bool func_name(lx *x)
{
    const char *s = NULL;
    size_t n = 0;
    if (!ident(x, &s, &n))
        return false;
    for (;;) {
        if (x->p < x->e && (*x->p == '.' || *x->p == ':')) {
            x->p++;
            if (!ident(x, &s, &n))
                return false;
        } else {
            break;
        }
    }
    if (!is_word(x, s, n))
        return false;
    x->hit = s;
    return true;
}

static bool one_name(lx *x)
{
    const char *s;
    size_t n;
    if (!ident(x, &s, &n) || !is_word(x, s, n))
        return false;
    x->hit = s;
    return true;
}

// Is the line, at its start (after blanks), a definition of W? in_record: inside a record body.
static bool line_defines(lx *x, bool in_record)
{
    blanks(x);
    const char *start = x->p;
    const char *s;
    size_t n;
    if (!ident(x, &s, &n))
        return false;
    bool local = is(s, n, "local"), global = is(s, n, "global");
    if (local || global) {
        const char *s2;
        size_t n2;
        lx save = *x;
        if (ident(x, &s2, &n2)) {
            if (is(s2, n2, "function"))
                return func_name(x);
            if (is(s2, n2, "record") || is(s2, n2, "enum") || is(s2, n2, "type") || is(s2, n2, "interface")) {
                lx t = *x;
                if (one_name(&t)) {
                    x->hit = t.hit;
                    return true;
                }
            }
        }
        *x = save;
        return name_list(x);
    }
    if (is(s, n, "function"))
        return func_name(x);
    if (is(s, n, "record") || is(s, n, "enum") || is(s, n, "interface")) {
        lx t = *x;
        if (one_name(&t)) {
            x->hit = t.hit;
            return true;
        }
    }
    x->p = start;
    if (in_record) {   // "W: type" or "W = ..." (not "::")
        if (one_name(x)) {
            blanks(x);
            if (x->p < x->e && ((*x->p == ':' && (x->p + 1 >= x->e || x->p[1] != ':')) || *x->p == '='))
                return true;
        }
        x->p = start;
    }
    if (name_list(x)) {   // "W =" or "a, W ="
        blanks(x);
        return x->p < x->e && *x->p == '=' && (x->p + 1 >= x->e || x->p[1] != '=');
    }
    return false;
}

// ---- Comments and long strings across lines --------------------------------------------------

// Level of a long bracket opening at p ("[[" is 0, "[=[" 1), or -1; *after is past the opener.
static int long_open(const char *p, const char *e, const char **after)
{
    if (p >= e || *p != '[')
        return -1;
    const char *q = p + 1;
    int level = 0;
    while (q < e && *q == '=') {
        level++;
        q++;
    }
    if (q >= e || *q != '[')
        return -1;
    *after = q + 1;
    return level;
}

// The end of the long bracket of this level in [p, e): past its "]]", or NULL.
static const char *long_close(const char *p, const char *e, int level)
{
    for (; p < e; p++) {
        if (*p != ']')
            continue;
        const char *q = p + 1;
        int l = 0;
        while (q < e && *q == '=') {
            l++;
            q++;
        }
        if (l == level && q < e && *q == ']')
            return q + 1;
    }
    return NULL;
}

// Run the rest of the line [p, e) in the lexer state: *level >= 0 inside a long bracket.
static void advance(const char *p, const char *e, int *level)
{
    while (p < e) {
        if (*level >= 0) {
            const char *c = long_close(p, e, *level);
            if (c == NULL)
                return;
            p = c;
            *level = -1;
            continue;
        }
        const char *after;
        if (p + 1 < e && p[0] == '-' && p[1] == '-') {
            int l = long_open(p + 2, e, &after);
            if (l < 0)
                return;   // a line comment
            *level = l;
            p = after;
        } else if (*p == '[' && (*level = long_open(p, e, &after)) >= 0) {
            p = after;
        } else if (*p == '"' || *p == '\'') {
            char q = *p++;
            while (p < e && *p != q)
                p += *p == '\\' && p + 1 < e ? 2 : 1;
            p++;
        } else {
            p++;
        }
    }
}

bool ide_defscan_find(const char *text, size_t len, const char *word, int before_line, int *line, int *col)
{
    size_t wlen = strlen(word);
    if (wlen == 0)
        return false;
    int level = -1, depth = 0, ln = 0;
    bool found = false;
    for (size_t i = 0; i <= len && !(found && before_line < 0);) {
        if (before_line >= 0 && ln >= before_line)
            break;
        size_t e = i;
        while (e < len && text[e] != '\n')
            e++;
        if (i == len && e == len && i > 0 && text[i - 1] == '\n')
            break;
        const char *s = text + i, *end = text + e;
        if (level < 0) {
            lx x = { s, end, word, wlen, NULL };
            if (line_defines(&x, depth > 0)) {
                found = true;
                *line = ln;
                *col = (int)(x.hit - s);
            }
            // A record or enum body, closed by its end (a body holds no statements).
            lx k = { s, end, word, wlen, NULL };
            const char *w1, *w2;
            size_t n1, n2;
            if (ident(&k, &w1, &n1)) {
                if (is(w1, n1, "end")) {
                    if (depth > 0)
                        depth--;
                } else {
                    bool pre = is(w1, n1, "local") || is(w1, n1, "global");
                    if (pre && !ident(&k, &w1, &n1))
                        n1 = 0;
                    if ((is(w1, n1, "record") || is(w1, n1, "enum") || is(w1, n1, "interface"))
                        && ident(&k, &w2, &n2)) {
                        // "record R end" on one line opens nothing
                        const char *r = k.p;
                        lx t = { r, end, word, wlen, NULL };
                        const char *w3;
                        size_t n3;
                        bool one = false;
                        while (ident(&t, &w3, &n3))
                            if (is(w3, n3, "end"))
                                one = true;
                        if (!one)
                            depth++;
                    }
                }
            }
        }
        advance(s, end, &level);
        ln++;
        i = e + 1;
    }
    return found;
}
