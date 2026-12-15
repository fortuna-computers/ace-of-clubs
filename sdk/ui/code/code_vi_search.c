// code_vi_search.c: the vi engine's regex search (/ ? n N * #) and :s, over
// neatvi's regex engine (sdk/regex/, renamed by ace_regex.h). Matches stay
// within one line.
//
// neatvi's regexec sees only the string it is given: starting a search at
// byte k of a line passes line + k with REG_NOTBOL, and then \< at k cannot
// look at the byte before it. find_from() makes up for that for a pattern
// that starts with \<, the common case (* and # build one). It never matches
// an empty string either: empty_match() covers an empty line.
#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../regex/ace_regex.h"
#include "code_vi.h"
#include "ui_internal.h"

#define NGROUP 10

typedef struct {
    ace_re_t re;
    bool wbeg;   // the pattern starts with \<
} pat;

static void set_msg(code_vi *v, const char *fmt, const char *arg)
{
    snprintf(v->message, sizeof v->message, fmt, arg);
}

static bool is_word(unsigned char c)
{
    return isalnum(c) || c == '_' || c >= 0x80;
}

// Compiles pat_s; false (message set) for a bad pattern or no memory.
static bool compile(code_vi *v, const char *pat_s, int flags, pat *p)
{
    char *copy = strdup(pat_s);
    if (copy == NULL) {
        set_msg(v, "%s", "Out of memory");
        return false;
    }
    int r = ace_re_comp(&p->re, copy, REG_EXTENDED | flags);
    free(copy);
    if (r != 0) {
        set_msg(v, "Invalid pattern: %.55s", pat_s);
        return false;
    }
    p->wbeg = strncmp(pat_s, "\\<", 2) == 0;
    return true;
}

// Whether the pattern matches the empty rest of a line (an empty line, or
// the end of one when notbol). The engine never matches an empty string, so
// it gets a lone "\n" under REG_NEWLINE, where $ matches before the newline
// and . or [^x] cannot take it; only an empty match at 0 counts.
static bool empty_match(const pat *p, bool notbol, ace_re_match_t g[NGROUP])
{
    char nl[] = "\n";
    return ace_re_exec((ace_re_t *)&p->re, nl, NGROUP, g, REG_NEWLINE | (notbol ? REG_NOTBOL : 0)) == 0
           && g[0].rm_so == 0 && g[0].rm_eo == 0;
}

// The first match starting at byte k or later of s (len bytes): so/eo are
// offsets in s, g[i] the groups relative to s + k (rm_so -1: unset).
static bool find_from(const pat *p, const char *s, size_t len, size_t k, size_t *so, size_t *eo,
                      ace_re_match_t g[NGROUP])
{
    while (k <= len) {   // k == len: an empty match at the end (/^$ on an empty line)
        if (k == len) {
            if (!empty_match(p, k > 0, g))
                return false;
            *so = *eo = k;
            return true;
        }
        if (ace_re_exec((ace_re_t *)&p->re, (char *)s + k, NGROUP, g, k > 0 ? REG_NOTBOL : 0) != 0)
            return false;
        if (p->wbeg && k > 0 && g[0].rm_so == 0 && is_word((unsigned char)s[k - 1])) {
            if (k >= len)
                return false;
            k = ui__utf8_next(s, k);
            continue;
        }
        *so = k + (size_t)g[0].rm_so;
        *eo = k + (size_t)g[0].rm_eo;
        return true;
    }
    return false;
}

// One step from `at`: the next match after it (forward) or the last one before
// it (backward), wrapping once. *wrapped: it passed the end or the start.
static bool find_one(code_vi *v, const pat *p, bool backward, ui_code_pos at, ui_code_pos *out,
                     bool *wrapped)
{
    int n = code_buf_lines(v->buf);
    ui_code_pos start = at;
    if (!backward)
        start = code_buf_next(v->buf, at);
    for (int i = 0; i <= n; i++) {
        int line = backward ? at.line - i : start.line + i;
        *wrapped = line < 0 || line >= n;
        line = ((line % n) + n) % n;
        size_t len, so, eo, k = 0, last = 0;
        const char *s = code_buf_line(v->buf, line, &len);
        ace_re_match_t g[NGROUP];
        bool got = false;
        if (!backward) {
            if (i == 0)
                k = (size_t)start.col;
            got = find_from(p, s, len, k, &so, &eo, g);
            last = so;
        } else {
            size_t limit = i == 0 ? (size_t)at.col : SIZE_MAX;
            while (find_from(p, s, len, k, &so, &eo, g) && so < limit) {
                got = true;
                last = so;
                if (so >= len)
                    break;
                k = ui__utf8_next(s, so);
            }
        }
        if (got) {
            *out = (ui_code_pos){line, (int)last};
            return true;
        }
    }
    return false;
}

bool code_vi__search(code_vi *v, const char *pat_s, bool backward, int count, ui_code_pos *p)
{
    pat re;
    if (!compile(v, pat_s, 0, &re))
        return false;
    ui_code_pos at = *p;
    bool ok = true;
    for (int i = 0; i < count && ok; i++) {
        bool wrapped;
        ok = find_one(v, &re, backward, at, &at, &wrapped);
        if (!ok)
            set_msg(v, "Pattern not found: %.55s", pat_s);
        else if (wrapped)
            set_msg(v, "%s", backward ? "search hit TOP, continuing at BOTTOM"
                                      : "search hit BOTTOM, continuing at TOP");
    }
    ace_re_free(&re.re);
    if (ok)
        *p = at;
    return ok;
}

bool code_vi__star(code_vi *v, bool backward, int count, ui_code_pos *p)
{
    size_t len;
    const char *s = code_buf_line(v->buf, p->line, &len);
    size_t i = (size_t)p->col;
    while (i < len && !is_word((unsigned char)s[i]))
        i++;
    if (i >= len) {
        set_msg(v, "%s", "No string under cursor");
        return false;
    }
    size_t a = i, e = i;
    while (a > 0 && is_word((unsigned char)s[a - 1]))
        a--;
    while (e < len && is_word((unsigned char)s[e]))
        e++;
    char *pat_s = malloc(e - a + 5);
    if (pat_s == NULL) {
        set_msg(v, "%s", "Out of memory");
        return false;
    }
    memcpy(pat_s, "\\<", 2);
    memcpy(pat_s + 2, s + a, e - a);
    memcpy(pat_s + 2 + (e - a), "\\>", 3);
    free(v->last_search);
    v->last_search = pat_s;
    v->last_backward = backward;
    ui_code_pos at = {p->line, (int)a};
    if (!code_vi__search(v, pat_s, backward, count, &at))
        return false;
    *p = at;
    return true;
}

// ---- :s ------------------------------------------------------------------------------

typedef struct {
    char *s;
    size_t n, cap;
    bool oom;
} sbuf;

static void sb_add(sbuf *b, const char *s, size_t n)
{
    if (b->oom)
        return;
    if (b->n + n + 1 > b->cap) {
        size_t cap = (b->n + n + 1) * 2;
        char *p = realloc(b->s, cap);
        if (p == NULL) {
            b->oom = true;
            return;
        }
        b->s = p;
        b->cap = cap;
    }
    memcpy(b->s + b->n, s, n);
    b->n += n;
    b->s[b->n] = '\0';
}

// The text of the replacement `repl` for a match: & is the match, \1-\9 the
// groups, \x any other character x.
static void expand(sbuf *out, const char *repl, const char *s, size_t k, const ace_re_match_t *g)
{
    for (const char *r = repl; *r != '\0'; r++) {
        int grp = -1;
        if (*r == '&') {
            grp = 0;
        } else if (*r == '\\' && r[1] != '\0') {
            r++;
            if (*r >= '1' && *r <= '9')
                grp = *r - '0';
            else
                sb_add(out, r, 1);
        } else {
            sb_add(out, r, 1);
        }
        if (grp >= 0 && g[grp].rm_so >= 0)
            sb_add(out, s + k + g[grp].rm_so, (size_t)(g[grp].rm_eo - g[grp].rm_so));
    }
}

// Reads text up to the unescaped delimiter d into out (size n); advances *c
// past the delimiter. `\d` becomes d for the pattern (raw: kept as \d, so the
// replacement's expansion unescapes it); any other escape is kept as written.
static bool read_part(const char **c, char d, char *out, size_t n, bool raw)
{
    size_t o = 0;
    const char *s = *c;
    while (*s != '\0' && *s != d) {
        if (*s == '\\' && s[1] != '\0') {
            if (s[1] == d && !raw) {
                s++;
            } else {
                if (o + 1 < n)
                    out[o++] = *s;
                s++;
            }
        }
        if (o + 1 >= n)
            return false;
        out[o++] = *s++;
    }
    out[o] = '\0';
    if (*s == d)
        s++;
    *c = s;
    return true;
}

static const char *plural(int n, const char *one, const char *many)
{
    return n == 1 ? one : many;
}

bool code_vi__substitute(code_vi *v, const char *cmd)
{
    const char *c = cmd;
    bool whole = false, global = false;
    int flags = 0;
    if (*c == '%') {
        whole = true;
        c++;
    }
    if (*c != 's')
        return false;
    c++;
    char d = *c;
    if (d == '\0' || isalnum((unsigned char)d) || d == ' ' || d == '\\' || d == '"' || d == '|')
        return false;
    c++;
    char re_s[256], repl[256];
    if (!read_part(&c, d, re_s, sizeof re_s, false) || !read_part(&c, d, repl, sizeof repl, true)) {
        set_msg(v, "%s", "Pattern too long");
        return true;
    }
    for (; *c != '\0'; c++) {
        if (*c == 'g')
            global = true;
        else if (*c == 'i')
            flags |= REG_ICASE;
        else {
            set_msg(v, "Trailing characters: %.50s", c);
            return true;
        }
    }
    if (re_s[0] != '\0') {
        char *p = strdup(re_s);
        if (p == NULL) {
            set_msg(v, "%s", "Out of memory");
            return true;
        }
        free(v->last_search);
        v->last_search = p;
        v->last_backward = false;
    } else if (v->last_search == NULL) {
        set_msg(v, "%s", "No previous search pattern");
        return true;
    }
    pat re;
    if (!compile(v, v->last_search, flags, &re))
        return true;
    int first = whole ? 0 : v->cursor.line;
    int last = whole ? code_buf_lines(v->buf) - 1 : v->cursor.line;
    int subs = 0, changed_lines = 0, last_changed = -1;
    for (int line = first; line <= last; line++) {
        size_t len, so, eo, k = 0, done = 0;
        const char *s = code_buf_line(v->buf, line, &len);
        ace_re_match_t g[NGROUP];
        sbuf out = {0};
        int here = 0;
        // k == len only on the first try (an empty line): no second, empty
        // match after one that reached the end.
        while ((k < len || here == 0) && find_from(&re, s, len, k, &so, &eo, g)) {
            sb_add(&out, s + done, so - done);
            expand(&out, repl, s, k, g);
            here++;
            done = eo;
            k = eo;
            if (eo == so) {   // an empty match: step over one character
                if (so >= len)
                    break;
                size_t nx = ui__utf8_next(s, so);
                sb_add(&out, s + so, nx - so);
                done = k = nx;
            }
            if (!global)
                break;
        }
        if (here > 0 && !out.oom) {
            sb_add(&out, s + done, len - done);
            if (!out.oom
                && code_buf_replace(v->buf, (ui_code_pos){line, 0}, (ui_code_pos){line, (int)len},
                                    out.s, CODE_EDIT_BLOCK, NULL) == 0) {
                v->changed = true;
                subs += here;
                changed_lines++;
                last_changed = line;
            } else {
                out.oom = true;
            }
        }
        bool oom = out.oom;
        free(out.s);
        if (oom) {
            set_msg(v, "%s", "Out of memory");
            break;
        }
    }
    ace_re_free(&re.re);
    if (v->message[0] != '\0' && subs == 0)
        return true;
    if (subs == 0) {
        set_msg(v, "Pattern not found: %.55s", v->last_search);
        return true;
    }
    v->cursor = (ui_code_pos){last_changed, code_vi__first_nonblank(v->buf, last_changed)};
    snprintf(v->message, sizeof v->message, "%d %s on %d %s", subs, plural(subs, "substitution", "substitutions"),
             changed_lines, plural(changed_lines, "line", "lines"));
    return true;
}
