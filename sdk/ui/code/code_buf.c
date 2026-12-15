// code_buf.c: the text model of the code editor (see code_buf.h).
//
// Text is an array of lines (no '\n' stored, each NUL-ended for easy scanning).
// Every change goes through splice(), which rebuilds only the lines it touches
// and reports them to the change hook. The undo history is a list of steps; a
// step is a list of records {a, removed text, inserted text}: undoing a record
// replaces what it inserted (from a) by what it removed. End positions are not
// stored, they follow from a and the texts (advance()).
#include "code_buf.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

#include "ui_internal.h"   // ui__utf8_next, ui__utf8_prev

typedef struct {
    char *s;
    size_t len;
} line_t;

typedef struct {
    ui_code_pos a;
    char *rem, *ins;
    size_t rem_len, ins_len;
} rec_t;

typedef struct {
    rec_t *r;
    int n, cap;
    size_t bytes;
} step_t;

enum { RUN_NONE, RUN_TYPE, RUN_DELETE };

struct code_buf {
    line_t *line;
    int n, cap;

    step_t *step;
    int nsteps, scap;
    int cur;          // steps applied (0..nsteps)
    int saved;        // value of cur at the save point; -1: none
    size_t bytes;     // total of the steps' bytes
    int run;          // RUN_*: the newest step may still take merges
    int grp;          // group nesting depth
    bool grp_step;    // the open group has created its step

    void (*hook)(void *u, int line, int old_n, int new_n);
    void *hook_u;
};

static bool is_word(unsigned char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'
           || c >= 0x80;
}

static bool is_blank(unsigned char c)
{
    return c == ' ' || c == '\t';
}

// 0 word, 1 blank, 2 other.
static int char_class(unsigned char c)
{
    return is_word(c) ? 0 : is_blank(c) ? 1 : 2;
}

// ---- lines ---------------------------------------------------------------

static char *dup_n(const char *s, size_t n)
{
    char *p = malloc(n + 1);
    if (p == NULL)
        return NULL;
    memcpy(p, s, n);
    p[n] = '\0';
    return p;
}

static void free_lines(line_t *l, int n)
{
    for (int i = 0; i < n; i++)
        free(l[i].s);
}

// Splits s (no '\r') on '\n' into a new array of lines; NULL on ENOMEM.
static line_t *split(const char *s, size_t len, int *count)
{
    int n = 1;
    for (size_t i = 0; i < len; i++)
        if (s[i] == '\n')
            n++;
    line_t *l = calloc((size_t)n, sizeof *l);
    if (l == NULL)
        return NULL;
    size_t start = 0;
    int k = 0;
    for (size_t i = 0; i <= len; i++) {
        if (i == len || s[i] == '\n') {
            l[k].len = i - start;
            l[k].s = dup_n(s + start, i - start);
            if (l[k].s == NULL) {
                free_lines(l, k);
                free(l);
                return NULL;
            }
            k++;
            start = i + 1;
        }
    }
    *count = n;
    return l;
}

code_buf *code_buf_new(void)
{
    code_buf *b = calloc(1, sizeof *b);
    if (b == NULL)
        return NULL;
    b->line = calloc(1, sizeof *b->line);
    if (b->line != NULL)
        b->line[0].s = dup_n("", 0);
    if (b->line == NULL || b->line[0].s == NULL) {
        free(b->line);
        free(b);
        return NULL;
    }
    b->n = b->cap = 1;
    return b;
}

static void free_step(step_t *st)
{
    for (int i = 0; i < st->n; i++) {
        free(st->r[i].rem);
        free(st->r[i].ins);
    }
    free(st->r);
}

static void history_clear(code_buf *b)
{
    for (int i = 0; i < b->nsteps; i++)
        free_step(&b->step[i]);
    b->nsteps = b->cur = 0;
    b->bytes = 0;
    b->run = RUN_NONE;
    b->grp_step = false;
}

void code_buf_free(code_buf *b)
{
    if (b == NULL)
        return;
    history_clear(b);
    free(b->step);
    free_lines(b->line, b->n);
    free(b->line);
    free(b);
}

static void changed(code_buf *b, int line, int old_n, int new_n)
{
    if (b->hook != NULL)
        b->hook(b->hook_u, line, old_n, new_n);
}

int code_buf_set(code_buf *b, const char *s, size_t len, size_t *replaced)
{
    // Padded copy: the UTF-8 helpers look up to 3 bytes ahead and stop at NUL.
    char *tmp = malloc(len + 4);
    char *out = malloc(len * 3 + 1);
    if (tmp == NULL || out == NULL) {
        free(tmp);
        free(out);
        errno = ENOMEM;
        return -1;
    }
    memcpy(tmp, s, len);
    memset(tmp + len, 0, 4);
    size_t o = 0, bad = 0;
    for (size_t i = 0; i < len;) {
        unsigned char c = (unsigned char)tmp[i];
        if (c == '\r') {
            i++;
        } else if (c < 0x80 && c != 0) {
            out[o++] = (char)c;
            i++;
        } else {
            size_t n = c == 0 ? 1 : ui__utf8_next(tmp, i) - i;
            if (c == 0 || n == 1) {   // NUL or invalid byte
                out[o++] = (char)0xEF;
                out[o++] = (char)0xBF;
                out[o++] = (char)0xBD;
                bad++;
                i++;
            } else {
                memcpy(out + o, tmp + i, n);
                o += n;
                i += n;
            }
        }
    }
    free(tmp);
    int count = 0;
    line_t *l = split(out, o, &count);
    free(out);
    if (l == NULL) {
        errno = ENOMEM;
        return -1;
    }
    int old_n = b->n;
    free_lines(b->line, b->n);
    free(b->line);
    b->line = l;
    b->n = b->cap = count;
    history_clear(b);
    b->saved = 0;
    if (replaced != NULL)
        *replaced = bad;
    changed(b, 0, old_n, count);
    return 0;
}

char *code_buf_text(const code_buf *b, size_t *len)
{
    size_t total = 0;
    for (int i = 0; i < b->n; i++)
        total += b->line[i].len + 1;
    char *t = malloc(total);   // n lines, n-1 separators, plus the NUL
    if (t == NULL)
        return NULL;
    size_t o = 0;
    for (int i = 0; i < b->n; i++) {
        memcpy(t + o, b->line[i].s, b->line[i].len);
        o += b->line[i].len;
        if (i < b->n - 1)
            t[o++] = '\n';
    }
    t[o] = '\0';
    if (len != NULL)
        *len = o;
    return t;
}

int code_buf_lines(const code_buf *b)
{
    return b->n;
}

const char *code_buf_line(const code_buf *b, int n, size_t *len)
{
    if (n < 0 || n >= b->n)
        return NULL;
    if (len != NULL)
        *len = b->line[n].len;
    return b->line[n].s;
}

// ---- positions -----------------------------------------------------------

ui_code_pos code_buf_clamp(const code_buf *b, ui_code_pos p)
{
    if (p.line < 0)
        p.line = 0;
    if (p.line >= b->n)
        p.line = b->n - 1;
    const line_t *l = &b->line[p.line];
    if (p.col < 0)
        p.col = 0;
    if ((size_t)p.col > l->len)
        p.col = (int)l->len;
    while (p.col > 0 && ((unsigned char)l->s[p.col] & 0xC0) == 0x80)
        p.col--;
    return p;
}

int code_buf_cmp(ui_code_pos a, ui_code_pos b)
{
    if (a.line != b.line)
        return a.line < b.line ? -1 : 1;
    return a.col < b.col ? -1 : a.col > b.col ? 1 : 0;
}

ui_code_pos code_buf_next(const code_buf *b, ui_code_pos p)
{
    p = code_buf_clamp(b, p);
    const line_t *l = &b->line[p.line];
    if ((size_t)p.col < l->len)
        p.col = (int)ui__utf8_next(l->s, (size_t)p.col);
    else if (p.line < b->n - 1) {
        p.line++;
        p.col = 0;
    }
    return p;
}

ui_code_pos code_buf_prev(const code_buf *b, ui_code_pos p)
{
    p = code_buf_clamp(b, p);
    if (p.col > 0)
        p.col = (int)ui__utf8_prev(b->line[p.line].s, (size_t)p.col);
    else if (p.line > 0) {
        p.line--;
        p.col = (int)b->line[p.line].len;
    }
    return p;
}

ui_code_pos code_buf_word_next(const code_buf *b, ui_code_pos p)
{
    p = code_buf_clamp(b, p);
    const line_t *l = &b->line[p.line];
    size_t i = (size_t)p.col;
    if (i >= l->len)
        return code_buf_next(b, p);
    while (i < l->len && is_word((unsigned char)l->s[i]))
        i++;
    while (i < l->len && !is_word((unsigned char)l->s[i]))
        i++;
    p.col = (int)i;
    return p;
}

ui_code_pos code_buf_word_prev(const code_buf *b, ui_code_pos p)
{
    p = code_buf_clamp(b, p);
    if (p.col == 0)
        return code_buf_prev(b, p);
    const line_t *l = &b->line[p.line];
    size_t i = (size_t)p.col;
    while (i > 0 && !is_word((unsigned char)l->s[i - 1]))
        i--;
    while (i > 0 && is_word((unsigned char)l->s[i - 1]))
        i--;
    p.col = (int)i;
    return p;
}

void code_buf_word_at(const code_buf *b, ui_code_pos p, ui_code_pos *from, ui_code_pos *to)
{
    p = code_buf_clamp(b, p);
    const line_t *l = &b->line[p.line];
    size_t i = (size_t)p.col;
    *from = *to = p;
    if (l->len == 0)
        return;
    if (i == l->len)   // past the end: the character before
        i--;
    int cls = char_class((unsigned char)l->s[i]);
    size_t lo = i, hi = i;
    while (lo > 0 && char_class((unsigned char)l->s[lo - 1]) == cls)
        lo--;
    while (hi < l->len && char_class((unsigned char)l->s[hi]) == cls)
        hi++;
    from->col = (int)lo;
    to->col = (int)hi;
}

// The position after text s (len bytes) that starts at a.
static ui_code_pos advance(ui_code_pos a, const char *s, size_t len)
{
    size_t last = 0;   // index after the last '\n'
    for (size_t i = 0; i < len; i++) {
        if (s[i] == '\n') {
            a.line++;
            last = i + 1;
            a.col = 0;
        }
    }
    a.col += (int)(len - last);
    return a;
}

// ---- raw edits -----------------------------------------------------------

// The text of [a, e) (both inside the text, a <= e), malloc'd and NUL-ended; *len (may be
// NULL) is its length. NULL: out of memory.
char *code_buf_range(const code_buf *b, ui_code_pos a, ui_code_pos e, size_t *len)
{
    size_t total = 0;
    for (int i = a.line; i <= e.line; i++) {
        size_t from = i == a.line ? (size_t)a.col : 0;
        size_t to = i == e.line ? (size_t)e.col : b->line[i].len + 1;   // +1: the '\n'
        total += to - from;
    }
    char *t = malloc(total + 1);
    if (t == NULL)
        return NULL;
    size_t o = 0;
    for (int i = a.line; i <= e.line; i++) {
        size_t from = i == a.line ? (size_t)a.col : 0;
        size_t to = i == e.line ? (size_t)e.col : b->line[i].len;
        memcpy(t + o, b->line[i].s + from, to - from);
        o += to - from;
        if (i < e.line)
            t[o++] = '\n';
    }
    t[o] = '\0';
    if (len != NULL)
        *len = o;
    return t;
}

// Replaces [a, e) by s. Positions are clamped and ordered. -1 on ENOMEM, with
// the text untouched.
static int splice(code_buf *b, ui_code_pos a, ui_code_pos e, const char *s, size_t slen,
                  ui_code_pos *end)
{
    const line_t *first = &b->line[a.line], *lastl = &b->line[e.line];
    size_t pre = (size_t)a.col, suf = lastl->len - (size_t)e.col;
    size_t joined_len = pre + slen + suf;
    char *joined = malloc(joined_len + 1);
    if (joined == NULL)
        return errno = ENOMEM, -1;
    memcpy(joined, first->s, pre);
    memcpy(joined + pre, s, slen);
    memcpy(joined + pre + slen, lastl->s + e.col, suf);
    int k = 0;
    line_t *nl = split(joined, joined_len, &k);
    free(joined);
    if (nl == NULL)
        return errno = ENOMEM, -1;
    int m = e.line - a.line + 1;
    int new_n = b->n - m + k;
    if (new_n > b->cap) {
        line_t *grown = realloc(b->line, (size_t)new_n * sizeof *grown);
        if (grown == NULL) {
            free_lines(nl, k);
            free(nl);
            return errno = ENOMEM, -1;
        }
        b->line = grown;
        b->cap = new_n;
    }
    free_lines(b->line + a.line, m);
    memmove(b->line + a.line + k, b->line + e.line + 1, (size_t)(b->n - e.line - 1) * sizeof *b->line);
    memcpy(b->line + a.line, nl, (size_t)k * sizeof *nl);
    free(nl);
    b->n = new_n;
    if (end != NULL)
        *end = advance(a, s, slen);
    changed(b, a.line, m, k);
    return 0;
}

// ---- history -------------------------------------------------------------

static void drop_redo(code_buf *b)
{
    for (int i = b->cur; i < b->nsteps; i++) {
        b->bytes -= b->step[i].bytes;
        free_step(&b->step[i]);
    }
    b->nsteps = b->cur;
    if (b->saved > b->cur)
        b->saved = -1;
}

static void trim_history(code_buf *b)
{
    while (b->bytes > CODE_UNDO_CAP && b->nsteps > 1) {
        b->bytes -= b->step[0].bytes;
        free_step(&b->step[0]);
        memmove(b->step, b->step + 1, (size_t)(b->nsteps - 1) * sizeof *b->step);
        b->nsteps--;
        b->cur--;
        b->saved = b->saved <= 0 ? -1 : b->saved - 1;   // 0 was the state before the dropped step
    }
}

static int new_step(code_buf *b)
{
    if (b->nsteps == b->scap) {
        int cap = b->scap ? b->scap * 2 : 16;
        step_t *s = realloc(b->step, (size_t)cap * sizeof *s);
        if (s == NULL)
            return -1;
        b->step = s;
        b->scap = cap;
    }
    b->step[b->nsteps] = (step_t){0};
    b->nsteps++;
    b->cur = b->nsteps;
    return 0;
}

// Appends the record to the newest step. Takes ownership of rem and ins.
static int push_rec(code_buf *b, rec_t r)
{
    step_t *st = &b->step[b->nsteps - 1];
    if (st->n == st->cap) {
        int cap = st->cap ? st->cap * 2 : 4;
        rec_t *p = realloc(st->r, (size_t)cap * sizeof *p);
        if (p == NULL)
            return -1;
        st->r = p;
        st->cap = cap;
    }
    st->r[st->n++] = r;
    st->bytes += r.rem_len + r.ins_len;
    b->bytes += r.rem_len + r.ins_len;
    return 0;
}

// Tries to fold the edit into the newest record of the open run. Takes
// ownership of rem/ins when it returns true.
static bool try_merge(code_buf *b, int kind, ui_code_pos a, char *rem, size_t rem_len, char *ins,
                      size_t ins_len)
{
    if (b->run != kind + 1 || b->nsteps == 0 || b->cur != b->nsteps || b->grp > 0)
        return false;
    step_t *st = &b->step[b->nsteps - 1];
    rec_t *last = &st->r[st->n - 1];
    if (kind == CODE_EDIT_TYPE) {
        if (rem_len != 0 || last->ins_len == 0)
            return false;
        ui_code_pos at = advance(last->a, last->ins, last->ins_len);
        if (code_buf_cmp(a, at) != 0)
            return false;
        // A blank after a word starts a new step: "foo bar" is "foo" + " bar".
        unsigned char prev = (unsigned char)last->ins[last->ins_len - 1];
        unsigned char next = (unsigned char)ins[0];
        bool prev_blank = is_blank(prev) || prev == '\n', next_blank = is_blank(next) || next == '\n';
        if (next_blank && !prev_blank)
            return false;
        char *p = realloc(last->ins, last->ins_len + ins_len + 1);
        if (p == NULL)
            return false;
        memcpy(p + last->ins_len, ins, ins_len + 1);
        last->ins = p;
        last->ins_len += ins_len;
        st->bytes += ins_len;
        b->bytes += ins_len;
        free(ins);
        free(rem);
        return true;
    }
    // DELETE: backspace (the new range ends where the last began) or Delete
    // (it begins where the last began).
    if (ins_len != 0 || last->ins_len != 0)
        return false;
    ui_code_pos e = advance(a, rem, rem_len);
    char *p = malloc(last->rem_len + rem_len + 1);
    if (p == NULL)
        return false;
    if (code_buf_cmp(e, last->a) == 0) {
        memcpy(p, rem, rem_len);
        memcpy(p + rem_len, last->rem, last->rem_len + 1);
        last->a = a;
    } else if (code_buf_cmp(a, last->a) == 0) {
        memcpy(p, last->rem, last->rem_len);
        memcpy(p + last->rem_len, rem, rem_len + 1);
    } else {
        free(p);
        return false;
    }
    free(last->rem);
    last->rem = p;
    last->rem_len += rem_len;
    st->bytes += rem_len;
    b->bytes += rem_len;
    free(rem);
    free(ins);
    return true;
}

// Records an edit that is already applied. On ENOMEM the history is dropped
// (the edit stands, the buffer is then modified with no way back).
static void record(code_buf *b, int kind, ui_code_pos a, char *rem, size_t rem_len, char *ins,
                   size_t ins_len)
{
    drop_redo(b);
    if (b->cur == b->nsteps && b->grp == 0 && kind != CODE_EDIT_BLOCK) {
        bool pure = kind == CODE_EDIT_TYPE ? rem_len == 0 && ins_len > 0 : ins_len == 0;
        if (!pure)
            kind = CODE_EDIT_BLOCK;
    }
    if (b->grp == 0 && kind != CODE_EDIT_BLOCK && try_merge(b, kind, a, rem, rem_len, ins, ins_len)) {
        trim_history(b);
        return;
    }
    bool fresh = true;
    if (b->grp > 0) {
        fresh = !b->grp_step;
        b->grp_step = true;
    }
    rec_t r = {a, rem, ins, rem_len, ins_len};
    if ((fresh && new_step(b) != 0) || push_rec(b, r) != 0) {
        free(rem);
        free(ins);
        history_clear(b);
        b->saved = -1;
        return;
    }
    b->run = b->grp > 0 || kind == CODE_EDIT_BLOCK ? RUN_NONE : kind + 1;
    trim_history(b);
}

int code_buf_replace(code_buf *b, ui_code_pos a, ui_code_pos bpos, const char *s, int kind,
                     ui_code_pos *end)
{
    a = code_buf_clamp(b, a);
    bpos = code_buf_clamp(b, bpos);
    if (code_buf_cmp(a, bpos) > 0) {
        ui_code_pos t = a;
        a = bpos;
        bpos = t;
    }
    size_t slen = strlen(s);
    char *ins = malloc(slen + 1);
    char *rem = NULL;
    size_t rem_len = 0;
    if (ins == NULL)
        return errno = ENOMEM, -1;
    size_t o = 0;
    for (size_t i = 0; i < slen; i++)
        if (s[i] != '\r')
            ins[o++] = s[i];
    ins[o] = '\0';
    slen = o;
    rem = code_buf_range(b, a, bpos, &rem_len);
    if (rem == NULL) {
        free(ins);
        return errno = ENOMEM, -1;
    }
    if (rem_len == 0 && slen == 0) {   // nothing to do
        free(ins);
        free(rem);
        if (end != NULL)
            *end = a;
        return 0;
    }
    if (splice(b, a, bpos, ins, slen, end) != 0) {
        free(ins);
        free(rem);
        return -1;
    }
    record(b, kind, a, rem, rem_len, ins, slen);
    return 0;
}

void code_buf_break_run(code_buf *b)
{
    b->run = RUN_NONE;
}

void code_buf_group_begin(code_buf *b)
{
    if (b->grp++ == 0) {
        b->run = RUN_NONE;
        b->grp_step = false;
    }
}

void code_buf_group_end(code_buf *b)
{
    if (b->grp > 0 && --b->grp == 0) {
        b->run = RUN_NONE;
        b->grp_step = false;
    }
}

int code_buf_undo(code_buf *b, ui_code_pos *sel_a, ui_code_pos *sel_b)
{
    if (b->cur == 0)
        return 0;
    step_t *st = &b->step[b->cur - 1];
    b->run = RUN_NONE;
    for (int i = st->n - 1; i >= 0; i--) {
        rec_t *r = &st->r[i];
        ui_code_pos e = advance(r->a, r->ins, r->ins_len);
        if (splice(b, r->a, e, r->rem, r->rem_len, sel_b) != 0) {
            history_clear(b);
            b->saved = -1;
            return -1;
        }
        if (sel_a != NULL)
            *sel_a = r->a;
    }
    b->cur--;
    return 1;
}

int code_buf_redo(code_buf *b, ui_code_pos *sel_a, ui_code_pos *sel_b)
{
    if (b->cur == b->nsteps)
        return 0;
    step_t *st = &b->step[b->cur];
    b->run = RUN_NONE;
    for (int i = 0; i < st->n; i++) {
        rec_t *r = &st->r[i];
        ui_code_pos e = advance(r->a, r->rem, r->rem_len), end;
        if (splice(b, r->a, e, r->ins, r->ins_len, &end) != 0) {
            history_clear(b);
            b->saved = -1;
            return -1;
        }
        if (sel_a != NULL)
            *sel_a = end;
        if (sel_b != NULL)
            *sel_b = end;
    }
    b->cur++;
    return 1;
}

bool code_buf_can_undo(const code_buf *b)
{
    return b->cur > 0;
}

bool code_buf_can_redo(const code_buf *b)
{
    return b->cur < b->nsteps;
}

bool code_buf_modified(const code_buf *b)
{
    return b->cur != b->saved;
}

void code_buf_set_saved(code_buf *b, bool saved)
{
    b->saved = saved ? b->cur : -1;
    b->run = RUN_NONE;   // typing after a save must not merge into the saved step
}

void code_buf_on_change(code_buf *b, void (*fn)(void *u, int line, int old_n, int new_n), void *u)
{
    b->hook = fn;
    b->hook_u = u;
}

// ---- find ----------------------------------------------------------------

static bool match_at(const line_t *l, size_t i, const char *nd, size_t nlen, unsigned flags)
{
    for (size_t k = 0; k < nlen; k++) {
        unsigned char x = (unsigned char)l->s[i + k], y = (unsigned char)nd[k];
        if (flags & CODE_FIND_ICASE) {
            if (x >= 'A' && x <= 'Z')
                x += 'a' - 'A';
            if (y >= 'A' && y <= 'Z')
                y += 'a' - 'A';
        }
        if (x != y)
            return false;
    }
    if (flags & CODE_FIND_WORD) {
        if (i > 0 && is_word((unsigned char)l->s[i - 1]))
            return false;
        if (i + nlen < l->len && is_word((unsigned char)l->s[i + nlen]))
            return false;
    }
    return true;
}

// The first match starting at or after `from` (forward), or the last one
// starting before `limit` (backward); -1 if none.
static long find_in_line(const line_t *l, const char *nd, size_t nlen, unsigned flags, size_t from,
                         size_t limit)
{
    if (nlen > l->len)
        return -1;
    size_t max = l->len - nlen;   // the last possible start
    if (flags & CODE_FIND_BACKWARD) {
        if (limit == 0)
            return -1;
        for (size_t i = limit - 1 < max ? limit - 1 : max;; i--) {
            if (match_at(l, i, nd, nlen, flags))
                return (long)i;
            if (i == 0)
                break;
        }
        return -1;
    }
    for (size_t i = from; i <= max; i++)
        if (match_at(l, i, nd, nlen, flags))
            return (long)i;
    return -1;
}

int code_buf_find(const code_buf *b, const char *needle, ui_code_pos p, unsigned flags,
                  ui_code_pos *from, ui_code_pos *to, bool *wrapped)
{
    size_t nlen = strlen(needle);
    if (nlen == 0 || strchr(needle, '\n') != NULL)
        return errno = EINVAL, -1;
    p = code_buf_clamp(b, p);
    bool back = flags & CODE_FIND_BACKWARD;
    if (wrapped != NULL)
        *wrapped = false;
    // 2 passes: from p to the end of the text, then (wrapped) the rest.
    for (int pass = 0; pass < 2; pass++) {
        int first = back ? (pass == 0 ? p.line : b->n - 1) : (pass == 0 ? p.line : 0);
        int step = back ? -1 : 1;
        int last = back ? (pass == 0 ? 0 : p.line) : (pass == 0 ? b->n - 1 : p.line);
        for (int i = first; back ? i >= last : i <= last; i += step) {
            const line_t *l = &b->line[i];
            size_t lo = pass == 0 && i == p.line ? (size_t)p.col : 0;
            size_t limit = pass == 0 && i == p.line ? (size_t)p.col : l->len;
            long c = find_in_line(l, needle, nlen, flags, lo, limit);
            if (c >= 0) {
                *from = (ui_code_pos){i, (int)c};
                *to = (ui_code_pos){i, (int)(c + (long)nlen)};
                if (wrapped != NULL)
                    *wrapped = pass == 1;
                return 1;
            }
        }
    }
    return 0;
}

int code_buf_replace_all(code_buf *b, const char *needle, const char *repl, unsigned flags)
{
    size_t nlen = strlen(needle);
    if (nlen == 0 || strchr(needle, '\n') != NULL)
        return errno = EINVAL, -1;
    if (repl == NULL)
        repl = "";
    flags &= ~(unsigned)CODE_FIND_BACKWARD;
    int count = 0, rc = 0;
    code_buf_group_begin(b);
    ui_code_pos p = {0, 0};
    while (p.line < b->n) {
        long c = find_in_line(&b->line[p.line], needle, nlen, flags, (size_t)p.col, 0);
        if (c < 0) {
            p = (ui_code_pos){p.line + 1, 0};
            continue;
        }
        ui_code_pos from = {p.line, (int)c}, to = {p.line, (int)(c + (long)nlen)};
        if (code_buf_replace(b, from, to, repl, CODE_EDIT_BLOCK, &p) != 0) {
            rc = -1;
            break;
        }
        count++;
    }
    code_buf_group_end(b);
    return rc != 0 ? -1 : count;
}
