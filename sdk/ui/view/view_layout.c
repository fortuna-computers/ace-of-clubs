// The Markdown view's layout: a document (view_markdown.c) and a width turned into
// positioned text fragments, decorations and link boxes (view_internal.h).
// Pure: no drawing. The font is a monospace grid: every code point is one
// cell of cw x ch, whatever its style.
#include "view_internal.h"
#include "../ui_utf8.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Metrics, in pixels unless they say cells.
#define PAD 4               // around the page (the default pad)
#define H1_RULE 2           // H1's rule height (H2: 1), with RULE_SPACE above it
#define RULE_SPACE 2
#define LIST_INDENT_CELLS 2 // per list depth, before the marker column
#define QUOTE_BAR 3         // a quote's bar width; the text starts one cell after it
#define CODE_PAD UI_VIEW_CODE_PAD   // inside a code block's box
#define CELL_PADX 4         // inside a table cell
#define CELL_PADY 2
#define GRID 1              // table grid lines
#define MIN_COL_CELLS 4     // a shrunk table column keeps at least this
#define TAB_CELLS 4         // tab stops in code blocks
#define MAX_DEPTH 255       // quote and list depths are capped here by view_markdown.c
#define FPAD 2              // form fields: the border and padding above and below a one-row box
#define FIELD_COLS 20       // a text field without size, in cells
#define AREA_COLS 40        // a textarea without cols
#define AREA_ROWS 4         // and without rows
#define AREA_MAX_ROWS 100

// The text of a paragraph, heading or table cell as pieces (runs plus the
// generated brackets around alt text, and pictures) and then as one entry per
// code point (a block picture is one C_PIC cell; an inline picture, 17.1h1, is a
// C_IPIC cell followed by C_IPAD cells up to its width in cells). img: the doc image the piece shows
// (its picture, or its "[alt]"), else -1. fld (17.3e): a form field (off is its index in
// doc.fields), one C_FIELD cell followed by C_FPAD cells up to its box's width in cells:
// like an inline picture it is never split by the wrapping.
typedef struct { uint32_t off, len; uint8_t style; bool gen, brk, pic; int16_t link; int img; bool fld; } piece;
enum { C_CHAR, C_SPACE, C_BRK, C_PIC, C_IPIC, C_IPAD, C_FIELD, C_FPAD };
typedef struct { uint32_t off; int piece; uint8_t nb, kind; } cell;

typedef struct {
    ui_view_layout *l;
    const ui_view_model *d;
    const ui_view_isize *isz;             // picture sizes per doc image, or NULL
    int cw, ch;
    int pad, spacing;                   // around the page; extra px under every line
    bool (*has_glyph)(uint32_t, void *);
    void *ctx;
    piece *pc; int npc, pc_cap;
    cell *cl; int ncl, cl_cap;
    int frags_cap, decos_cap, hits_cap, pics_cap, wides_cap, fboxes_cap;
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
    void *np = ui__view_realloc(*p, (size_t)n * esz);
    if (!np) return ENOMEM;
    *p = np;
    *cap = n;
    return 0;
}

static int gen_add(st *s, const char *t, uint32_t *off)
{
    ui_view_layout *l = s->l;
    size_t n = strlen(t);
    if (l->gen_len + n + 1 > l->gen_cap) {
        size_t cap = l->gen_cap ? l->gen_cap : 64;
        while (cap < l->gen_len + n + 1) cap *= 2;
        char *np = ui__view_realloc(l->gen, cap);
        if (!np) return ENOMEM;
        l->gen = np;
        l->gen_cap = cap;
    }
    *off = (uint32_t)l->gen_len;
    memcpy(l->gen + l->gen_len, t, n + 1);
    l->gen_len += n;
    return 0;
}

static const char *frag_text(const st *s, const ui_view_frag *f)
{
    return (f->gen ? s->l->gen : s->d->text) + f->off;
}

// ---- output ----

static int add_deco(st *s, int kind, int x, int y, int w, int h)
{
    if (x >= s->clipx || w <= 0 || h <= 0) return 0;
    if (x + w > s->clipx) w = s->clipx - x;
    ui_view_layout *l = s->l;
    int e = grow((void **)&l->decos, &s->decos_cap, l->ndecos + 1, sizeof *l->decos);
    if (e) return e;
    l->decos[l->ndecos++] = (ui_view_deco){ (uint8_t)kind, x, y, w, h };
    return 0;
}

// Adds ncells cells of text at (x, y), growing the last frag when it is the
// same text, style and line and ends right there.
static int add_frag(st *s, bool gen, uint32_t off, uint32_t len, unsigned style, int link,
                    int x, int y, int ncells)
{
    ui_view_layout *l = s->l;
    style &= ~(unsigned)UI_VIEW_BREAK;
    if (s->merge >= 0) {
        ui_view_frag *f = &l->frags[s->merge];
        if (f->y == y && f->gen == gen && f->style == style && f->link == link
            && s->merge_x == x && f->off + f->len == off) {
            f->len += len;
            s->merge_x += ncells * s->cw;
            return 0;
        }
    }
    int e = grow((void **)&l->frags, &s->frags_cap, l->nfrags + 1, sizeof *l->frags);
    if (e) return e;
    l->frags[l->nfrags] = (ui_view_frag){ x, y, off, len, (uint16_t)style, gen, (int16_t)link, -1 };
    s->merge = l->nfrags++;
    s->merge_x = x + ncells * s->cw;
    return 0;
}

static int add_hit(st *s, int x, int y, int w, int h, int link)
{
    ui_view_layout *l = s->l;
    if (l->nhits > 0) {
        ui_view_hit *p = &l->hits[l->nhits - 1];
        if (p->link == link && p->y == y && p->h == h && p->x + p->w == x) { p->w += w; return 0; }
    }
    int e = grow((void **)&l->hits, &s->hits_cap, l->nhits + 1, sizeof *l->hits);
    if (e) return e;
    l->hits[l->nhits++] = (ui_view_hit){ x, y, w, h, link };
    return 0;
}

// ---- form fields (17.3e) ----

// The box's width in cells; 0: none (hidden).
static int field_cells(const ui_view_field *f)
{
    int n;
    switch (f->kind) {
    case UI_VIEW_F_TEXT: case UI_VIEW_F_PASSWORD: return f->size > 0 ? f->size : FIELD_COLS;
    case UI_VIEW_F_CHECK: case UI_VIEW_F_RADIO: return 1;
    case UI_VIEW_F_TEXTAREA: return f->cols > 0 ? f->cols : AREA_COLS;
    case UI_VIEW_F_SELECT:
        n = 1;
        for (int i = 0; i < f->noptions; i++) {
            int w = (int)ui__utf8_count_n(f->options[i].label, strlen(f->options[i].label));
            if (w > n) n = w;
        }
        return n + 2;                       // the arrow and a cell of padding
    case UI_VIEW_F_SUBMIT: case UI_VIEW_F_RESET: case UI_VIEW_F_BUTTON:
        return (int)ui__utf8_count_n(f->label, strlen(f->label)) + 2;
    case UI_VIEW_F_UNSUPPORTED: return 17;  // "(not supported)" and padding
    default: return 0;
    }
}

static int field_height(const ui_view_field *f, int ch)
{
    if (f->kind == UI_VIEW_F_CHECK || f->kind == UI_VIEW_F_RADIO) return ch;
    int rows = 1;
    if (f->kind == UI_VIEW_F_TEXTAREA) {
        rows = f->rows > 0 ? f->rows : AREA_ROWS;
        if (rows > AREA_MAX_ROWS) rows = AREA_MAX_ROWS;
    }
    return rows * ch + 2 * FPAD;
}

static int add_fbox(st *s, int field, int x, int y, int ncells)
{
    ui_view_layout *l = s->l;
    int e = grow((void **)&l->fboxes, &s->fboxes_cap, l->nfboxes + 1, sizeof *l->fboxes);
    if (e) return e;
    int h = field_height(&s->d->fields[field], s->ch);
    l->fboxes[l->nfboxes++] = (ui_view_fbox){ x, y, ncells * s->cw, h, field, l->nhits };
    if (h > s->lh) s->lh = h;
    s->merge = -1;
    return 0;
}

// Shortens the boxes of the fields in s->cl that are wider than cols cells.
static void cap_fields(st *s, int cols)
{
    int j = 0, pads = 0;
    for (int i = 0; i < s->ncl; i++) {
        const cell c = s->cl[i];
        if (c.kind == C_FPAD) { if (++pads > cols - 1) continue; }
        else pads = 0;
        s->cl[j++] = c;
    }
    s->ncl = j;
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

static bool has_pic(const st *s, int k)
{
    return s->isz && s->isz[k].w > 0 && s->isz[k].h > 0;
}

// Runs [first, first+count) of block blk (-1: a table cell) into s->pc and
// s->cl; extra is or'ed into every style. The block's images with a picture
// become one picture piece each; the others show "[alt]" ("[]" with no alt).
static int build_text(st *s, int blk, int first, int count, unsigned extra)
{
    const ui_view_model *d = s->d;
    int e;
    const uint32_t open = 0, close = 1;     // "[]" is the start of the gen buffer
    s->npc = s->ncl = 0;
    int k = 0;                              // the next doc image to look at
    while (blk >= 0 && k < d->nimgs && d->imgs[k].block < blk) k++;
    int img = -1, img_lo = -1, img_hi = -1; // the image whose alt runs [img_lo, img_hi) are being added
    for (int i = first;; i++) {
        for (; blk >= 0 && k < d->nimgs && d->imgs[k].block == blk && d->imgs[k].run_first == (uint32_t)i; k++) {
            const ui_view_img *g = &d->imgs[k];
            if (has_pic(s, k)) {
                bool brk = g->run_count > 0 && (d->runs[i].style & UI_VIEW_BREAK);
                if ((e = add_piece(s, (piece){ 0, 0, 0, false, brk, true, (int16_t)g->link, k, false }))) return e;
                i += (int)g->run_count;
            } else if (g->run_count == 0) {
                if ((e = add_piece(s, (piece){ open, 2, (uint8_t)(UI_VIEW_ALT | UI_VIEW_DIM | extra), true, false,
                                               false, (int16_t)g->link, k, false }))) return e;
            } else {
                img = k; img_lo = i; img_hi = i + (int)g->run_count;
            }
        }
        if (i >= first + count) break;
        if (i >= img_hi) img = -1;
        const ui_view_run *r = &d->runs[i];
        unsigned st_ = r->style | extra;
        bool brk = r->style & UI_VIEW_BREAK;
        if (r->style & UI_VIEW_FIELD) {
            if ((e = add_piece(s, (piece){ (uint32_t)r->link, 0, 0, false, brk, false, -1, -1, true }))) return e;
            continue;
        }
        if (r->style & UI_VIEW_ALT) {
            st_ |= UI_VIEW_DIM;
            if (i == first || !(d->runs[i - 1].style & UI_VIEW_ALT) || i == img_lo) {
                if ((e = add_piece(s, (piece){ open, 1, (uint8_t)st_, true, brk, false, r->link, img, false }))) return e;
                brk = false;
            }
        }
        if ((e = add_piece(s, (piece){ r->off, r->len, (uint8_t)st_, false, brk, false, r->link, img, false }))) return e;
        if ((r->style & UI_VIEW_ALT) && (i == first + count - 1 || !(d->runs[i + 1].style & UI_VIEW_ALT)
                                       || i + 1 == img_hi))
            if ((e = add_piece(s, (piece){ close, 1, (uint8_t)st_, true, false, false, r->link, img, false }))) return e;
    }
    for (int p = 0; p < s->npc; p++) {
        const piece *pp = &s->pc[p];
        const char *t = (pp->gen ? s->l->gen : d->text) + pp->off;
        if (pp->fld) {
            int n = field_cells(&d->fields[pp->off]);
            if (pp->brk && (e = add_cell(s, (cell){ 0, p, 0, C_BRK }))) return e;
            for (int k = 0; k < n; k++)
                if ((e = add_cell(s, (cell){ pp->off, p, 0, k ? C_FPAD : C_FIELD }))) return e;
            continue;
        }
        if (pp->pic) {
            const ui_view_isize *z = &s->isz[pp->img];
            if (z->h > s->ch) {                 // taller than a line: a box of its own
                if ((e = add_cell(s, (cell){ 0, p, 0, C_PIC }))) return e;
                continue;
            }
            if (pp->brk && (e = add_cell(s, (cell){ 0, p, 0, C_BRK }))) return e;
            if ((e = add_cell(s, (cell){ 0, p, 0, C_IPIC }))) return e;
            for (int c = 1; c < (z->w + s->cw - 1) / s->cw; c++)
                if ((e = add_cell(s, (cell){ 0, p, 0, C_IPAD }))) return e;
            continue;
        }
        if (pp->brk && (e = add_cell(s, (cell){ 0, p, 0, C_BRK }))) return e;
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

// An inline picture, 17.1h1: centered in its line (y is the line's top); its
// link's hit box is added by finish_line, which also moves it for the alignment.
static int add_ipic(st *s, const piece *p, int x, int y)
{
    ui_view_layout *l = s->l;
    int w = s->isz[p->img].w, h = s->isz[p->img].h, e;
    if ((e = grow((void **)&l->pics, &s->pics_cap, l->npics + 1, sizeof *l->pics))) return e;
    l->pics[l->npics++] = (ui_view_pic){ x, y + (s->ch - h) / 2, w, h, p->img };
    l->img_y[p->img] = y;
    s->merge = -1;
    return 0;
}

static int place(st *s, int from, int n, int x, int y)
{
    for (int i = from; i < from + n; i++, x += s->cw) {
        const cell *c = &s->cl[i];
        const piece *p = &s->pc[c->piece];
        if (c->kind == C_IPAD || c->kind == C_FPAD) continue;
        if (c->kind == C_FIELD) {
            int span = 1;       // flow() never ends a chunk inside a field
            while (i + span < s->ncl && s->cl[i + span].kind == C_FPAD) span++;
            int e = add_fbox(s, (int)c->off, x, y, span);
            if (e) return e;
            continue;
        }
        if (c->kind == C_IPIC) {
            int e = add_ipic(s, p, x, y);
            if (e) return e;
            continue;
        }
        if (p->img >= 0 && s->l->img_y[p->img] < 0) s->l->img_y[p->img] = y;
        int e = add_frag(s, p->gen, c->off, c->nb, p->style, p->link, x, y, 1);
        if (e) return e;
    }
    return 0;
}

// Ends a line whose frags start at f0 and which is cells wide: moves it for
// the alignment, cuts it at clipx, adds inline-code backgrounds and link hits.
static int finish_line(st *s, int f0, int p0, int left, int right, int cells, int align, bool code_bg)
{
    ui_view_layout *l = s->l;
    int cw = s->cw, e;
    int room = right - left - cells * cw;
    int dx = room <= 0 ? 0 : align == 1 ? room / 2 : align == 2 ? room : 0;
    // Text on a line with a one-row field sits in the middle of the box's height.
    int dy = s->lh > s->ch && s->lh <= s->ch + 2 * FPAD ? (s->lh - s->ch) / 2 : 0;
    for (int k = s->fb0; k < l->nfboxes; k++) {
        ui_view_fbox *b = &l->fboxes[k];
        b->x += dx;
        if (b->x >= s->clipx) b->w = b->h = 0;
        else if (b->x + b->w > s->clipx) b->w = s->clipx - b->x;
    }
    for (int k = p0; k < l->npics; k++) {
        l->pics[k].x += dx;
        l->pics[k].y += dy;
        l->img_y[l->pics[k].img] += dy;
    }
    for (int k = f0; k < l->nfrags; k++) {
        ui_view_frag *f = &l->frags[k];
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
    int pk = p0;                            // inline pictures and text, in x order
    for (int k = f0; k <= l->nfrags; k++) {
        int fx = k < l->nfrags ? l->frags[k].x : INT_MAX;
        for (; pk < l->npics && l->pics[pk].x < fx; pk++) {
            const ui_view_pic *pp = &l->pics[pk];
            int link = s->d->imgs[pp->img].link;
            if (link >= 0 && (e = add_hit(s, pp->x, l->img_y[pp->img], (pp->w + cw - 1) / cw * cw, s->ch, link)))
                return e;
        }
        if (k == l->nfrags) break;
        ui_view_frag f = l->frags[k];
        int w = (int)ui__utf8_count_n(frag_text(s, &f), f.len) * cw;
        if (code_bg && (f.style & UI_VIEW_CODE) && (e = add_deco(s, UI_VIEW_D_BOX, f.x - 1, f.y, w + 2, s->ch))) return e;
        if (f.link >= 0 && (e = add_hit(s, f.x, f.y, w, s->ch, f.link))) return e;
    }
    s->merge = -1;
    return 0;
}

static int add_pic(st *s, const piece *p, int x, int y)
{
    ui_view_layout *l = s->l;
    int w = s->isz[p->img].w, h = s->isz[p->img].h, e;
    if ((e = grow((void **)&l->pics, &s->pics_cap, l->npics + 1, sizeof *l->pics))) return e;
    l->pics[l->npics++] = (ui_view_pic){ x, y, w, h, p->img };
    l->img_y[p->img] = y;
    s->merge = -1;
    return p->link >= 0 ? add_hit(s, x, y, w, h, p->link) : 0;
}

// A cell that holds a word together: a character, or a space inside inline
// code (a code span stays on one line unless it is wider than the line).
static bool in_word(const st *s, int i)
{
    const cell *c = &s->cl[i];
    return c->kind == C_CHAR || c->kind == C_IPIC || c->kind == C_IPAD || c->kind == C_FIELD || c->kind == C_FPAD || (c->kind == C_SPACE && (s->pc[c->piece].style & UI_VIEW_CODE));
}

// Lays out s->cl between left and right from y: wraps at spaces (dropped at a
// wrap), breaks a word longer than a line at the character, and starts a new
// line at a hard break. Always at least one line; *y_end is below the last.
static int flow(st *s, int left, int right, int y, int align, bool code_bg, int *y_end)
{
    int cw = s->cw, cols = (right - left) / cw, e;
    if (cols < 1) cols = 1;
    cap_fields(s, cols);
    int col = 0, lines = 0, f0 = s->l->nfrags, p0 = s->l->npics;
    int sp0 = -1, nsp = 0;              // spaces waiting for the next word
    int i = 0, n = s->ncl;
    s->merge = -1;
    s->lh = 0;
    s->fb0 = s->l->nfboxes;
#define END_LINE() do { \
        if ((e = finish_line(s, f0, p0, left, right, col, align, code_bg))) return e; \
        y += (s->lh > s->ch ? s->lh : s->ch) + s->spacing; lines++; col = 0; f0 = s->l->nfrags; p0 = s->l->npics; sp0 = -1; nsp = 0; \
        s->lh = 0; s->fb0 = s->l->nfboxes; \
    } while (0)
    while (i < n) {
        if (s->cl[i].kind == C_BRK) { END_LINE(); i++; continue; }
        if (s->cl[i].kind == C_PIC) {   // a box on lines of its own
            if (col > 0) END_LINE();
            const piece *p = &s->pc[s->cl[i].piece];
            if ((e = add_pic(s, p, left, y))) return e;
            y += s->isz[p->img].h;
            lines++;
            p0 = s->l->npics;
            sp0 = -1; nsp = 0;
            i++;
            continue;
        }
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
            // An inline picture is never cut: stop before it, or take it whole.
            while (k > 0 && k < wl && (s->cl[i + k].kind == C_IPAD || s->cl[i + k].kind == C_FPAD)) k--;
            if (k == 0) {
                if (col > 0) { END_LINE(); continue; }
                k = 1;
                while (k < wl && (s->cl[i + k].kind == C_IPAD || s->cl[i + k].kind == C_FPAD)) k++;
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

// Code never wraps. A block wider than its text area gets a ui_view_wide and a
// bar strip under the box; the widget scrolls it (16.49).
static int code_block(st *s, const ui_view_block *b, int left, int right, int top, int *bottom)
{
    const ui_view_model *d = s->d;
    ui_view_layout *l = s->l;
    int cw = s->cw, e, step = s->ch + s->spacing;
    int x0 = left + CODE_PAD, y = top + CODE_PAD, col = 0, lines = 1, maxcol = 0;
    int first = l->nfrags;
    s->merge = -1;
    for (int r = b->first; r < b->first + b->count; r++) {
        const ui_view_run *run = &d->runs[r];
        const char *t = d->text + run->off;
        for (uint32_t i = 0; i < run->len;) {
            if (t[i] == '\n') { y += s->ch + s->spacing; lines++; col = 0; i++; continue; }
            if (t[i] == '\t') {
                col = (col / TAB_CELLS + 1) * TAB_CELLS;
                if (col > maxcol) maxcol = col;
                i++;
                continue;
            }
            int n = (int)ui__utf8_step(t + i, run->len - i);
            if ((e = add_frag(s, false, run->off + i, (uint32_t)n, run->style | UI_VIEW_CODE, -1, x0 + col * cw, y, 1)))
                return e;
            col++;
            if (col > maxcol) maxcol = col;
            i += (uint32_t)n;
        }
    }
    s->merge = -1;
    int tw = right - left - 2 * CODE_PAD;
    int hbar = 0;
    if (maxcol * cw > tw) {
        if ((e = grow((void **)&l->wides, &s->wides_cap, l->nwides + 1, sizeof *l->wides))) return e;
        int wi = l->nwides++;
        l->wides[wi] = (ui_view_wide){ (int)(b - d->blocks), x0, top + CODE_PAD, tw, lines * step, maxcol * cw,
                                     top + CODE_PAD + lines * step + CODE_PAD };
        for (int k = first; k < l->nfrags; k++) l->frags[k].wide = (int16_t)wi;
        hbar = UI_VIEW_HBAR_H;
    }
    *bottom = top + lines * step + 2 * CODE_PAD + hbar;
    return add_deco(s, UI_VIEW_D_BOX, left, top, right - left, *bottom - top);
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

// The colspan of the cell at (r, c), clamped to the columns left; 0: covered by a cell on its left.
static int span_at(const ui_view_table *t, int r, int c)
{
    int sp = t->span[r * t->cols + c];
    return sp > t->cols - c ? t->cols - c : sp;
}

// The width in px of cols c .. c+sp-1 and the gaps (padding and grid line) between them.
static int span_px(const int *w, int cw, int c, int sp)
{
    int px = (sp - 1) * (2 * CELL_PADX + GRID);
    for (int k = c; k < c + sp; k++) px += w[k] * cw;
    return px;
}

static int table(st *s, const ui_view_table *t, int left, int right, int top, int *bottom)
{
    int cw = s->cw, cols = t->cols, rows = t->rows, e = 0;
    *bottom = top;
    if (cols <= 0 || rows <= 0) return 0;
    int *nat = ui__view_realloc(NULL, (3 * (size_t)cols + (size_t)rows + 1) * sizeof(int));
    if (!nat) return ENOMEM;
    int *w = nat + cols, *fixed = w + cols, *row_y = fixed + cols;
    for (int c = 0; c < cols; c++) nat[c] = 1;
    // Columns come from the cells with span 1; then a spanning cell wider than
    // its columns widens the last of them.
    for (int pass = 0; pass < 2; pass++)
        for (int r = 0; r < rows && !e; r++)
            for (int c = 0; c < cols && !e; c++) {
                int k = r * cols + c, sp = span_at(t, r, c);
                if (sp == 0 || (pass == 0) != (sp == 1)) continue;
                if ((e = build_text(s, -1, t->cell_first[k], t->cell_count[k], 0))) break;
                int n = natural_cells(s);
                if (sp == 1) { if (n > nat[c]) nat[c] = n; continue; }
                int have = span_px(nat, cw, c, sp), want = n * cw;
                if (want > have) nat[c + sp - 1] += (want - have + cw - 1) / cw;
            }
    if (e) { free(nat); return e; }
    int room = (right - left - (cols + 1) * GRID - cols * 2 * CELL_PADX) / cw;
    table_widths(nat, w, fixed, cols, room < 0 ? 0 : room);
    int total_w = GRID;
    for (int c = 0; c < cols; c++) total_w += w[c] * cw + 2 * CELL_PADX + GRID;

    s->clipx = right;
    int y = top;
    for (int r = 0; r < rows && !e; r++) {
        row_y[r] = y;
        if ((e = add_deco(s, UI_VIEW_D_GRID, left, y, total_w, GRID))) break;
        int row_bottom = y + GRID + s->ch + 2 * CELL_PADY;
        int x = left + GRID;
        for (int c = 0; c < cols && !e; c++) {
            int k = r * cols + c, sp = span_at(t, r, c), end;
            if (sp == 0) sp = 1;                // a stray covered cell: skipped
            else {
                int cx = x + CELL_PADX;
                int cwid = span_px(w, cw, c, sp);
                if ((e = build_text(s, -1, t->cell_first[k], t->cell_count[k], r == 0 && t->head ? UI_VIEW_BOLD : 0))) break;
                if ((e = flow(s, cx, cx + cwid, y + GRID + CELL_PADY, t->align[c], true, &end))) break;
                if (end + CELL_PADY > row_bottom) row_bottom = end + CELL_PADY;
            }
            x += span_px(w, cw, c, sp) + 2 * CELL_PADX + GRID;
            c += sp - 1;
        }
        y = row_bottom;
    }
    row_y[rows] = y;
    if (!e) e = add_deco(s, UI_VIEW_D_GRID, left, y, total_w, GRID);
    y += GRID;
    // Vertical lines, in pieces where a spanning cell covers one.
    for (int c = 0, x = left; c <= cols && !e; c++) {
        int from = -1;
        for (int r = 0; r <= rows && !e; r++) {
            bool covered = false;
            if (r < rows && c > 0 && c < cols)
                for (int c0 = 0; c0 < c && !covered; c0++) {
                    int sp = span_at(t, r, c0);
                    covered = sp > 1 && c0 + sp > c;
                }
            if (r < rows && !covered) { if (from < 0) from = row_y[r]; continue; }
            if (from >= 0) e = add_deco(s, UI_VIEW_D_GRID, x, from, GRID, (r < rows ? row_y[r] : y) - from);
            from = -1;
        }
        if (c < cols) x += GRID + w[c] * cw + 2 * CELL_PADX;
    }
    s->clipx = INT_MAX;
    free(nat);
    *bottom = y;
    return e;
}

// The list marker of block b at its first line, ending at text x left.
static int marker(st *s, const ui_view_block *b, int x, int y, int maxdigits)
{
    int e;
    uint32_t off;
    char buf[24];
    s->merge = -1;
    if (b->marker == UI_VIEW_TASK || b->marker == UI_VIEW_TASK_DONE) {
        int sz = (s->cw < s->ch ? s->cw : s->ch) - 1;
        if (sz < 1) sz = 1;
        return add_deco(s, b->marker == UI_VIEW_TASK ? UI_VIEW_D_CHECK : UI_VIEW_D_CHECKED,
                        x, y + (s->ch - sz) / 2, sz, sz);
    }
    if (b->marker == UI_VIEW_NUMBER) {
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
static int list_digits(const ui_view_model *d, int i, int L)
{
    int best = 1;
    for (int j = i; j < d->nblocks && d->blocks[j].list >= L; j++) {
        const ui_view_block *b = &d->blocks[j];
        if (b->list != L || !b->marker) continue;
        if (b->marker != UI_VIEW_NUMBER) break;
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
        int x = s->pad + (k - 1) * (QUOTE_BAR + s->cw);
        if ((e = add_deco(s, UI_VIEW_D_BAR, x, s->bar_top[k], QUOTE_BAR, s->bar_bottom[k] - s->bar_top[k]))) return e;
    }
    return 0;
}

static int block(st *s, int i, int *y)
{
    const ui_view_model *d = s->d;
    const ui_view_block *b = &d->blocks[i];
    ui_view_layout *l = s->l;
    int cw = s->cw, ch = s->ch, e;
    if (i > 0) {
        bool tight = b->tight && b->list > 0 && d->blocks[i - 1].list > 0;
        *y += b->kind == UI_VIEW_HEADING && b->level == 1 ? ch : tight ? 0 : ch / 2;
    }
    int top = *y, bottom = top;
    l->block_y[i] = top;

    if ((e = close_bars(s, b->quote))) return e;
    for (; s->nbars < b->quote; s->nbars++) s->bar_top[s->nbars + 1] = top;

    // List indent: each depth adds LIST_INDENT_CELLS and its marker column.
    int L = b->list, digits = 1, mcol = 0;
    for (int k = L + 1; k <= MAX_DEPTH; k++) s->lastmark[k] = 0;
    if (L > 0 && b->marker) {
        if (b->marker == UI_VIEW_INDENT) {
            mcol = 0;
        } else if (b->marker == UI_VIEW_NUMBER) {
            if (s->lastmark[L] != UI_VIEW_NUMBER) s->digits[L] = list_digits(d, i, L);
            digits = s->digits[L];
            mcol = (digits + 2) * cw;
        } else {
            mcol = 2 * cw;
        }
        s->rel[L] = s->rel[L - 1] + LIST_INDENT_CELLS * cw + mcol;
        s->lastmark[L] = b->marker;
    }
    int qleft = s->pad + b->quote * (QUOTE_BAR + cw);
    int left = qleft + (L > 0 ? s->rel[L] : 0), right = l->width - s->pad;
    if (right - left < cw) {
        left = right - cw;
        if (left < s->pad) { left = s->pad; right = s->pad + cw; }
    }

    int first_y = top;
    switch (b->kind) {
    case UI_VIEW_PARA:
    case UI_VIEW_HEADING: {
        unsigned extra = 0;
        if (b->kind == UI_VIEW_HEADING) extra = UI_VIEW_BOLD | (b->level >= 4 ? UI_VIEW_DIM : 0);
        if ((e = build_text(s, i, b->first, b->count, extra))) return e;
        int nf0 = l->nfrags;
        if ((e = flow(s, left, right, top, b->align, true, &bottom))) return e;
        if (b->kind == UI_VIEW_HEADING)
            for (int k = nf0; k < l->nfrags; k++) l->frags[k].style |= UI_VIEW_HEAD;
        if (b->kind == UI_VIEW_HEADING && b->level <= 2) {
            int h = b->level == 1 ? H1_RULE : 1;
            bottom += RULE_SPACE;
            if ((e = add_deco(s, UI_VIEW_D_RULE, left, bottom, right - left, h))) return e;
            bottom += h;
        }
        break;
    }
    case UI_VIEW_CODEBLOCK:
        first_y = top + CODE_PAD;
        if ((e = code_block(s, b, left, right, top, &bottom))) return e;
        break;
    case UI_VIEW_RULE:
        if ((e = add_deco(s, UI_VIEW_D_RULE, left, top + ch / 2, right - left, 1))) return e;
        bottom = top + ch;
        break;
    case UI_VIEW_TABLE:
        first_y = top + GRID + CELL_PADY;
        if (b->table >= 0 && (e = table(s, &d->tables[b->table], left, right, top, &bottom))) return e;
        break;
    }
    if (L > 0 && b->marker && b->marker != UI_VIEW_INDENT) {
        int mx = left - mcol;
        if (mx < qleft) mx = qleft;
        if ((e = marker(s, b, mx, first_y, digits))) return e;
    }
    for (int k = 1; k <= s->nbars; k++) s->bar_bottom[k] = bottom;
    *y = bottom;
    return 0;
}

// ---- public ----

void ui__view_layout_free(ui_view_layout *l)
{
    free(l->frags);
    free(l->decos);
    free(l->hits);
    free(l->fboxes);
    free(l->tabs);
    free(l->heading_y);
    free(l->block_y);
    free(l->img_y);
    free(l->pics);
    free(l->wides);
    free(l->gen);
    memset(l, 0, sizeof *l);
}

// Does field box j come before hit i? Hits made before its line began (index below
// fbox.hits) come first; of the later ones, those on its line and left of it too.
static bool fbox_first(const ui_view_layout *l, int j, int i)
{
    const ui_view_fbox *b = &l->fboxes[j];
    const ui_view_hit *h = &l->hits[i];
    if (i < b->hits)
        return false;
    bool same_line = h->y >= b->y && h->y < b->y + b->h;
    return !(same_line && h->x < b->x);
}

// The Tab order: each link (at its first box) and each field, by document order.
static int make_tabs(ui_view_layout *l)
{
    l->tabs = ui__view_realloc(NULL, ((size_t)l->nhits + (size_t)l->nfboxes + 1) * sizeof *l->tabs);
    if (!l->tabs) return ENOMEM;
    int i = 0, j = 0, last = -1;
    while (i < l->nhits || j < l->nfboxes) {
        bool field = j < l->nfboxes && (i >= l->nhits || fbox_first(l, j, i));
        if (field) {
            if (l->fboxes[j].w > 0 && l->fboxes[j].h > 0)
                l->tabs[l->ntabs++] = (ui_view_tab){ true, l->fboxes[j].field };
            j++;
        } else {
            if (l->hits[i].link > last) {
                last = l->hits[i].link;
                l->tabs[l->ntabs++] = (ui_view_tab){ false, last };
            }
            i++;
        }
    }
    return 0;
}

static int frag_cmp(const void *a, const void *b)
{
    const ui_view_frag *p = a, *q = b;
    if (p->y != q->y) return p->y < q->y ? -1 : 1;
    return (p->x > q->x) - (p->x < q->x);
}

int ui__view_layout(ui_view_layout *l, const ui_view_model *d, const ui_view_isize *isz, int width,
                  int cw, int ch, bool (*has_glyph)(uint32_t cp, void *ctx), void *ctx)
{
    return ui__view_layout_ex(l, d, isz, width, cw, ch, PAD, 0, has_glyph, ctx);
}

int ui__view_layout_ex(ui_view_layout *l, const ui_view_model *d, const ui_view_isize *isz, int width,
                       int cw, int ch, int pad, int spacing,
                       bool (*has_glyph)(uint32_t cp, void *ctx), void *ctx)
{
    memset(l, 0, sizeof *l);
    if (width <= 0 || cw <= 0 || ch <= 0 || pad < 0 || spacing < 0) return EINVAL;
    l->width = width;
    l->cw = cw;
    l->ch = ch;
    st *s = ui__view_realloc(NULL, sizeof *s);
    if (!s) return ENOMEM;
    memset(s, 0, sizeof *s);            // big (per-depth arrays): no compound literal on the stack
    s->l = l; s->d = d; s->isz = isz; s->cw = cw; s->ch = ch; s->pad = pad; s->spacing = spacing;
    s->has_glyph = has_glyph; s->ctx = ctx;
    s->clipx = INT_MAX; s->merge = -1;
    uint32_t brackets;
    int e = gen_add(s, "[]", &brackets);
    l->block_y = ui__view_realloc(NULL, ((size_t)d->nblocks + 1) * sizeof(int));
    l->heading_y = ui__view_realloc(NULL, ((size_t)d->nheadings + 1) * sizeof(int));
    l->img_y = ui__view_realloc(NULL, ((size_t)d->nimgs + 1) * sizeof(int));
    if (!e && (!l->block_y || !l->heading_y || !l->img_y)) e = ENOMEM;
    for (int k = 0; !e && k < d->nimgs; k++) l->img_y[k] = -1;
    int y = s->pad;
    for (int i = 0; i < d->nblocks && !e; i++) e = block(s, i, &y);
    if (!e) e = close_bars(s, 0);
    if (!e) e = make_tabs(l);
    free(s->pc);
    free(s->cl);
    int end_pad = s->pad;
    free(s);
    if (e) {
        ui__view_layout_free(l);
        return e;
    }
    for (int h = 0; h < d->nheadings; h++) l->heading_y[h] = l->block_y[d->headings[h].block];
    l->height = y + end_pad;
    for (int k = 1; k < l->nfrags; k++)
        if (frag_cmp(&l->frags[k - 1], &l->frags[k]) > 0) {
            qsort(l->frags, (size_t)l->nfrags, sizeof *l->frags, frag_cmp);
            break;
        }
    return 0;
}

int ui__view_first_frag_at(const ui_view_layout *l, int y)
{
    int lo = 0, hi = l->nfrags;
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        if (l->frags[mid].y + l->ch > y) hi = mid;
        else lo = mid + 1;
    }
    return lo;
}

int ui__view_y_of(const ui_view_layout *l, uint32_t off)
{
    int i = ui__view_frag_of(l, off);
    return i < 0 ? -1 : l->frags[i].y;
}

int ui__view_frag_of(const ui_view_layout *l, uint32_t off)
{
    for (int i = 0; i < l->nfrags; i++) {
        const ui_view_frag *f = &l->frags[i];
        if (!f->gen && f->off <= off && off < f->off + f->len) return i;
    }
    return -1;
}

int ui__view_hit_at(const ui_view_layout *l, int x, int y)
{
    for (int i = 0; i < l->nhits; i++) {
        const ui_view_hit *h = &l->hits[i];
        if (x >= h->x && x < h->x + h->w && y >= h->y && y < h->y + h->h) return h->link;
    }
    return -1;
}

// Of the built-in fonts only fortuna (0) and tiny5 (4) have the small bullets and squares; the
// others have the plain bullet.
static bool slot_has_glyph(uint32_t cp, void *ctx)
{
    int slot = (int)(intptr_t)ctx;
    if (cp == 0x2022)
        return true;
    return (cp == 0x25E6 || cp == 0x25AA) && (slot == 0 || slot == 4);
}

int ui__view_lay_out(const ui_view_lay_params *p, const ui_view_model *d, const ui_view_isize *isz,
                     ui_view_layout *l, bool *bar)
{
    void *ctx = (void *)(intptr_t)p->font;
    for (int pass = 0; pass < 2; pass++) {
        int err = ui__view_layout_ex(l, d, isz, pass == 1 ? p->width_bar : p->width, p->cw, p->ch,
                                     p->pad, p->spacing, slot_has_glyph, ctx);
        if (err != 0)
            return err;
        *bar = pass == 1;
        if (l->height <= p->height)
            return 0;
        if (pass == 0)
            ui__view_layout_free(l);
    }
    return 0;
}
