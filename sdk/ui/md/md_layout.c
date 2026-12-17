// The Markdown view's layout: a document (md_doc.c) and a width turned into
// positioned text fragments, decorations and link boxes (md_internal.h).
// Pure: no drawing. The font is a monospace grid: every code point is one
// cell of cw x ch, whatever its style.
#include "md_internal.h"
#include "../ui_utf8.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Metrics, in pixels unless they say cells.
#define PAD 4               // around the page
#define H1_RULE 2           // H1's rule height (H2: 1), with RULE_SPACE above it
#define RULE_SPACE 2
#define LIST_INDENT_CELLS 2 // per list depth, before the marker column
#define QUOTE_BAR 3         // a quote's bar width; the text starts one cell after it
#define CODE_PAD 4          // inside a code block's box
#define CELL_PADX 4         // inside a table cell
#define CELL_PADY 2
#define GRID 1              // table grid lines
#define MIN_COL_CELLS 4     // a shrunk table column keeps at least this
#define TAB_CELLS 4         // tab stops in code blocks
#define MAX_DEPTH 255       // quote and list depths are capped here by md_doc.c
#define FPAD 2              // form fields: the border and padding above and below a one-row box
#define FIELD_COLS 20       // a text field without size, in cells
#define AREA_COLS 40        // a textarea without cols
#define AREA_ROWS 4         // and without rows
#define AREA_MAX_ROWS 100

// The text of a paragraph, heading or table cell as pieces (runs plus the
// generated brackets around alt text) and then as one entry per code point.
// fld: the piece is a form field (off is its index in doc.fields).
typedef struct { uint32_t off, len; uint8_t style; bool gen, brk; int16_t link; bool fld; } piece;
// A form field is one C_FIELD cell (off: the field) followed by C_PAD cells, one per
// extra cell of its box, so the wrapping sees a word of the box's width.
enum { C_CHAR, C_SPACE, C_BRK, C_FIELD, C_PAD };
typedef struct { uint32_t off; int piece; uint8_t nb, kind; } cell;

typedef struct {
    ui_md_layout *l;
    const ui_md_doc *d;
    int cw, ch;
    bool (*has_glyph)(uint32_t, void *);
    void *ctx;
    piece *pc; int npc, pc_cap;
    cell *cl; int ncl, cl_cap;
    int frags_cap, decos_cap, hits_cap, fboxes_cap;
    uint32_t ord, cur_ord;              // document order: one step per cell placed
    int lh, fb0;                        // the current line: tallest field box, first field box
    int clipx;                          // tables: nothing goes right of this
    int merge, merge_x;                 // the frag that may grow, and where it ends
    int rel[MAX_DEPTH + 1];             // list text x per depth, from the quote's left
    uint8_t lastmark[MAX_DEPTH + 1];    // the last marker seen at each list depth
    int digits[MAX_DEPTH + 1];          // the widest number of the ordered list at each depth
    int bar_top[MAX_DEPTH + 1], bar_bottom[MAX_DEPTH + 1];
    int nbars;                          // open quote bars (depths 1..nbars)
} st;

// ---- memory ----

static int grow(void **p, int *cap, int need, size_t esz)
{
    if (need <= *cap) return 0;
    int n = *cap ? *cap : 16;
    while (n < need) n *= 2;
    void *np = ui__md_realloc(*p, (size_t)n * esz);
    if (!np) return ENOMEM;
    *p = np;
    *cap = n;
    return 0;
}

static int gen_add(st *s, const char *t, uint32_t *off)
{
    ui_md_layout *l = s->l;
    size_t n = strlen(t);
    if (l->gen_len + n + 1 > l->gen_cap) {
        size_t cap = l->gen_cap ? l->gen_cap : 64;
        while (cap < l->gen_len + n + 1) cap *= 2;
        char *np = ui__md_realloc(l->gen, cap);
        if (!np) return ENOMEM;
        l->gen = np;
        l->gen_cap = cap;
    }
    *off = (uint32_t)l->gen_len;
    memcpy(l->gen + l->gen_len, t, n + 1);
    l->gen_len += n;
    return 0;
}

static const char *frag_text(const st *s, const ui_md_frag *f)
{
    return (f->gen ? s->l->gen : s->d->text) + f->off;
}

// ---- output ----

static int add_deco(st *s, int kind, int x, int y, int w, int h)
{
    if (x >= s->clipx || w <= 0 || h <= 0) return 0;
    if (x + w > s->clipx) w = s->clipx - x;
    ui_md_layout *l = s->l;
    int e = grow((void **)&l->decos, &s->decos_cap, l->ndecos + 1, sizeof *l->decos);
    if (e) return e;
    l->decos[l->ndecos++] = (ui_md_deco){ (uint8_t)kind, x, y, w, h };
    return 0;
}

// Adds ncells cells of text at (x, y), growing the last frag when it is the
// same text, style and line and ends right there.
static int add_frag(st *s, bool gen, uint32_t off, uint32_t len, unsigned style, int link,
                    int x, int y, int ncells)
{
    ui_md_layout *l = s->l;
    style &= ~(unsigned)UI_MD_BREAK;
    if (s->merge >= 0) {
        ui_md_frag *f = &l->frags[s->merge];
        if (f->y == y && f->gen == gen && f->style == style && f->link == link
            && s->merge_x == x && f->off + f->len == off) {
            f->len += len;
            s->merge_x += ncells * s->cw;
            return 0;
        }
    }
    int e = grow((void **)&l->frags, &s->frags_cap, l->nfrags + 1, sizeof *l->frags);
    if (e) return e;
    l->frags[l->nfrags] = (ui_md_frag){ x, y, off, len, (uint8_t)style, gen, (int16_t)link, s->cur_ord };
    s->merge = l->nfrags++;
    s->merge_x = x + ncells * s->cw;
    return 0;
}

static int add_hit(st *s, int x, int y, int w, int link, uint32_t ord)
{
    ui_md_layout *l = s->l;
    if (l->nhits > 0) {
        ui_md_hit *h = &l->hits[l->nhits - 1];
        if (h->link == link && h->y == y && h->x + h->w == x) { h->w += w; return 0; }
    }
    int e = grow((void **)&l->hits, &s->hits_cap, l->nhits + 1, sizeof *l->hits);
    if (e) return e;
    l->hits[l->nhits++] = (ui_md_hit){ x, y, w, s->ch, link, ord };
    return 0;
}

// ---- form fields ----

// The box's width in cells; 0: none (hidden).
static int field_cells(const ui_md_field *f)
{
    int n;
    switch (f->kind) {
    case UI_MD_F_TEXT: case UI_MD_F_PASSWORD: return f->size > 0 ? f->size : FIELD_COLS;
    case UI_MD_F_CHECK: case UI_MD_F_RADIO: return 1;
    case UI_MD_F_TEXTAREA: return f->cols > 0 ? f->cols : AREA_COLS;
    case UI_MD_F_SELECT:
        n = 1;
        for (int i = 0; i < f->noptions; i++) {
            int w = (int)ui__utf8_count_n(f->options[i].label, strlen(f->options[i].label));
            if (w > n) n = w;
        }
        return n + 2;                       // the arrow and a cell of padding
    case UI_MD_F_SUBMIT: case UI_MD_F_RESET: case UI_MD_F_BUTTON:
        return (int)ui__utf8_count_n(f->label, strlen(f->label)) + 2;
    case UI_MD_F_UNSUPPORTED: return 17;    // "(not supported)" and padding
    default: return 0;
    }
}

static int field_height(const ui_md_field *f, int ch)
{
    if (f->kind == UI_MD_F_CHECK || f->kind == UI_MD_F_RADIO) return ch;
    int rows = 1;
    if (f->kind == UI_MD_F_TEXTAREA) {
        rows = f->rows > 0 ? f->rows : AREA_ROWS;
        if (rows > AREA_MAX_ROWS) rows = AREA_MAX_ROWS;
    }
    return rows * ch + 2 * FPAD;
}

static int add_fbox(st *s, int field, int x, int y, int ncells)
{
    ui_md_layout *l = s->l;
    int e = grow((void **)&l->fboxes, &s->fboxes_cap, l->nfboxes + 1, sizeof *l->fboxes);
    if (e) return e;
    int h = field_height(&s->d->fields[field], s->ch);
    l->fboxes[l->nfboxes++] = (ui_md_fbox){ x, y, ncells * s->cw, h, field, s->cur_ord };
    if (h > s->lh) s->lh = h;
    s->merge = -1;
    return 0;
}

// ---- inline text: pieces, cells, wrapping ----

static int add_piece(st *s, piece p)
{
    int e = grow((void **)&s->pc, &s->pc_cap, s->npc + 1, sizeof *s->pc);
    if (e) return e;
    s->pc[s->npc++] = p;
    return 0;
}

static int add_cell(st *s, cell c)
{
    int e = grow((void **)&s->cl, &s->cl_cap, s->ncl + 1, sizeof *s->cl);
    if (e) return e;
    s->cl[s->ncl++] = c;
    return 0;
}

// Runs [first, first+count) into s->pc and s->cl; extra is or'ed into every style.
static int build_text(st *s, int first, int count, unsigned extra)
{
    const ui_md_doc *d = s->d;
    int e;
    const uint32_t open = 0, close = 1;     // "[]" is the start of the gen buffer
    s->npc = s->ncl = 0;
    for (int i = first; i < first + count; i++) {
        const ui_md_run *r = &d->runs[i];
        unsigned st_ = r->style | extra;
        bool brk = r->style & UI_MD_BREAK;
        if (r->style & UI_MD_FIELD) {
            if ((e = add_piece(s, (piece){ (uint32_t)r->link, 0, 0, false, brk, -1, true }))) return e;
            continue;
        }
        if (r->style & UI_MD_ALT) {
            st_ |= UI_MD_DIM;
            if (i == first || !(d->runs[i - 1].style & UI_MD_ALT)) {
                if ((e = add_piece(s, (piece){ open, 1, (uint8_t)st_, true, brk, r->link, false }))) return e;
                brk = false;
            }
        }
        if ((e = add_piece(s, (piece){ r->off, r->len, (uint8_t)st_, false, brk, r->link, false }))) return e;
        if ((r->style & UI_MD_ALT) && (i == first + count - 1 || !(d->runs[i + 1].style & UI_MD_ALT)))
            if ((e = add_piece(s, (piece){ close, 1, (uint8_t)st_, true, false, r->link, false }))) return e;
    }
    for (int p = 0; p < s->npc; p++) {
        const piece *pp = &s->pc[p];
        const char *t = (pp->gen ? s->l->gen : d->text) + pp->off;
        if (pp->brk && (e = add_cell(s, (cell){ 0, p, 0, C_BRK }))) return e;
        if (pp->fld) {
            int n = field_cells(&d->fields[pp->off]);
            for (int k = 0; k < n; k++)
                if ((e = add_cell(s, (cell){ pp->off, p, 0, k ? C_PAD : C_FIELD }))) return e;
            continue;
        }
        for (uint32_t k = 0; k < pp->len;) {
            int n = (int)ui__utf8_step(t + k, pp->len - k);
            if ((e = add_cell(s, (cell){ pp->off + k, p, (uint8_t)n, t[k] == ' ' ? C_SPACE : C_CHAR }))) return e;
            k += (uint32_t)n;
        }
    }
    return 0;
}

// The widest line of s->cl, in cells (the natural width of a table cell).
static int natural_cells(const st *s)
{
    int best = 0, n = 0;
    for (int i = 0; i < s->ncl; i++) {
        if (s->cl[i].kind == C_BRK) n = 0;
        else if (++n > best) best = n;
    }
    return best;
}

static int place(st *s, int from, int n, int x, int y)
{
    for (int i = from; i < from + n; i++, x += s->cw) {
        const cell *c = &s->cl[i];
        const piece *p = &s->pc[c->piece];
        s->cur_ord = ++s->ord;
        if (c->kind == C_PAD) continue;
        if (c->kind == C_FIELD) {
            int span = 1;       // flow() never ends a chunk inside a field
            while (i + span < s->ncl && s->cl[i + span].kind == C_PAD) span++;
            int e = add_fbox(s, (int)c->off, x, y, span);
            if (e) return e;
            continue;
        }
        int e = add_frag(s, p->gen, c->off, c->nb, p->style, p->link, x, y, 1);
        if (e) return e;
    }
    return 0;
}

// Ends a line whose frags start at f0 and which is cells wide: moves it for
// the alignment, cuts it at clipx, adds inline-code backgrounds and link hits.
static int finish_line(st *s, int f0, int left, int right, int cells, int align, bool code_bg)
{
    ui_md_layout *l = s->l;
    int cw = s->cw, e;
    int room = right - left - cells * cw;
    int dx = room <= 0 ? 0 : align == 1 ? room / 2 : align == 2 ? room : 0;
    // Text on a line with a one-row field sits in the middle of the box's height.
    int dy = s->lh > s->ch && s->lh <= s->ch + 2 * FPAD ? (s->lh - s->ch) / 2 : 0;
    for (int k = s->fb0; k < l->nfboxes; k++) {
        ui_md_fbox *b = &l->fboxes[k];
        b->x += dx;
        if (b->x >= s->clipx) b->w = b->h = 0;
        else if (b->x + b->w > s->clipx) b->w = s->clipx - b->x;
    }
    for (int k = f0; k < l->nfrags; k++) {
        ui_md_frag *f = &l->frags[k];
        f->x += dx;
        f->y += dy;
        if (f->x >= s->clipx) { l->nfrags = k; break; }
        int n = (int)ui__utf8_count_n(frag_text(s, f), f->len);
        if (f->x + n * cw > s->clipx) {
            int keep = (s->clipx - f->x) / cw;
            if (keep <= 0) { l->nfrags = k; break; }
            const char *t = frag_text(s, f);
            uint32_t b = 0;
            for (int c = 0; c < keep; c++) b += (uint32_t)(int)ui__utf8_step(t + b, f->len - b);
            f->len = b;
            l->nfrags = k + 1;
            break;
        }
    }
    for (int k = f0; k < l->nfrags; k++) {
        ui_md_frag f = l->frags[k];
        int w = (int)ui__utf8_count_n(frag_text(s, &f), f.len) * cw;
        if (code_bg && (f.style & UI_MD_CODE) && (e = add_deco(s, UI_MD_D_BOX, f.x - 1, f.y, w + 2, s->ch))) return e;
        if (f.link >= 0 && (e = add_hit(s, f.x, f.y, w, f.link, f.ord))) return e;
    }
    s->merge = -1;
    return 0;
}

// A cell that holds a word together: a character, or a space inside inline
// code (a code span stays on one line unless it is wider than the line).
static bool in_word(const st *s, int i)
{
    const cell *c = &s->cl[i];
    return c->kind == C_CHAR || c->kind == C_FIELD || c->kind == C_PAD || (c->kind == C_SPACE && (s->pc[c->piece].style & UI_MD_CODE));
}

// Shortens the boxes of the fields in s->cl that are wider than cols cells.
static void cap_fields(st *s, int cols)
{
    int j = 0, pads = 0;
    for (int i = 0; i < s->ncl; i++) {
        const cell c = s->cl[i];
        if (c.kind == C_PAD) { if (++pads > cols - 1) continue; }
        else pads = 0;
        s->cl[j++] = c;
    }
    s->ncl = j;
}

// Lays out s->cl between left and right from y: wraps at spaces (dropped at a
// wrap), breaks a word longer than a line at the character, and starts a new
// line at a hard break. Always at least one line; *y_end is below the last.
static int flow(st *s, int left, int right, int y, int align, bool code_bg, int *y_end)
{
    int cw = s->cw, cols = (right - left) / cw, e;
    if (cols < 1) cols = 1;
    cap_fields(s, cols);
    int col = 0, lines = 0, f0 = s->l->nfrags;
    int sp0 = -1, nsp = 0;              // spaces waiting for the next word
    int i = 0, n = s->ncl;
    s->merge = -1;
    s->lh = 0;
    s->fb0 = s->l->nfboxes;
#define END_LINE() do { \
        if ((e = finish_line(s, f0, left, right, col, align, code_bg))) return e; \
        y += s->lh > s->ch ? s->lh : s->ch; lines++; col = 0; f0 = s->l->nfrags; sp0 = -1; nsp = 0; \
        s->lh = 0; s->fb0 = s->l->nfboxes; \
    } while (0)
    while (i < n) {
        if (s->cl[i].kind == C_BRK) { END_LINE(); i++; continue; }
        if (s->cl[i].kind == C_SPACE && !in_word(s, i)) {
            int k = i;
            while (k < n && s->cl[k].kind == C_SPACE && !in_word(s, k)) k++;
            if (col > 0) { sp0 = i; nsp = k - i; }
            i = k;
            continue;
        }
        int j = i;
        while (j < n && in_word(s, j)) j++;
        int wl = j - i;
        if (col > 0 && col + nsp + wl > cols) END_LINE();
        if (nsp > 0) {
            if ((e = place(s, sp0, nsp, left + col * cw, y))) return e;
            col += nsp;
            sp0 = -1; nsp = 0;
        }
        while (wl > 0) {
            int k = wl < cols - col ? wl : cols - col;
            if (k < wl) {               // a cut: never inside a field's box
                int kk = k;
                while (kk > 0 && s->cl[i + kk].kind == C_PAD) kk--;
                if (kk == 0 && col > 0) { END_LINE(); continue; }
                if (kk > 0) k = kk;
            }
            if ((e = place(s, i, k, left + col * cw, y))) return e;
            col += k; i += k; wl -= k;
            if (wl > 0) END_LINE();
        }
    }
    if (col > 0 || lines == 0) END_LINE();
#undef END_LINE
    *y_end = y;
    return 0;
}

// ---- blocks ----

static int code_block(st *s, const ui_md_block *b, int left, int right, int top, int *bottom)
{
    const ui_md_doc *d = s->d;
    int cw = s->cw, cols = (right - left - 2 * CODE_PAD) / cw, e;
    if (cols < 1) cols = 1;
    int x0 = left + CODE_PAD, y = top + CODE_PAD, col = 0, lines = 1;
    s->merge = -1;
    for (int r = b->first; r < b->first + b->count; r++) {
        const ui_md_run *run = &d->runs[r];
        const char *t = d->text + run->off;
        for (uint32_t i = 0; i < run->len;) {
            if (t[i] == '\n') { y += s->ch; lines++; col = 0; i++; continue; }
            if (t[i] == '\t') {
                col = (col / TAB_CELLS + 1) * TAB_CELLS;
                if (col > cols) col = cols;
                i++;
                continue;
            }
            if (col >= cols) { y += s->ch; lines++; col = 0; }
            int n = (int)ui__utf8_step(t + i, run->len - i);
            if ((e = add_frag(s, false, run->off + i, (uint32_t)n, run->style | UI_MD_CODE, -1, x0 + col * cw, y, 1)))
                return e;
            col++;
            i += (uint32_t)n;
        }
    }
    *bottom = top + lines * s->ch + 2 * CODE_PAD;
    return add_deco(s, UI_MD_D_BOX, left, top, right - left, *bottom - top);
}

// Column widths in cells: natural when they fit; else shrunk in proportion,
// never below MIN_COL_CELLS (or the natural width when smaller).
static void table_widths(const int *nat, int *w, int *fixed, int cols, int room)
{
    int sum = 0, summin = 0;
    for (int c = 0; c < cols; c++) {
        w[c] = nat[c];
        sum += nat[c];
        summin += nat[c] < MIN_COL_CELLS ? nat[c] : MIN_COL_CELLS;
    }
    if (sum <= room) return;
    for (int c = 0; c < cols; c++) {
        fixed[c] = summin >= room;
        if (fixed[c]) w[c] = nat[c] < MIN_COL_CELLS ? nat[c] : MIN_COL_CELLS;
    }
    for (bool changed = true; changed;) {
        changed = false;
        int free_ = room, natfree = 0;
        for (int c = 0; c < cols; c++) {
            if (fixed[c]) free_ -= w[c];
            else natfree += nat[c];
        }
        for (int c = 0; c < cols; c++) {
            if (fixed[c]) continue;
            int min = nat[c] < MIN_COL_CELLS ? nat[c] : MIN_COL_CELLS;
            w[c] = natfree > 0 ? (int)((long long)nat[c] * free_ / natfree) : min;
            if (w[c] < min) { w[c] = min; fixed[c] = true; changed = true; }
        }
    }
}

static int table(st *s, const ui_md_table *t, int left, int right, int top, int *bottom)
{
    int cw = s->cw, cols = t->cols, rows = t->rows, e = 0;
    *bottom = top;
    if (cols <= 0 || rows <= 0) return 0;
    int *nat = ui__md_realloc(NULL, 3 * (size_t)cols * sizeof(int));
    if (!nat) return ENOMEM;
    int *w = nat + cols, *fixed = w + cols;
    for (int c = 0; c < cols; c++) nat[c] = 1;
    for (int r = 0; r < rows && !e; r++)
        for (int c = 0; c < cols && !e; c++) {
            int k = r * cols + c;
            if ((e = build_text(s, t->cell_first[k], t->cell_count[k], 0))) break;
            int n = natural_cells(s);
            if (n > nat[c]) nat[c] = n;
        }
    if (e) { free(nat); return e; }
    int room = (right - left - (cols + 1) * GRID - cols * 2 * CELL_PADX) / cw;
    table_widths(nat, w, fixed, cols, room < 0 ? 0 : room);
    int total_w = GRID;
    for (int c = 0; c < cols; c++) total_w += w[c] * cw + 2 * CELL_PADX + GRID;

    s->clipx = right;
    int y = top;
    for (int r = 0; r < rows && !e; r++) {
        if ((e = add_deco(s, UI_MD_D_GRID, left, y, total_w, GRID))) break;
        int row_bottom = y + GRID + s->ch + 2 * CELL_PADY;
        int x = left + GRID;
        for (int c = 0; c < cols && !e; c++) {
            int k = r * cols + c, end;
            int cx = x + CELL_PADX;
            if ((e = build_text(s, t->cell_first[k], t->cell_count[k], r == 0 ? UI_MD_BOLD : 0))) break;
            if ((e = flow(s, cx, cx + w[c] * cw, y + GRID + CELL_PADY, t->align[c], true, &end))) break;
            if (end + CELL_PADY > row_bottom) row_bottom = end + CELL_PADY;
            x += w[c] * cw + 2 * CELL_PADX + GRID;
        }
        y = row_bottom;
    }
    if (!e) e = add_deco(s, UI_MD_D_GRID, left, y, total_w, GRID);
    y += GRID;
    for (int c = 0, x = left; c <= cols && !e; c++) {
        e = add_deco(s, UI_MD_D_GRID, x, top, GRID, y - top);
        if (c < cols) x += GRID + w[c] * cw + 2 * CELL_PADX;
    }
    s->clipx = INT_MAX;
    free(nat);
    *bottom = y;
    return e;
}

// The list marker of block b at its first line, ending at text x left.
static int marker(st *s, const ui_md_block *b, int x, int y, int maxdigits)
{
    int e;
    uint32_t off;
    char buf[24];
    s->merge = -1;
    if (b->marker == UI_MD_TASK || b->marker == UI_MD_TASK_DONE) {
        int sz = (s->cw < s->ch ? s->cw : s->ch) - 1;
        if (sz < 1) sz = 1;
        return add_deco(s, b->marker == UI_MD_TASK ? UI_MD_D_CHECK : UI_MD_D_CHECKED,
                        x, y + (s->ch - sz) / 2, sz, sz);
    }
    if (b->marker == UI_MD_NUMBER) {
        int n = snprintf(buf, sizeof buf, "%d.", b->number);
        x += (maxdigits + 1 - n) * s->cw;
    } else {
        static const char *const fancy[] = { "•", "◦", "▪" };
        static const uint32_t cps[] = { 0x2022, 0x25E6, 0x25AA };
        static const char *const plain[] = { "*", "-", "+" };
        int k = b->list < 3 ? b->list - 1 : 2;
        strcpy(buf, s->has_glyph && s->has_glyph(cps[k], s->ctx) ? fancy[k] : plain[k]);
    }
    if ((e = gen_add(s, buf, &off))) return e;
    e = add_frag(s, true, off, (uint32_t)strlen(buf), 0, -1, x, y, (int)ui__utf8_count_n(buf, strlen(buf)));
    s->merge = -1;
    return e;
}

// The widest number of the ordered list that block i starts (depth L).
static int list_digits(const ui_md_doc *d, int i, int L)
{
    int best = 1;
    for (int j = i; j < d->nblocks && d->blocks[j].list >= L; j++) {
        const ui_md_block *b = &d->blocks[j];
        if (b->list != L || !b->marker) continue;
        if (b->marker != UI_MD_NUMBER) break;
        char buf[24];
        int n = snprintf(buf, sizeof buf, "%d", b->number);
        if (n > best) best = n;
    }
    return best;
}

static int close_bars(st *s, int depth)
{
    int e;
    for (; s->nbars > depth; s->nbars--) {
        int k = s->nbars;
        int x = PAD + (k - 1) * (QUOTE_BAR + s->cw);
        if ((e = add_deco(s, UI_MD_D_BAR, x, s->bar_top[k], QUOTE_BAR, s->bar_bottom[k] - s->bar_top[k]))) return e;
    }
    return 0;
}

static int block(st *s, int i, int *y)
{
    const ui_md_doc *d = s->d;
    const ui_md_block *b = &d->blocks[i];
    ui_md_layout *l = s->l;
    int cw = s->cw, ch = s->ch, e;
    if (i > 0) {
        bool tight = b->tight && b->list > 0 && d->blocks[i - 1].list > 0;
        *y += b->kind == UI_MD_HEADING && b->level == 1 ? ch : tight ? 0 : ch / 2;
    }
    int top = *y, bottom = top;
    l->block_y[i] = top;

    if ((e = close_bars(s, b->quote))) return e;
    for (; s->nbars < b->quote; s->nbars++) s->bar_top[s->nbars + 1] = top;

    // List indent: each depth adds LIST_INDENT_CELLS and its marker column.
    int L = b->list, digits = 1, mcol = 0;
    for (int k = L + 1; k <= MAX_DEPTH; k++) s->lastmark[k] = 0;
    if (L > 0 && b->marker) {
        if (b->marker == UI_MD_NUMBER) {
            if (s->lastmark[L] != UI_MD_NUMBER) s->digits[L] = list_digits(d, i, L);
            digits = s->digits[L];
            mcol = (digits + 2) * cw;
        } else {
            mcol = 2 * cw;
        }
        s->rel[L] = s->rel[L - 1] + LIST_INDENT_CELLS * cw + mcol;
        s->lastmark[L] = b->marker;
    }
    int qleft = PAD + b->quote * (QUOTE_BAR + cw);
    int left = qleft + (L > 0 ? s->rel[L] : 0), right = l->width - PAD;
    if (right - left < cw) {
        left = right - cw;
        if (left < PAD) { left = PAD; right = PAD + cw; }
    }

    int first_y = top;
    switch (b->kind) {
    case UI_MD_PARA:
    case UI_MD_HEADING: {
        unsigned extra = 0;
        if (b->kind == UI_MD_HEADING) extra = UI_MD_BOLD | (b->level >= 4 ? UI_MD_DIM : 0);
        if ((e = build_text(s, b->first, b->count, extra))) return e;
        if ((e = flow(s, left, right, top, 0, true, &bottom))) return e;
        if (b->kind == UI_MD_HEADING && b->level <= 2) {
            int h = b->level == 1 ? H1_RULE : 1;
            bottom += RULE_SPACE;
            if ((e = add_deco(s, UI_MD_D_RULE, left, bottom, right - left, h))) return e;
            bottom += h;
        }
        break;
    }
    case UI_MD_CODEBLOCK:
        first_y = top + CODE_PAD;
        if ((e = code_block(s, b, left, right, top, &bottom))) return e;
        break;
    case UI_MD_RULE:
        if ((e = add_deco(s, UI_MD_D_RULE, left, top + ch / 2, right - left, 1))) return e;
        bottom = top + ch;
        break;
    case UI_MD_TABLE:
        first_y = top + GRID + CELL_PADY;
        if (b->table >= 0 && (e = table(s, &d->tables[b->table], left, right, top, &bottom))) return e;
        break;
    }
    if (L > 0 && b->marker) {
        int mx = left - mcol;
        if (mx < qleft) mx = qleft;
        if ((e = marker(s, b, mx, first_y, digits))) return e;
    }
    for (int k = 1; k <= s->nbars; k++) s->bar_bottom[k] = bottom;
    *y = bottom;
    return 0;
}

// ---- public ----

void ui__md_layout_free(ui_md_layout *l)
{
    free(l->frags);
    free(l->decos);
    free(l->hits);
    free(l->fboxes);
    free(l->tabs);
    free(l->heading_y);
    free(l->block_y);
    free(l->gen);
    memset(l, 0, sizeof *l);
}

// The Tab order: each link (at its first box) and each field, by document order.
static int make_tabs(ui_md_layout *l)
{
    l->tabs = ui__md_realloc(NULL, ((size_t)l->nhits + (size_t)l->nfboxes + 1) * sizeof *l->tabs);
    if (!l->tabs) return ENOMEM;
    int i = 0, j = 0, last = -1;
    while (i < l->nhits || j < l->nfboxes) {
        bool field = j < l->nfboxes && (i >= l->nhits || l->fboxes[j].ord < l->hits[i].ord);
        if (field) {
            if (l->fboxes[j].w > 0 && l->fboxes[j].h > 0)
                l->tabs[l->ntabs++] = (ui_md_tab){ true, l->fboxes[j].field };
            j++;
        } else {
            if (l->hits[i].link > last) {
                last = l->hits[i].link;
                l->tabs[l->ntabs++] = (ui_md_tab){ false, last };
            }
            i++;
        }
    }
    return 0;
}

static int frag_cmp(const void *a, const void *b)
{
    const ui_md_frag *p = a, *q = b;
    if (p->y != q->y) return p->y < q->y ? -1 : 1;
    return (p->x > q->x) - (p->x < q->x);
}

int ui__md_layout(ui_md_layout *l, const ui_md_doc *d, int width, int cw, int ch,
                  bool (*has_glyph)(uint32_t cp, void *ctx), void *ctx)
{
    memset(l, 0, sizeof *l);
    if (width <= 0 || cw <= 0 || ch <= 0) return EINVAL;
    l->width = width;
    l->cw = cw;
    l->ch = ch;
    st *s = ui__md_realloc(NULL, sizeof *s);
    if (!s) return ENOMEM;
    memset(s, 0, sizeof *s);            // big (per-depth arrays): no compound literal on the stack
    s->l = l; s->d = d; s->cw = cw; s->ch = ch;
    s->has_glyph = has_glyph; s->ctx = ctx;
    s->clipx = INT_MAX; s->merge = -1;
    uint32_t brackets;
    int e = gen_add(s, "[]", &brackets);
    l->block_y = ui__md_realloc(NULL, ((size_t)d->nblocks + 1) * sizeof(int));
    l->heading_y = ui__md_realloc(NULL, ((size_t)d->nheadings + 1) * sizeof(int));
    if (!e && (!l->block_y || !l->heading_y)) e = ENOMEM;
    int y = PAD;
    for (int i = 0; i < d->nblocks && !e; i++) e = block(s, i, &y);
    if (!e) e = close_bars(s, 0);
    if (!e) e = make_tabs(l);
    free(s->pc);
    free(s->cl);
    free(s);
    if (e) {
        ui__md_layout_free(l);
        return e;
    }
    for (int h = 0; h < d->nheadings; h++) l->heading_y[h] = l->block_y[d->headings[h].block];
    l->height = y + PAD;
    for (int k = 1; k < l->nfrags; k++)
        if (frag_cmp(&l->frags[k - 1], &l->frags[k]) > 0) {
            qsort(l->frags, (size_t)l->nfrags, sizeof *l->frags, frag_cmp);
            break;
        }
    return 0;
}

int ui__md_first_frag_at(const ui_md_layout *l, int y)
{
    int lo = 0, hi = l->nfrags;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        if (l->frags[mid].y + l->ch > y) hi = mid;
        else lo = mid + 1;
    }
    return lo;
}

int ui__md_hit_at(const ui_md_layout *l, int x, int y)
{
    for (int i = 0; i < l->nhits; i++) {
        const ui_md_hit *h = &l->hits[i];
        if (x >= h->x && x < h->x + h->w && y >= h->y && y < h->y + h->h) return h->link;
    }
    return -1;
}
