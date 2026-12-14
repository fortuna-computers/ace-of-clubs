// The Markdown view's selection model (9.2.18d1): points to document offsets,
// words, the selected part of each fragment and the plain text of a selection.
// Pure: no drawing. A position is a byte offset into doc.text on a code point
// boundary; a selection is [a, b). The blocks' texts abut in doc.text, so the
// functions that cross blocks work from doc.blocks and the runs.
#include "md_internal.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cp_len(const char *t, size_t left)
{
    unsigned char b = (unsigned char)t[0];
    int n = b < 0x80 ? 1 : (b & 0xE0) == 0xC0 ? 2 : (b & 0xF0) == 0xE0 ? 3 : (b & 0xF8) == 0xF0 ? 4 : 1;
    return (size_t)n > left ? (int)left : n;
}

static int cp_count(const char *t, size_t len)
{
    int n = 0;
    for (size_t i = 0; i < len; i += (size_t)cp_len(t + i, len - i)) n++;
    return n;
}

// ---- text ranges: one per non-empty block, one per non-empty table cell ----

// The byte range of runs [first, first+count); false when it holds no text.
static bool runs_range(const ui_md_doc *d, int first, int count, uint32_t *s, uint32_t *e)
{
    uint32_t lo = UINT32_MAX, hi = 0;
    for (int i = first; i < first + count; i++) {
        const ui_md_run *r = &d->runs[i];
        if (r->len == 0) continue;
        if (r->off < lo) lo = r->off;
        if (r->off + r->len > hi) hi = r->off + r->len;
    }
    if (lo >= hi) return false;
    *s = lo;
    *e = hi;
    return true;
}

// ---- pos_at ----

uint32_t ui__md_pos_at(const ui_md_layout *l, const ui_md_doc *d, int x, int y)
{
    if (l->nfrags == 0 || y < l->frags[0].y) return 0;
    int lo = ui__md_first_frag_at(l, y);
    if (lo >= l->nfrags) return (uint32_t)d->text_len;
    int limit = y;
    if (l->frags[lo].y > y) {           // a gap between lines: the next line's start
        limit = l->frags[lo].y;
        x = INT_MIN;
    }
    bool have = false;
    int prev_x = 0;
    uint32_t prev_off = 0;
    for (int k = lo; k < l->nfrags && l->frags[k].y <= limit; k++) {
        const ui_md_frag *f = &l->frags[k];
        if (f->gen) continue;
        const char *t = d->text + f->off;
        int fend = f->x + cp_count(t, f->len) * l->cw;
        if (x < f->x) {
            if (!have || x - prev_x > f->x - x) return f->off;
            return prev_off;
        }
        if (x < fend) {
            int cells = (x - f->x + l->cw / 2) / l->cw;
            uint32_t b = 0;
            for (int c = 0; c < cells && b < f->len; c++) b += (uint32_t)cp_len(t + b, f->len - b);
            return f->off + b;
        }
        have = true;
        prev_x = fend;
        prev_off = f->off + f->len;
    }
    if (have) return prev_off;
    for (int k = lo; k < l->nfrags; k++)    // only generated text on this line
        if (!l->frags[k].gen) return l->frags[k].off;
    return (uint32_t)d->text_len;
}

// ---- word_at ----

enum { W_WORD, W_BLANK, W_OTHER };

static int char_class(unsigned char c)
{
    if (c >= 0x80 || c == '_' || (c >= '0' && c <= '9') || ((c | 0x20) >= 'a' && (c | 0x20) <= 'z')) return W_WORD;
    if (c == ' ' || c == '\t' || c == '\n') return W_BLANK;
    return W_OTHER;
}

// The text range holding the code point at pos, else the one ending at pos.
static bool range_of(const ui_md_doc *d, uint32_t pos, uint32_t *s, uint32_t *e)
{
    bool before = false;
    uint32_t bs = 0, be = 0;
    for (int i = 0; i < d->nblocks; i++) {
        const ui_md_block *b = &d->blocks[i];
        int n = 1, first = b->first, count = b->count;
        const ui_md_table *t = NULL;
        if (b->kind == UI_MD_TABLE) {
            if (b->table < 0) continue;
            t = &d->tables[b->table];
            n = t->rows * t->cols;
        }
        for (int c = 0; c < n; c++) {
            if (t) { first = t->cell_first[c]; count = t->cell_count[c]; }
            uint32_t rs, re;
            if (!runs_range(d, first, count, &rs, &re)) continue;
            if (rs <= pos && pos < re) { *s = rs; *e = re; return true; }
            if (rs < pos && pos <= re) { before = true; bs = rs; be = re; }
        }
    }
    if (before) { *s = bs; *e = be; }
    return before;
}

void ui__md_word_at(const ui_md_doc *d, uint32_t pos, uint32_t *from, uint32_t *to)
{
    uint32_t s, e;
    *from = *to = pos;
    if (!range_of(d, pos, &s, &e)) return;
    uint32_t at = pos < e ? pos : pos - 1;      // the byte whose class counts
    while (at > s && ((unsigned char)d->text[at] & 0xC0) == 0x80) at--;
    int cls = char_class((unsigned char)d->text[at]);
    uint32_t a = at, b = at;
    while (a > s && char_class((unsigned char)d->text[a - 1]) == cls) a--;
    while (b < e && char_class((unsigned char)d->text[b]) == cls) b++;
    *from = a;
    *to = b;
}

// ---- frag_sel ----

bool ui__md_frag_sel(const ui_md_layout *l, int i, uint32_t a, uint32_t b, uint32_t *from, uint32_t *to)
{
    const ui_md_frag *f = &l->frags[i];
    if (!f->gen) {
        uint32_t lo = f->off > a ? f->off : a, hi = f->off + f->len < b ? f->off + f->len : b;
        if (lo >= hi) return false;
        *from = lo - f->off;
        *to = hi - f->off;
        return true;
    }
    // Generated: "]" (gen offset 1) follows the text before it; the rest
    // ("[" at 0, bullets, numbers) the text after it.
    bool sel = false;
    if (f->off == 1) {
        for (int k = i - 1; k >= 0; k--)
            if (!l->frags[k].gen) {
                uint32_t last = l->frags[k].off + l->frags[k].len;
                sel = last > a && last <= b;
                break;
            }
    } else {
        for (int k = i + 1; k < l->nfrags; k++)
            if (!l->frags[k].gen) { sel = l->frags[k].off >= a && l->frags[k].off < b; break; }
    }
    if (!sel) return false;
    *from = 0;
    *to = f->len;
    return true;
}

// ---- sel_text ----

typedef struct {
    char *p; size_t len, cap;
    bool fail;
} out_t;

static void put(out_t *o, const char *t, size_t n)
{
    if (o->fail || n == 0) return;
    if (o->len + n + 1 > o->cap) {
        size_t cap = o->cap ? o->cap : 128;
        while (cap < o->len + n + 1) cap *= 2;
        char *np = ui__md_realloc(o->p, cap);
        if (!np) { o->fail = true; return; }
        o->p = np;
        o->cap = cap;
    }
    memcpy(o->p + o->len, t, n);
    o->len += n;
    o->p[o->len] = 0;
}

static void put_str(out_t *o, const char *t) { put(o, t, strlen(t)); }

// The selected text of runs [first, first+count): clipped to [a, b), a hard
// break adding a newline when it starts inside the selection, alt text
// bracketed when its first and last characters are selected.
static void emit_runs(out_t *o, const ui_md_doc *d, int first, int count, uint32_t a, uint32_t b)
{
    for (int i = first; i < first + count; i++) {
        const ui_md_run *r = &d->runs[i];
        uint32_t re = r->off + r->len;
        bool alt = r->style & UI_MD_ALT;
        bool alt_start = alt && (i == first || !(d->runs[i - 1].style & UI_MD_ALT));
        bool alt_end = alt && (i == first + count - 1 || !(d->runs[i + 1].style & UI_MD_ALT));
        if ((r->style & UI_MD_BREAK) && r->off > a && r->off < b) put_str(o, "\n");
        if (alt_start && r->len > 0 && r->off >= a && r->off < b) put_str(o, "[");
        uint32_t lo = r->off > a ? r->off : a, hi = re < b ? re : b;
        if (lo < hi) put(o, d->text + lo, hi - lo);
        if (alt_end && r->len > 0 && re > a && re <= b) put_str(o, "]");
    }
}

static bool meets(uint32_t s, uint32_t e, uint32_t a, uint32_t b) { return a < e && b > s; }

static void table_text(out_t *o, const ui_md_doc *d, const ui_md_table *t, uint32_t a, uint32_t b)
{
    bool first_row = true;
    for (int r = 0; r < t->rows; r++) {
        bool first_cell = true;
        for (int c = 0; c < t->cols; c++) {
            int k = r * t->cols + c;
            uint32_t s, e;
            if (!runs_range(d, t->cell_first[k], t->cell_count[k], &s, &e) || !meets(s, e, a, b)) continue;
            if (first_cell) { if (!first_row) put_str(o, "\n"); }
            else put_str(o, "\t");
            first_cell = false;
            emit_runs(o, d, t->cell_first[k], t->cell_count[k], a, b);
        }
        if (!first_cell) first_row = false;
    }
}

static void prefix(out_t *o, const ui_md_block *b)
{
    for (int k = 1; k < b->list; k++) put_str(o, "  ");
    char buf[32];
    switch (b->marker) {
    case UI_MD_BULLET: put_str(o, "- "); break;
    case UI_MD_NUMBER: snprintf(buf, sizeof buf, "%d. ", b->number); put_str(o, buf); break;
    case UI_MD_TASK: put_str(o, "[ ] "); break;
    case UI_MD_TASK_DONE: put_str(o, "[x] "); break;
    default: break;
    }
}

char *ui__md_sel_text(const ui_md_doc *d, uint32_t a, uint32_t b, size_t *len)
{
    out_t o = { 0 };
    bool any = false;
    int prev = -1;                      // the last emitted block
    uint8_t lastmark[256] = { 0 };      // the last marker at each list depth (a new kind starts a new list)
    uint32_t last_end = 0;              // where the text seen so far ends
    for (int i = 0; i < d->nblocks && a < b; i++) {
        const ui_md_block *bl = &d->blocks[i];
        if (bl->kind == UI_MD_RULE) continue;
        bool new_list = false;
        for (int k = bl->list + 1; k < 256; k++) lastmark[k] = 0;
        if (bl->marker) {
            uint8_t m = lastmark[bl->list];
            new_list = m && (m == UI_MD_NUMBER) != (bl->marker == UI_MD_NUMBER);
            lastmark[bl->list] = bl->marker;
        }
        uint32_t s, e;
        bool text = false;
        if (bl->kind == UI_MD_TABLE) {
            if (bl->table < 0) continue;
            const ui_md_table *t = &d->tables[bl->table];
            bool hit = false;
            for (int k = 0; k < t->rows * t->cols && !hit; k++)
                hit = runs_range(d, t->cell_first[k], t->cell_count[k], &s, &e) && meets(s, e, a, b);
            if (!hit) continue;
            text = true;
        } else if (runs_range(d, bl->first, bl->count, &s, &e)) {
            last_end = e;
            if (!meets(s, e, a, b)) continue;
            text = true;
        } else if (!(bl->marker && last_end > a && last_end < b)) {
            continue;                   // an empty block: only an item inside the selection
        }
        if (any) {
            bool tight = !new_list && bl->tight && bl->list > 0 && prev >= 0 && d->blocks[prev].list > 0;
            put_str(&o, tight ? "\n" : "\n\n");
        }
        if (bl->kind == UI_MD_TABLE) {
            table_text(&o, d, &d->tables[bl->table], a, b);
        } else {
            if (bl->list > 0 && (!text || s >= a)) prefix(&o, bl);
            if (text) emit_runs(&o, d, bl->first, bl->count, a, b);
        }
        any = true;
        prev = i;
    }
    if (o.fail) {
        free(o.p);
        errno = ENOMEM;
        return NULL;
    }
    if (!o.p) {
        o.p = ui__md_realloc(NULL, 1);
        if (!o.p) { errno = ENOMEM; return NULL; }
        o.p[0] = 0;
    }
    if (len) *len = o.len;
    return o.p;
}
