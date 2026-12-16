// The foldable regions of a text (9.2.19d), found from the highlighter's
// spans: keywords, operators and comments inside strings or comments never
// count, because the scanner already classed them. One pass over every line;
// the result is cached by the widget until the text changes.
#include "code_fold.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    code_range *r;
    int n, cap;
    bool oom;
} out_t;

static void add(out_t *o, int start, int end)
{
    if (end <= start || o->oom)
        return;
    if (o->n == o->cap) {
        int c = o->cap > 0 ? o->cap * 2 : 32;
        code_range *p = realloc(o->r, (size_t)c * sizeof *p);
        if (p == NULL) {
            o->oom = true;
            return;
        }
        o->r = p;
        o->cap = c;
    }
    o->r[o->n++] = (code_range){ start, end };
}

static int cmp(const void *a, const void *b)
{
    const code_range *x = a, *y = b;
    if (x->start != y->start)
        return x->start < y->start ? -1 : 1;
    return x->end != y->end ? (x->end > y->end ? -1 : 1) : 0;
}

static bool blank(char c)
{
    return c == ' ' || c == '\t';
}

// The first line after `from` whose text holds s (n bytes) from column 0, or
// the last line when none does (an unterminated comment runs to the end).
static int line_with(const code_buf *b, int from, const char *s, size_t n)
{
    int lines = code_buf_lines(b);
    for (int l = from + 1; l < lines; l++) {
        size_t len;
        const char *t = code_buf_line(b, l, &len);
        for (size_t i = 0; i + n <= len; i++)
            if (memcmp(t + i, s, n) == 0)
                return l;
    }
    return lines - 1;
}

// ---- Lua ----

#define LUA_DEPTH 64

static bool word_is(const char *s, int len, const char *w)
{
    return (size_t)len == strlen(w) && memcmp(s, w, (size_t)len) == 0;
}

// A long comment opening at s[at] ("--[==["): the level, or -1.
static int lua_long_open(const char *s, size_t len, size_t at, size_t *body)
{
    if (at + 3 > len || s[at] != '-' || s[at + 1] != '-' || s[at + 2] != '[')
        return -1;
    size_t j = at + 3;
    int level = 0;
    while (j < len && s[j] == '=') {
        level++;
        j++;
    }
    // Level 15 is the most the highlighter (code_lang_lua.c) knows, and the
    // closing bracket is built in a fixed buffer.
    if (j >= len || s[j] != '[' || level > 15)
        return -1;
    *body = j + 1;
    return level;
}

// The previous non-blank byte of the line says `function` starts a type (after ':', '<'
// or '|'), not a function with a body. Types split over lines are not seen.
static bool type_position(const char *s, size_t at)
{
    while (at > 0 && blank(s[at - 1]))
        at--;
    return at > 0 && (s[at - 1] == ':' || s[at - 1] == '<' || s[at - 1] == '|');
}

// Teal reuses it: `record`, `enum` and `interface` (when the highlighter made them
// keywords) open a region closed by their `end`.
static void scan_lua(code_syn *syn, const code_buf *b, out_t *o, bool teal)
{
    struct { int line; bool func; } stack[LUA_DEPTH];
    int depth = 0, over = 0, skip_until = -1;
    bool after_elseif = false;
    int lines = code_buf_lines(b);
    for (int l = 0; l < lines; l++) {
        size_t len;
        const char *s = code_buf_line(b, l, &len);
        const code_span *sp;
        int ns = code_syn_spans(syn, b, l, &sp);
        for (int i = 0; i < ns; i++) {
            if (sp[i].cls == UI_CODE_COMMENT && l > skip_until) {
                size_t body;
                int lv = lua_long_open(s, len, (size_t)sp[i].col, &body);
                if (lv < 0)
                    continue;
                char close[20];
                size_t cn = (size_t)lv + 2;
                close[0] = ']';
                memset(close + 1, '=', (size_t)lv);
                close[cn - 1] = ']';
                bool closed = false;
                for (size_t k = body; k + cn <= len && !closed; k++)
                    closed = memcmp(s + k, close, cn) == 0;
                if (!closed) {
                    int e = line_with(b, l, close, cn);
                    add(o, l, e);
                    skip_until = e;
                }
            } else if (sp[i].cls == UI_CODE_KEYWORD) {
                const char *w = s + sp[i].col;
                int wl = sp[i].len;
                bool push = false, func = false;
                if (word_is(w, wl, "function")) {
                    // Teal: `x: function(): T` is a type, with no body or `end`.
                    push = func = !(teal && type_position(s, (size_t)sp[i].col));
                } else if ((teal && (word_is(w, wl, "record") || word_is(w, wl, "enum")
                                 || word_is(w, wl, "interface")))) {
                    push = func = true;
                } else if (word_is(w, wl, "do") || word_is(w, wl, "repeat")) {
                    push = true;
                } else if (word_is(w, wl, "then")) {
                    push = !after_elseif;
                    after_elseif = false;
                } else if (word_is(w, wl, "elseif")) {
                    after_elseif = true;
                } else if (word_is(w, wl, "end") || word_is(w, wl, "until")) {
                    if (over > 0) {
                        over--;
                    } else if (depth > 0) {
                        depth--;
                        if (stack[depth].func)
                            add(o, stack[depth].line, l);
                    }
                }
                if (push) {
                    if (depth < LUA_DEPTH) {
                        stack[depth].line = l;
                        stack[depth].func = func;
                        depth++;
                    } else {
                        over++;
                    }
                }
            }
        }
    }
}

// ---- C ----

static void scan_c(code_syn *syn, const code_buf *b, out_t *o)
{
    int depth = 0, start = 0, skip_until = -1;
    int lines = code_buf_lines(b);
    for (int l = 0; l < lines; l++) {
        size_t len;
        const char *s = code_buf_line(b, l, &len);
        size_t first = 0;
        while (first < len && blank(s[first]))
            first++;
        bool directive = first < len && s[first] == '#';
        const code_span *sp;
        int ns = code_syn_spans(syn, b, l, &sp);
        for (int i = 0; i < ns; i++) {
            if (sp[i].cls == UI_CODE_COMMENT && l > skip_until) {
                const char *t = s + sp[i].col;
                int tl = sp[i].len;
                if (tl < 2 || t[0] != '/' || t[1] != '*')
                    continue;
                bool closed = false;
                for (int k = 2; k + 1 < tl && !closed; k++)
                    closed = t[k] == '*' && t[k + 1] == '/';
                if (!closed) {
                    int e = line_with(b, l, "*/", 2);
                    add(o, l, e);
                    skip_until = e;
                }
            } else if (sp[i].cls == UI_CODE_OPERATOR && !directive) {
                for (int k = sp[i].col; k < sp[i].col + sp[i].len; k++) {
                    if (s[k] == '{') {
                        if (depth++ == 0) {
                            start = l;
                            // Allman: the brace alone on its line folds from the line above
                            if ((size_t)k == first && l > 0) {
                                size_t pl;
                                const char *p = code_buf_line(b, l - 1, &pl);
                                size_t j = 0;
                                while (j < pl && blank(p[j]))
                                    j++;
                                if (j < pl)
                                    start = l - 1;
                            }
                        }
                    } else if (s[k] == '}' && depth > 0) {
                        if (--depth == 0)
                            add(o, start, l);
                    }
                }
            }
        }
    }
}

// ---- Markdown ----

static void scan_md(code_syn *syn, const code_buf *b, out_t *o)
{
    struct { int line, level; } stack[7];
    int depth = 0, lines = code_buf_lines(b);
    for (int l = 0; l < lines; l++) {
        const code_span *sp;
        int ns = code_syn_spans(syn, b, l, &sp);
        if (ns < 1 || sp[0].cls != UI_CODE_HEADING)
            continue;
        size_t len;
        const char *s = code_buf_line(b, l, &len);
        if (s[sp[0].col] != '#')
            continue;   // a setext underline
        int level = 0;
        while (sp[0].col + level < (int)len && s[sp[0].col + level] == '#')
            level++;
        while (depth > 0 && stack[depth - 1].level >= level) {
            depth--;
            add(o, stack[depth].line, l - 1);
        }
        stack[depth].line = l;
        stack[depth].level = level;
        depth++;
    }
    while (depth > 0) {
        depth--;
        add(o, stack[depth].line, lines - 1);
    }
}

int code_fold_scan(code_syn *syn, const code_buf *b, code_range **out)
{
    out_t o = { 0 };
    const code_lang *lang = code_syn_lang(syn);
    *out = NULL;
    if (lang == NULL)
        return 0;
    if (strcmp(lang->name, "lua") == 0)
        scan_lua(syn, b, &o, false);
    else if (strcmp(lang->name, "teal") == 0)
        scan_lua(syn, b, &o, true);
    else if (strcmp(lang->name, "c") == 0)
        scan_c(syn, b, &o);
    else if (strcmp(lang->name, "markdown") == 0)
        scan_md(syn, b, &o);
    if (o.oom) {
        free(o.r);
        return -1;
    }
    if (o.n > 1)
        qsort(o.r, (size_t)o.n, sizeof *o.r, cmp);
    *out = o.r;
    return o.n;
}
