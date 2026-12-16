// The highlighting cache of the code editor (9.2.19b): one end state per line,
// rescanned lazily from the first line a change touched, stopping as soon as a
// line ends in the state it had before (everything after it is still right).
// Also the helpers the scanners share.
#include "code_syntax.h"

#include <stdlib.h>
#include <string.h>

#define STATE_UNKNOWN 0xFFFF   // never a real state
#define MAX_SPANS 128          // per painted line; the rest of a longer one stays plain

struct code_syn {
    const code_lang *lang;
    uint16_t *ends;            // state at the end of each line
    int n, cap;                // entries in use, allocated
    int valid;                 // lines [0, valid) have a trusted end state
    int edit_end;              // the first line after the edited ranges awaiting a rescan
    int resume, resume_end;    // an older range still to rescan, after the current one
                               // ([resume, resume_end), resume -1: none)
    bool failed;               // out of memory: no highlighting until the language is set again
    int span_line;             // the line `spans` holds, -1: none
    int span_n;
    code_span spans[MAX_SPANS];
    unsigned long scanned;
};

// Palette indices of the card (ui_color.c names them): on the white field.
// Not theme roles: the palette has no dark cyan or dark gray, so builtins are
// violet and emphasis dark orange.
enum { BLUE = 3, DARK_GREEN = 2, RED = 8, MAGENTA = 9, DARK_ORANGE = 10, VIOLET = 11 };

const code_class_style code_default_style[UI_CODE_CLASS_COUNT] = {
    [UI_CODE_NORMAL] = { -1, false },
    [UI_CODE_KEYWORD] = { BLUE, true },
    [UI_CODE_BUILTIN] = { VIOLET, false },
    [UI_CODE_STRING] = { RED, false },
    [UI_CODE_NUMBER] = { MAGENTA, false },
    [UI_CODE_COMMENT] = { DARK_GREEN, false },
    [UI_CODE_OPERATOR] = { -1, false },
    [UI_CODE_HEADING] = { BLUE, true },
    [UI_CODE_EMPHASIS] = { DARK_ORANGE, false },
    [UI_CODE_CODE] = { RED, false },
    [UI_CODE_LINK] = { BLUE, false },
    [UI_CODE_TYPE] = { DARK_ORANGE, false },
};

// ---- Helpers for the scanners ----

size_t code_scan_number(const char *s, size_t len, size_t i)
{
    bool hex = i + 1 < len && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X');
    size_t j = i;
    while (j < len) {
        char c = s[j];
        if ((c == 'e' || c == 'E') && !hex && j + 1 < len && (s[j + 1] == '+' || s[j + 1] == '-')) {
            j += 2;
        } else if ((c == 'p' || c == 'P') && hex && j + 1 < len
                   && (s[j + 1] == '+' || s[j + 1] == '-')) {
            j += 2;
        } else if (c == '.' ? !(j + 1 < len && s[j + 1] == '.')
                            : (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z')
                                  || (c >= 'A' && c <= 'Z') || c == '_') {
            j++;
        } else {
            break;
        }
    }
    return j;
}

bool code_word_in(const char *const *table, size_t count, const char *s, size_t n)
{
    size_t lo = 0, hi = count;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        int c = strncmp(s, table[mid], n);
        if (c == 0 && table[mid][n] != '\0')
            c = -1;
        if (c == 0)
            return true;
        if (c < 0)
            hi = mid;
        else
            lo = mid + 1;
    }
    return false;
}

const code_lang *code_lang_find(const char *name)
{
    const code_lang *all[] = { &code_lang_lua, &code_lang_teal, &code_lang_c, &code_lang_md };
    for (size_t i = 0; name != NULL && i < sizeof all / sizeof all[0]; i++)
        if (strcmp(all[i]->name, name) == 0)
            return all[i];
    return NULL;
}

// ---- The cache ----

code_syn *code_syn_new(void)
{
    code_syn *c = calloc(1, sizeof *c);
    if (c != NULL) {
        c->span_line = -1;
        c->resume = -1;
    }
    return c;
}

void code_syn_free(code_syn *c)
{
    if (c == NULL)
        return;
    free(c->ends);
    free(c);
}

const code_lang *code_syn_lang(const code_syn *c)
{
    return c->lang;
}

unsigned long code_syn_scanned(const code_syn *c)
{
    return c->scanned;
}

void code_syn_set_lang(code_syn *c, const code_lang *lang)
{
    c->lang = lang;
    c->valid = 0;
    c->edit_end = 0;
    c->resume = -1;
    c->n = 0;
    c->failed = false;
    c->span_line = -1;
}

static bool grow(code_syn *c, int n)
{
    if (n <= c->cap)
        return true;
    int cap = c->cap > 0 ? c->cap : 64;
    while (cap < n)
        cap *= 2;
    uint16_t *e = realloc(c->ends, (size_t)cap * sizeof *e);
    if (e == NULL)
        return false;
    c->ends = e;
    c->cap = cap;
    return true;
}

void code_syn_changed(code_syn *c, int line, int old_n, int new_n)
{
    c->span_line = -1;
    if (c->lang == NULL || c->failed)
        return;
    if (line > c->n) {   // an edit past what was ever scanned: nothing to adjust
        return;
    }
    bool was_dirty = c->valid <= line;
    bool waiting = c->valid < c->n;   // lines not yet rescanned
    int d = new_n - old_n;
    int tail = line + old_n < c->n ? c->n - (line + old_n) : 0;
    int total = line + new_n + tail;
    if (!grow(c, total)) {
        c->failed = true;
        return;
    }
    if (tail > 0 && old_n != new_n)
        memmove(c->ends + line + new_n, c->ends + line + old_n, (size_t)tail * sizeof *c->ends);
    for (int i = old_n < new_n ? old_n : new_n; i < new_n; i++)
        c->ends[line + i] = STATE_UNKNOWN;
    c->n = total;
    if (!was_dirty) {
        // An edit before the lines still waiting for their rescan (several
        // records undone at once): they become the older range, rescanned once
        // this edit's rescan settles, instead of being taken as right.
        if (waiting) {
            int from = c->valid, to = c->edit_end > from + 1 ? c->edit_end : from + 1;
            if (c->resume >= 0 && c->resume_end > to)
                to = c->resume_end;
            c->resume = from >= line + old_n ? from + d : line + new_n;
            c->resume_end = to >= line + old_n ? to + d : line + new_n;
        }
        c->valid = line;
        c->edit_end = line + new_n;
    } else {
        int e = c->edit_end > line ? c->edit_end + d : c->edit_end;
        if (c->resume >= 0) {   // the older range joins the current one
            int r = c->resume_end > line ? c->resume_end + d : c->resume_end;
            e = r > e ? r : e;
            c->resume = -1;
        }
        c->edit_end = e > line + new_n ? e : line + new_n;
    }
}

// Scan line l from its start state; true when the stored end state was the same.
static bool scan_line(code_syn *c, const code_buf *b, int l, uint16_t in, code_span *sp, int *n,
                      int max)
{
    size_t len;
    const char *s = code_buf_line(b, l, &len);
    uint16_t out = c->lang->scan(s, len, in, sp, n, max);
    c->scanned++;
    bool same = l < c->n && c->ends[l] == out;
    if (l < c->n)
        c->ends[l] = out;
    return same;
}

// Make the end states of lines [0, line) trustworthy.
static bool ensure(code_syn *c, const code_buf *b, int line)
{
    int lines = code_buf_lines(b);
    if (c->lang == NULL || c->failed)
        return false;
    if (c->n != lines) {   // lines the hook never told us about (first use)
        if (!grow(c, lines)) {
            c->failed = true;
            return false;
        }
        for (int i = c->n; i < lines; i++)
            c->ends[i] = STATE_UNKNOWN;
        c->n = lines;
        c->edit_end = lines;
        c->resume = -1;
    }
    while (c->valid < line && c->valid < c->n) {
        int l = c->valid;
        uint16_t in = l > 0 ? c->ends[l - 1] : 0;
        int n = 0;
        bool same = scan_line(c, b, l, in, NULL, &n, 0);
        c->valid = l + 1;
        if (c->resume >= 0 && l + 1 >= c->resume) {   // reached the older range
            if (c->resume_end > c->edit_end)
                c->edit_end = c->resume_end;
            c->resume = -1;
        }
        if (same && l + 1 >= c->edit_end) {
            if (c->resume >= 0) {   // right up to the older range: rescan it next
                c->valid = c->resume;
                c->edit_end = c->resume_end;
                c->resume = -1;
                continue;
            }
            c->valid = c->n;   // the rest was right all along
            break;
        }
    }
    return true;
}

int code_syn_spans(code_syn *c, const code_buf *b, int line, const code_span **out)
{
    *out = NULL;
    if (!ensure(c, b, line))
        return 0;
    if (c->span_line != line) {
        uint16_t in = line > 0 ? c->ends[line - 1] : 0;
        int n = 0;
        size_t len;
        const char *s = code_buf_line(b, line, &len);
        if (s == NULL)
            return 0;
        c->lang->scan(s, len, in, c->spans, &n, MAX_SPANS);
        c->span_n = n;
        c->span_line = line;
    }
    *out = c->spans;
    return c->span_n;
}

int code_syn_class_at(code_syn *c, const code_buf *b, ui_code_pos p)
{
    const code_span *sp;
    int n = code_syn_spans(c, b, p.line, &sp);
    for (int i = 0; i < n; i++)
        if (p.col >= sp[i].col && p.col < sp[i].col + sp[i].len)
            return sp[i].cls;
    return UI_CODE_NORMAL;
}
