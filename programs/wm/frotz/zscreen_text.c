#include "zscreen_text.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    size_t off;             // the run starts here and lasts to the next run's off
    zs_pen pen;
} run;

typedef struct {
    char *text;
    size_t len, cap;
    run *runs;
    int nruns, runcap;
    size_t *brk;            // start offset of each wrapped line
    int nlines, brkcap;
} para;

struct zt {
    int cols, cap;
    para *p;                // paragraphs; the last is the open one
    int np, pcap;
    int total;              // wrapped lines in all
    int mark_para;          // the screen starts at this paragraph
    int dropped;
    char *tail;             // the typed line, laid out at the end of the last paragraph
    size_t tail_len;
    int tail_caret;
    zs_pen tail_pen;
    int reading;            // a line is being read (the tail may be empty): the caret shows
    size_t tail_off;        // where the tail starts in the last paragraph; valid when tail_len > 0
    int sel;                // a selection exists: sa..sb, in order
    zt_pos sa, sb;
};

uint32_t zt_utf8_decode(const char *s, size_t n, int *len)
{
    const unsigned char *u = (const unsigned char *)s;
    int need = u[0] >= 0xF0 && u[0] < 0xF8 ? 3 : u[0] >= 0xE0 ? 2 : u[0] >= 0xC0 ? 1 : 0;
    if (u[0] >= 0xF8 || (u[0] >= 0x80 && u[0] < 0xC0))
        need = 0;
    uint32_t c = need == 0 ? u[0] : need == 1 ? u[0] & 0x1F : need == 2 ? u[0] & 0x0F : u[0] & 0x07;
    if (need == 0 || (size_t)need >= n) {
        *len = 1;
        return u[0];
    }
    for (int i = 1; i <= need; i++) {
        if ((u[i] & 0xC0) != 0x80) {
            *len = 1;
            return u[0];
        }
        c = (c << 6) | (u[i] & 0x3F);
    }
    *len = need + 1;
    return c;
}

int zt_utf8_encode(uint32_t c, char *out)
{
    int n;
    if (c < 0x80) {
        out[0] = (char)c;
        n = 1;
    } else if (c < 0x800) {
        out[0] = (char)(0xC0 | (c >> 6));
        out[1] = (char)(0x80 | (c & 0x3F));
        n = 2;
    } else if (c < 0x10000) {
        out[0] = (char)(0xE0 | (c >> 12));
        out[1] = (char)(0x80 | ((c >> 6) & 0x3F));
        out[2] = (char)(0x80 | (c & 0x3F));
        n = 3;
    } else {
        out[0] = (char)(0xF0 | ((c >> 18) & 0x07));
        out[1] = (char)(0x80 | ((c >> 12) & 0x3F));
        out[2] = (char)(0x80 | ((c >> 6) & 0x3F));
        out[3] = (char)(0x80 | (c & 0x3F));
        n = 4;
    }
    out[n] = '\0';
    return n;
}

static int char_len(const char *s, size_t n)
{
    int len;
    zt_utf8_decode(s, n, &len);
    return len;
}


static void oom(void)
{
    fprintf(stderr, "frotz: out of memory in the screen's text\n");
    exit(1);
}

static void *grow(void *p, size_t n)
{
    void *q = realloc(p, n);
    if (q == NULL)
        oom();
    return q;
}


// ---- Paragraphs -------------------------------------------------------------------------

static int pen_eq(zs_pen a, zs_pen b)
{
    return a.style == b.style && a.fg == b.fg && a.bg == b.bg;
}

static void line_add(para *p, size_t start, size_t end)
{
    if (p->nlines >= p->brkcap) {
        p->brkcap = p->brkcap ? p->brkcap * 2 : 4;
        p->brk = grow(p->brk, (size_t)p->brkcap * 2 * sizeof *p->brk);
    }
    p->brk[2 * p->nlines] = start;
    p->brk[2 * p->nlines + 1] = end;
    p->nlines++;
}

// Breaks p's text into lines of at most t->cols characters: at the last space when the line
// is full (that space is not shown), else inside a word.
static void wrap(const zt *t, para *p)
{
    p->nlines = 0;
    size_t start = 0, n = p->len;
    for (;;) {
        size_t pos = start;
        long lastsp = -1;
        int cnt = 0;
        while (pos < n && cnt < t->cols) {
            if (p->text[pos] == ' ' && pos > start)
                lastsp = (long)pos;
            pos += (size_t)char_len(p->text + pos, n - pos);
            cnt++;
        }
        if (pos >= n) {
            line_add(p, start, n);
            break;
        }
        if (p->text[pos] == ' ') {
            line_add(p, start, pos);
            start = pos + 1;
            if (start >= n)
                break;              // a trailing space after a full line makes no empty line
        } else if (lastsp > 0) {
            line_add(p, start, (size_t)lastsp);
            start = (size_t)lastsp + 1;
        } else {
            line_add(p, start, pos);
            start = pos;
        }
    }
}

static void para_free(para *p)
{
    free(p->text);
    free(p->runs);
    free(p->brk);
    memset(p, 0, sizeof *p);
}

static void para_append(para *p, const char *s, size_t n, zs_pen pen)
{
    if (n == 0)
        return;
    if (p->len + n > p->cap) {
        p->cap = (p->len + n) * 2;
        p->text = grow(p->text, p->cap);
    }
    if (p->nruns == 0 || !pen_eq(p->runs[p->nruns - 1].pen, pen)) {
        if (p->nruns >= p->runcap) {
            p->runcap = p->runcap ? p->runcap * 2 : 4;
            p->runs = grow(p->runs, (size_t)p->runcap * sizeof *p->runs);
        }
        p->runs[p->nruns++] = (run){ p->len, pen };
    }
    memcpy(p->text + p->len, s, n);
    p->len += n;
}

// Cuts the first k bytes off p.
static void para_cut_front(para *p, size_t k)
{
    memmove(p->text, p->text + k, p->len - k);
    p->len -= k;
    int first = 0;
    while (first + 1 < p->nruns && p->runs[first + 1].off <= k)
        first++;
    memmove(p->runs, p->runs + first, (size_t)(p->nruns - first) * sizeof *p->runs);
    p->nruns -= first;
    for (int i = 0; i < p->nruns; i++)
        p->runs[i].off = p->runs[i].off > k ? p->runs[i].off - k : 0;
}

// Cuts p back to n bytes.
static void para_truncate(para *p, size_t n)
{
    p->len = n;
    while (p->nruns > 0 && p->runs[p->nruns - 1].off >= n)
        p->nruns--;
}

// ---- The text ---------------------------------------------------------------------------

static para *last(zt *t)
{
    return &t->p[t->np - 1];
}

// Wraps p again and keeps t->total right.
static void rewrap(zt *t, para *p)
{
    t->total -= p->nlines;
    wrap(t, p);
    t->total += p->nlines;
}

static void push_para(zt *t)
{
    if (t->np >= t->pcap) {
        t->pcap = t->pcap ? t->pcap * 2 : 16;
        t->p = grow(t->p, (size_t)t->pcap * sizeof *t->p);
    }
    memset(&t->p[t->np], 0, sizeof t->p[0]);
    t->np++;
    rewrap(t, last(t));
}

zt *zt_new(int cols, int cap)
{
    zt *t = calloc(1, sizeof *t);
    if (t == NULL)
        oom();
    t->cols = cols < 1 ? 1 : cols;
    t->cap = cap < 1 ? 1 : cap;
    push_para(t);
    return t;
}

void zt_free(zt *t)
{
    if (t == NULL)
        return;
    for (int i = 0; i < t->np; i++)
        para_free(&t->p[i]);
    free(t->p);
    free(t->tail);
    free(t);
}

static void drop_tail(zt *t)
{
    if (t->tail_len == 0)
        return;
    para *p = last(t);
    para_truncate(p, t->tail_off);
    rewrap(t, p);
}

static void apply_tail(zt *t)
{
    if (t->tail_len == 0)
        return;
    para *p = last(t);
    t->tail_off = p->len;
    para_append(p, t->tail, t->tail_len, t->tail_pen);
    rewrap(t, p);
}

// The cap: whole paragraphs go from the front; a lone paragraph over the cap loses its first lines.
static void enforce_cap(zt *t)
{
    while (t->total > t->cap && t->np > 1) {
        t->total -= t->p[0].nlines;
        t->dropped += t->p[0].nlines;
        para_free(&t->p[0]);
        memmove(&t->p[0], &t->p[1], (size_t)(t->np - 1) * sizeof t->p[0]);
        t->np--;
        if (t->mark_para > 0)
            t->mark_para--;
        if (t->sel && --t->sa.para < 0)
            t->sel = 0;
        if (t->sel)
            t->sb.para--;
    }
    if (t->np == 1 && t->total > t->cap) {
        para *p = &t->p[0];
        int k = t->total - t->cap;
        size_t cut = p->brk[2 * k];
        para_cut_front(p, cut);
        if (t->sel && t->sa.off < cut)
            t->sel = 0;
        else if (t->sel) {
            t->sa.off -= cut;
            t->sb.off -= cut;
        }
        t->tail_off = t->tail_off > cut ? t->tail_off - cut : 0;
        t->dropped += k;
        rewrap(t, p);
    }
}

void zt_set_cols(zt *t, int cols)
{
    if (cols < 1)
        cols = 1;
    if (cols == t->cols)
        return;
    t->cols = cols;
    for (int i = 0; i < t->np; i++)
        rewrap(t, &t->p[i]);
    enforce_cap(t);
}

void zt_print(zt *t, const char *s, size_t n, zs_pen pen)
{
    drop_tail(t);
    if (t->sel && n > 0 && t->sb.para == t->np - 1)
        t->sel = 0;             // the open paragraph changes under the selection
    const char *e = s + n;
    while (s < e) {
        const char *nl = memchr(s, '\n', (size_t)(e - s));
        size_t k = nl ? (size_t)(nl - s) : (size_t)(e - s);
        para_append(last(t), s, k, pen);
        if (nl) {
            rewrap(t, last(t));
            push_para(t);
            s = nl + 1;
        } else {
            s = e;
        }
    }
    rewrap(t, last(t));
    apply_tail(t);
    enforce_cap(t);
}

void zt_clear(zt *t)
{
    drop_tail(t);
    if (last(t)->len > 0)
        push_para(t);
    t->mark_para = t->np - 1;
    apply_tail(t);
    enforce_cap(t);
}

void zt_set_tail(zt *t, const char *s, int caret, zs_pen pen)
{
    drop_tail(t);
    t->reading = s != NULL;
    size_t n = s ? strlen(s) : 0;
    t->tail = grow(t->tail, n + 1);
    if (n)
        memcpy(t->tail, s, n);
    t->tail_len = n;
    t->tail_caret = caret < 0 ? 0 : caret > (int)n ? (int)n : caret;
    t->tail_pen = pen;
    apply_tail(t);
    enforce_cap(t);
}

int zt_lines(const zt *t)
{
    return t->total;
}

int zt_mark(const zt *t)
{
    int n = 0;
    for (int i = 0; i < t->mark_para; i++)
        n += t->p[i].nlines;
    return n;
}

int zt_take_dropped(zt *t)
{
    int d = t->dropped;
    t->dropped = 0;
    return d;
}

static int chars_between(const para *p, size_t from, size_t to)
{
    int c = 0;
    while (from < to) {
        from += (size_t)char_len(p->text + from, p->len - from);
        c++;
    }
    return c;
}

int zt_caret(const zt *t, int *line, int *col)
{
    if (!t->reading)
        return 0;
    const para *p = &t->p[t->np - 1];
    size_t off = t->tail_len > 0 ? t->tail_off + (size_t)t->tail_caret : p->len;
    int li = 0;
    while (li + 1 < p->nlines && off > p->brk[2 * li + 1])
        li++;
    int c = chars_between(p, p->brk[2 * li], off > p->brk[2 * li + 1] ? p->brk[2 * li + 1] : off);
    *line = t->total - p->nlines + li;
    *col = c >= t->cols ? t->cols - 1 : c;
    return 1;
}

int zt_line(const zt *t, int line, zt_span *out, int max)
{
    if (line < 0 || line >= t->total)
        return 0;
    int base = 0, i = 0;
    while (i < t->np && base + t->p[i].nlines <= line)
        base += t->p[i++].nlines;
    const para *p = &t->p[i];
    size_t start = p->brk[2 * (line - base)], end = p->brk[2 * (line - base) + 1];
    int count = 0;
    for (int r = 0; r < p->nruns; r++) {
        size_t rs = p->runs[r].off, re = r + 1 < p->nruns ? p->runs[r + 1].off : p->len;
        size_t s = rs > start ? rs : start, e = re < end ? re : end;
        if (s >= e)
            continue;
        if (count < max)
            out[count] = (zt_span){ p->text + s, e - s, chars_between(p, start, s), p->runs[r].pen };
        count++;
    }
    return count;
}

// A hash of what line `line` shows: its spans, its selected columns and the caret when it is
// on this line. The widget compares it before and after a change to repaint only the rows
// that differ (18.9.2). A line that does not exist hashes like an empty one.
uint32_t zt_line_sig(const zt *t, int line)
{
    uint32_t h = 2166136261u;
#define MIX(v) (h = (h ^ (uint32_t)(v)) * 16777619u)
    int n = zt_line(t, line, NULL, 0);
    zt_span *sp = n > 0 ? malloc((size_t)n * sizeof *sp) : NULL;
    if (sp != NULL) {
        n = zt_line(t, line, sp, n);
        for (int i = 0; i < n; i++) {
            MIX(sp[i].col);
            MIX(sp[i].pen.style);
            MIX(sp[i].pen.fg);
            MIX(sp[i].pen.bg);
            MIX(sp[i].len);
            for (size_t k = 0; k < sp[i].len; k++)
                MIX((unsigned char)sp[i].text[k]);
        }
        free(sp);
    }
    int c0, c1, cl, cc;
    if (zt_sel_cols(t, line, &c0, &c1)) {
        MIX(0x5E1);
        MIX(c0);
        MIX(c1);
    }
    if (zt_caret(t, &cl, &cc) && cl == line) {
        MIX(0xCA7);
        MIX(cc);
    }
#undef MIX
    return h;
}

// ---- The grid ---------------------------------------------------------------------------

struct zg {
    int rows, cols;
    zg_cell *c;
};

static const zg_cell BLANK = { ' ', { 0, ZS_DEFAULT, ZS_DEFAULT } };

zg *zg_new(int rows, int cols)
{
    zg *g = calloc(1, sizeof *g);
    if (g == NULL)
        oom();
    zg_resize(g, rows, cols);
    return g;
}

void zg_free(zg *g)
{
    if (g == NULL)
        return;
    free(g->c);
    free(g);
}

void zg_resize(zg *g, int rows, int cols)
{
    rows = rows < 0 ? 0 : rows;
    cols = cols < 0 ? 0 : cols;
    zg_cell *n = malloc((size_t)(rows * cols + 1) * sizeof *n);
    if (n == NULL)
        oom();
    for (int i = 0; i < rows * cols; i++)
        n[i] = BLANK;
    for (int r = 0; r < rows && r < g->rows; r++)
        for (int c = 0; c < cols && c < g->cols; c++)
            n[r * cols + c] = g->c[r * g->cols + c];
    free(g->c);
    g->c = n;
    g->rows = rows;
    g->cols = cols;
}

int zg_rows(const zg *g)
{
    return g->rows;
}

int zg_cols(const zg *g)
{
    return g->cols;
}

const zg_cell *zg_cell_at(const zg *g, int row, int col)
{
    if (row < 0 || row >= g->rows || col < 0 || col >= g->cols)
        return NULL;
    return &g->c[row * g->cols + col];
}

int zg_put(zg *g, int row, int col, const char *s, zs_pen pen)
{
    if (row < 0 || row >= g->rows || col < 0 || col >= g->cols)
        return 0;
    size_t n = strlen(s);
    while (n > 0 && col < g->cols) {
        int len;
        uint32_t ch = zt_utf8_decode(s, n, &len);
        g->c[row * g->cols + col++] = (zg_cell){ ch, pen };
        s += len;
        n -= (size_t)len;
    }
    return 1;
}

void zg_clear(zg *g, zs_pen pen)
{
    for (int i = 0; i < g->rows * g->cols; i++)
        g->c[i] = (zg_cell){ ' ', pen };
}

// ---- Selection ----------------------------------------------------------------------------

// The end of the selectable text of paragraph i: the tail is not part of it.
static size_t sel_limit(const zt *t, int i)
{
    const para *p = &t->p[i];
    return i == t->np - 1 && t->tail_len > 0 ? t->tail_off : p->len;
}

static int pos_cmp(zt_pos a, zt_pos b)
{
    if (a.para != b.para)
        return a.para < b.para ? -1 : 1;
    return a.off < b.off ? -1 : a.off > b.off;
}

// Wrapped line `line` as a paragraph and the line's index inside it.
static int locate(const zt *t, int line, int *li)
{
    int base = 0, i = 0;
    while (i < t->np && base + t->p[i].nlines <= line)
        base += t->p[i++].nlines;
    *li = line - base;
    return i;
}

int zt_hit(const zt *t, int line, int col, zt_pos *out)
{
    if (line < 0 || line >= t->total)
        return 0;
    int li;
    int i = locate(t, line, &li);
    const para *p = &t->p[i];
    size_t pos = p->brk[2 * li], end = p->brk[2 * li + 1];
    for (int c = 0; c < col && pos < end; c++)
        pos += (size_t)char_len(p->text + pos, p->len - pos);
    size_t lim = sel_limit(t, i);
    *out = (zt_pos){ i, pos > lim ? lim : pos };
    return 1;
}

static int word_char(const para *p, size_t off)
{
    unsigned char c = (unsigned char)p->text[off];
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_' ||
           c >= 0x80;
}

void zt_word(const zt *t, zt_pos pos, zt_pos *lo, zt_pos *hi)
{
    const para *p = &t->p[pos.para];
    size_t lim = sel_limit(t, pos.para), a = pos.off, b = pos.off;
    if (a < lim && word_char(p, a)) {
        while (b < lim && word_char(p, b))
            b++;
        while (a > 0 && word_char(p, a - 1))
            a--;
    } else if (a < lim) {
        b = a + (size_t)char_len(p->text + a, p->len - a);
    }
    *lo = (zt_pos){ pos.para, a };
    *hi = (zt_pos){ pos.para, b };
}

void zt_sel_set(zt *t, zt_pos a, zt_pos b)
{
    int c = pos_cmp(a, b);
    if (c == 0 || a.para < 0 || b.para < 0 || a.para >= t->np || b.para >= t->np) {
        t->sel = 0;
        return;
    }
    t->sel = 1;
    t->sa = c < 0 ? a : b;
    t->sb = c < 0 ? b : a;
}

void zt_sel_clear(zt *t)
{
    t->sel = 0;
}

int zt_sel_active(const zt *t)
{
    return t->sel;
}

int zt_sel_cols(const zt *t, int line, int *c0, int *c1)
{
    if (!t->sel || line < 0 || line >= t->total)
        return 0;
    int li;
    int i = locate(t, line, &li);
    if (i < t->sa.para || i > t->sb.para)
        return 0;
    const para *p = &t->p[i];
    size_t s = p->brk[2 * li], e = p->brk[2 * li + 1], lim = sel_limit(t, i);
    if (e > lim)
        e = lim > s ? lim : s;
    size_t lo = i == t->sa.para ? t->sa.off : 0, hi = i == t->sb.para ? t->sb.off : e;
    if (lo < s)
        lo = s;
    if (hi > e)
        hi = e;
    if (lo >= hi)
        return 0;
    *c0 = chars_between(p, s, lo);
    *c1 = chars_between(p, s, hi);
    return 1;
}

char *zt_sel_text(const zt *t)
{
    if (!t->sel)
        return NULL;
    size_t cap = 1;
    for (int i = t->sa.para; i <= t->sb.para; i++)
        cap += t->p[i].len + 1;
    char *out = malloc(cap);
    if (out == NULL)
        oom();
    size_t n = 0;
    for (int i = t->sa.para; i <= t->sb.para; i++) {
        size_t lim = sel_limit(t, i);
        size_t lo = i == t->sa.para ? t->sa.off : 0, hi = i == t->sb.para ? t->sb.off : lim;
        if (hi > lim)
            hi = lim;
        if (lo < hi) {
            memcpy(out + n, t->p[i].text + lo, hi - lo);
            n += hi - lo;
        }
        if (i < t->sb.para)
            out[n++] = '\n';
    }
    out[n] = '\0';
    return out;
}
