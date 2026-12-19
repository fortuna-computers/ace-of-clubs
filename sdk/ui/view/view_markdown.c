// The Markdown view's document model: md4c's SAX callbacks turned into a flat
// list of blocks holding styled runs (view_internal.h). Pure: no drawing.
#include "view_internal.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "md4c.h"

void *(*ui__view_realloc)(void *p, size_t n) = realloc;

#define MAX_LISTS 32   // nesting whose per-list state is kept; deeper lists share the last
#define FFFD "\xEF\xBF\xBD"

typedef struct { bool tight, ordered; int next; } list_state;

static char *attr_text(const MD_ATTRIBUTE *a);

typedef struct {
    ui_view_model *d;
    int err;                    // 0, or the errno that stops the parse
    int cnt[6];                 // open spans per style bit (index = bit position)
    int link;                   // current link target index, or -1
    int quote, list;
    list_state lists[MAX_LISTS];
    uint8_t pend_marker;        // a list item's marker waiting for its first block
    int pend_number;
    int cur;                    // the open block, or -1
    bool implicit;              // cur was opened by text with no paragraph (tight items)
    bool pend_break, can_merge; // a hard break waits; the last run may take more text
    int tbl, row, col, cell;    // the open table, its row and column; cell -2: a dropped one
    int img;                    // the open (outermost) image's index in doc.imgs, or -1
} ctx_t;

// ---- growing arrays and text ----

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

static int text_reserve(ui_view_model *d, size_t extra)
{
    size_t need = d->text_len + extra + 1;
    if (need > UINT32_MAX) return ENOMEM;
    if (need <= d->text_cap) return 0;
    size_t n = d->text_cap ? d->text_cap : 256;
    while (n < need) n *= 2;
    char *np = ui__view_realloc(d->text, n);
    if (!np) return ENOMEM;
    d->text = np;
    d->text_cap = n;
    return 0;
}

int ui__view_grow(void **p, int *cap, int need, size_t esz) { return grow(p, cap, need, esz); }
int ui__view_text_reserve(ui_view_model *d, size_t extra) { return text_reserve(d, extra); }

// ---- entities ----

static int utf8_put(char *out, unsigned cp)
{
    if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) cp = 0xFFFD;
    if (cp < 0x80) { out[0] = (char)cp; return 1; }
    if (cp < 0x800) { out[0] = (char)(0xC0 | cp >> 6); out[1] = (char)(0x80 | (cp & 63)); return 2; }
    if (cp < 0x10000) {
        out[0] = (char)(0xE0 | cp >> 12); out[1] = (char)(0x80 | (cp >> 6 & 63));
        out[2] = (char)(0x80 | (cp & 63)); return 3;
    }
    out[0] = (char)(0xF0 | cp >> 18); out[1] = (char)(0x80 | (cp >> 12 & 63));
    out[2] = (char)(0x80 | (cp >> 6 & 63)); out[3] = (char)(0x80 | (cp & 63));
    return 4;
}

static const struct { const char *name; unsigned cp; } named[] = {
    {"amp", '&'}, {"lt", '<'}, {"gt", '>'}, {"quot", '"'}, {"apos", '\''},
    {"nbsp", 0xA0}, {"copy", 0xA9}, {"reg", 0xAE}, {"trade", 0x2122},
    {"hellip", 0x2026}, {"mdash", 0x2014}, {"ndash", 0x2013}, {"laquo", 0xAB},
    {"raquo", 0xBB}, {"deg", 0xB0}, {"middot", 0xB7}, {"times", 0xD7},
};

// Decodes the entity s[0..n) ("&amp;", "&#65;", "&#x41;") into out (4 bytes
// at most). Returns the bytes written, or 0 for an unknown name (the caller
// keeps the text literal).
static int entity_decode(const char *s, size_t n, char *out)
{
    if (n < 3 || s[0] != '&' || s[n - 1] != ';') return 0;
    s++; n -= 2;                        // the part between '&' and ';'
    if (s[0] == '#') {
        unsigned long v = 0;
        bool hex = n > 1 && (s[1] == 'x' || s[1] == 'X');
        size_t i = hex ? 2 : 1;
        if (i >= n) return 0;
        for (; i < n; i++) {
            char c = s[i];
            int dg = c >= '0' && c <= '9' ? c - '0'
                   : hex && c >= 'a' && c <= 'f' ? c - 'a' + 10
                   : hex && c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (dg < 0) return 0;
            v = v * (hex ? 16 : 10) + (unsigned long)dg;
            if (v > 0x10FFFF) v = 0x110000;     // stays invalid, no overflow
        }
        return utf8_put(out, (unsigned)v);
    }
    for (size_t k = 0; k < sizeof named / sizeof named[0]; k++)
        if (strlen(named[k].name) == n && memcmp(named[k].name, s, n) == 0)
            return utf8_put(out, named[k].cp);
    return 0;
}

// ---- runs ----

static unsigned cur_style(const ctx_t *c)
{
    unsigned st = 0;
    for (int b = 0; b < 6; b++)
        if (c->cnt[b] > 0) st |= 1u << b;
    if (c->link >= 0) st |= UI_VIEW_LINK;
    return st;
}

static int add_run(ctx_t *c, const char *s, size_t n, unsigned style)
{
    ui_view_model *d = c->d;
    if (n == 0 && !c->pend_break) return 0;
    if (c->pend_break) style |= UI_VIEW_BREAK;
    int link = (style & UI_VIEW_LINK) ? c->link : -1;
    int e = text_reserve(d, n);
    if (e) return e;
    bool merge = c->can_merge && !(style & UI_VIEW_BREAK) && d->nruns > 0
              && d->runs[d->nruns - 1].style == style && d->runs[d->nruns - 1].link == link;
    if (!merge) {
        if ((e = grow((void **)&d->runs, &d->runs_cap, d->nruns + 1, sizeof *d->runs))) return e;
        d->runs[d->nruns++] = (ui_view_run){ (uint32_t)d->text_len, 0, (uint16_t)style, (int16_t)link };
    }
    memcpy(d->text + d->text_len, s, n);
    d->text_len += n;
    d->text[d->text_len] = 0;
    d->runs[d->nruns - 1].len += (uint32_t)n;
    c->pend_break = false;
    c->can_merge = true;
    return 0;
}

// ---- blocks ----

static void close_implicit(ctx_t *c);

static int begin_block(ctx_t *c, int kind, int level)
{
    ui_view_model *d = c->d;
    // A tight list item's text block ends where the item's next block starts
    // (a code block, heading, rule or table), or its runs would be lost.
    close_implicit(c);
    int e = grow((void **)&d->blocks, &d->blocks_cap, d->nblocks + 1, sizeof *d->blocks);
    if (e) return e;
    ui_view_block *b = &d->blocks[d->nblocks];
    *b = (ui_view_block){ .kind = (uint8_t)kind, .level = (uint8_t)level,
        .quote = (uint8_t)(c->quote > 255 ? 255 : c->quote),
        .list = (uint8_t)(c->list > 255 ? 255 : c->list),
        .marker = c->pend_marker, .number = c->pend_number,
        .first = d->nruns, .table = -1 };
    if (c->list > 0)
        b->tight = c->lists[(c->list > MAX_LISTS ? MAX_LISTS : c->list) - 1].tight;
    c->pend_marker = 0;
    c->cur = d->nblocks++;
    c->implicit = false;
    c->can_merge = false;
    c->pend_break = false;
    return 0;
}

static void end_block(ctx_t *c)
{
    if (c->cur >= 0) {
        ui_view_block *b = &c->d->blocks[c->cur];
        if (b->kind != UI_VIEW_TABLE) b->count = c->d->nruns - b->first;
    }
    c->cur = -1;
    c->implicit = false;
}

static void close_implicit(ctx_t *c)
{
    if (c->implicit) end_block(c);
}

// A list item that ended (or was followed by a nested list) without a block
// of its own still shows its marker.
static int flush_marker(ctx_t *c)
{
    if (!c->pend_marker) return 0;
    int e = begin_block(c, UI_VIEW_PARA, 0);
    if (e) return e;
    end_block(c);
    return 0;
}

// GitHub's slug: lowercase ASCII letters, digits, '-', '_' and every non-ASCII
// byte stay; a space becomes '-'; the rest goes. Then a repeated slug gets -1, -2...
static char *make_anchor(const ui_view_model *d, const char *text)
{
    size_t n = strlen(text);
    char *base = ui__view_realloc(NULL, n + 16);
    if (!base) return NULL;
    size_t k = 0;
    for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
        if (*p >= 'A' && *p <= 'Z') base[k++] = (char)(*p + 32);
        else if ((*p >= 'a' && *p <= 'z') || (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' || *p >= 0x80)
            base[k++] = (char)*p;
        else if (*p == ' ') base[k++] = '-';
    }
    base[k] = 0;
    for (int tries = 0;; tries++) {
        size_t len = k;
        if (tries) len += (size_t)snprintf(base + k, 16, "-%d", tries);
        bool used = false;
        for (int i = 0; i < d->nheadings && !used; i++)
            used = strlen(d->headings[i].anchor) == len && memcmp(d->headings[i].anchor, base, len) == 0;
        if (!used) { base[len] = 0; return base; }
    }
}

static int add_heading(ctx_t *c)
{
    ui_view_model *d = c->d;
    ui_view_block *b = &d->blocks[c->cur];
    size_t n = 0;
    for (int i = b->first; i < d->nruns; i++) n += d->runs[i].len;
    char *text = ui__view_realloc(NULL, n + 1);
    if (!text) return ENOMEM;
    size_t k = 0;
    for (int i = b->first; i < d->nruns; i++) {
        memcpy(text + k, d->text + d->runs[i].off, d->runs[i].len);
        k += d->runs[i].len;
    }
    text[k] = 0;
    char *anchor = make_anchor(d, text);
    int e = anchor ? grow((void **)&d->headings, &d->headings_cap, d->nheadings + 1, sizeof *d->headings) : ENOMEM;
    if (e) { free(text); free(anchor); return e; }
    d->headings[d->nheadings++] = (ui_view_head){ c->cur, b->level, text, anchor };
    return ui__view_add_anchor(d, anchor, c->cur, b->first < d->nruns ? d->runs[b->first].off : (uint32_t)d->text_len);
}

int ui__view_add_anchor(ui_view_model *d, const char *name, int block, uint32_t off)
{
    size_t n = strlen(name);
    char *copy = ui__view_realloc(NULL, n + 1);
    if (!copy) return ENOMEM;
    memcpy(copy, name, n + 1);
    int e = grow((void **)&d->anchors, &d->anchors_cap, d->nanchors + 1, sizeof *d->anchors);
    if (e) { free(copy); return e; }
    d->anchors[d->nanchors++] = (ui_view_anchor){ copy, block, off };
    return 0;
}

// ---- tables ----

static int table_begin(ctx_t *c, const MD_BLOCK_TABLE_DETAIL *t)
{
    ui_view_model *d = c->d;
    int e = begin_block(c, UI_VIEW_TABLE, 0);
    if (e) return e;
    if ((e = grow((void **)&d->tables, &d->tables_cap, d->ntables + 1, sizeof *d->tables))) return e;
    int rows = (int)(t->head_row_count + t->body_row_count), cols = (int)t->col_count;
    size_t cells = (size_t)rows * (size_t)cols;
    ui_view_table *tb = &d->tables[d->ntables];
    *tb = (ui_view_table){ .rows = rows, .cols = cols, .head = true };
    tb->align = ui__view_realloc(NULL, (size_t)cols + 1);
    tb->span = ui__view_realloc(NULL, cells + 1);
    tb->cell_first = ui__view_realloc(NULL, (cells + 1) * sizeof(int));
    tb->cell_count = ui__view_realloc(NULL, (cells + 1) * sizeof(int));
    d->ntables++;                       // counted now so ui__view_free releases it
    if (!tb->align || !tb->span || !tb->cell_first || !tb->cell_count) return ENOMEM;
    memset(tb->align, 0, (size_t)cols + 1);
    memset(tb->span, 1, cells + 1);
    memset(tb->cell_first, 0, (cells + 1) * sizeof(int));
    memset(tb->cell_count, 0, (cells + 1) * sizeof(int));
    d->blocks[c->cur].table = d->ntables - 1;
    d->blocks[c->cur].first = d->nruns;
    c->tbl = d->ntables - 1;
    c->row = -1;
    c->col = 0;
    c->cell = -1;
    return 0;
}

static void cell_begin(ctx_t *c, const MD_BLOCK_TD_DETAIL *t)
{
    ui_view_table *tb = &c->d->tables[c->tbl];
    c->can_merge = false;
    c->pend_break = false;
    if (c->row < 0 || c->row >= tb->rows || c->col >= tb->cols) { c->cell = -2; c->col++; return; }
    c->cell = c->row * tb->cols + c->col;
    tb->cell_first[c->cell] = c->d->nruns;
    if (c->row == 0) tb->align[c->col] = t->align == MD_ALIGN_CENTER ? 1 : t->align == MD_ALIGN_RIGHT ? 2 : 0;
    c->col++;
}

static void cell_end(ctx_t *c)
{
    if (c->cell >= 0) {
        ui_view_table *tb = &c->d->tables[c->tbl];
        tb->cell_count[c->cell] = c->d->nruns - tb->cell_first[c->cell];
    }
    c->cell = -1;
}

// A tight list item's text (or image) has no P block: open one.
static int ensure_block(ctx_t *c)
{
    if (c->cur >= 0) return 0;
    int e = begin_block(c, UI_VIEW_PARA, 0);
    if (!e) c->implicit = true;
    return e;
}

// ---- images ----

static int img_begin(ctx_t *c, const MD_SPAN_IMG_DETAIL *det)
{
    ui_view_model *d = c->d;
    int e = ensure_block(c);
    if (e) return e;
    char *src = attr_text(&det->src);
    e = src ? grow((void **)&d->imgs, &d->imgs_cap, d->nimgs + 1, sizeof *d->imgs) : ENOMEM;
    if (e) { free(src); return e; }
    d->imgs[d->nimgs] = (ui_view_img){ c->cur, (uint32_t)d->nruns, 0, c->link, src, NULL };
    c->img = d->nimgs++;
    c->can_merge = false;               // the alt's runs are the image's alone
    return 0;
}

static int img_end(ctx_t *c)
{
    ui_view_model *d = c->d;
    ui_view_img *g = &d->imgs[c->img];
    c->img = -1;
    c->can_merge = false;
    g->run_count = (uint32_t)d->nruns - g->run_first;
    size_t n = 0;
    for (uint32_t i = g->run_first; i < g->run_first + g->run_count; i++) n += d->runs[i].len;
    g->alt = ui__view_realloc(NULL, n + 1);
    if (!g->alt) return ENOMEM;
    size_t k = 0;
    for (uint32_t i = g->run_first; i < g->run_first + g->run_count; i++) {
        memcpy(g->alt + k, d->text + d->runs[i].off, d->runs[i].len);
        k += d->runs[i].len;
    }
    g->alt[k] = 0;
    return 0;
}

// ---- md4c callbacks ----

static int enter_block(MD_BLOCKTYPE type, void *detail, void *ud)
{
    ctx_t *c = ud;
    int e = 0;
    if (c->err) return -1;
    switch (type) {
    case MD_BLOCK_QUOTE:
        close_implicit(c);
        c->quote++;
        break;
    case MD_BLOCK_UL:
    case MD_BLOCK_OL: {
        close_implicit(c);
        list_state ls = { .ordered = type == MD_BLOCK_OL };
        if (ls.ordered) {
            const MD_BLOCK_OL_DETAIL *o = detail;
            ls.tight = o->is_tight != 0; ls.next = (int)o->start;
        } else {
            ls.tight = ((const MD_BLOCK_UL_DETAIL *)detail)->is_tight != 0;
        }
        if (c->list < MAX_LISTS) c->lists[c->list] = ls;
        else c->lists[MAX_LISTS - 1] = ls;
        c->list++;
        break;
    }
    case MD_BLOCK_LI: {
        const MD_BLOCK_LI_DETAIL *li = detail;
        if ((e = flush_marker(c))) break;
        close_implicit(c);
        list_state *ls = &c->lists[(c->list > MAX_LISTS ? MAX_LISTS : c->list) - 1];
        c->pend_marker = li->is_task ? (li->task_mark == ' ' ? UI_VIEW_TASK : UI_VIEW_TASK_DONE)
                       : ls->ordered ? UI_VIEW_NUMBER : UI_VIEW_BULLET;
        c->pend_number = ls->ordered ? ls->next : 0;
        if (ls->ordered) ls->next++;
        break;
    }
    case MD_BLOCK_HR:
        if ((e = begin_block(c, UI_VIEW_RULE, 0))) break;
        end_block(c);
        break;
    case MD_BLOCK_H: {
        unsigned lv = ((const MD_BLOCK_H_DETAIL *)detail)->level;
        e = begin_block(c, UI_VIEW_HEADING, (int)(lv < 1 ? 1 : lv > 6 ? 6 : lv));
        break;
    }
    case MD_BLOCK_CODE:
        e = begin_block(c, UI_VIEW_CODEBLOCK, 0);
        break;
    case MD_BLOCK_HTML:
    case MD_BLOCK_P:
        e = begin_block(c, UI_VIEW_PARA, 0);
        break;
    case MD_BLOCK_TABLE:
        e = table_begin(c, detail);
        break;
    case MD_BLOCK_TR:
        c->row++;
        c->col = 0;
        break;
    case MD_BLOCK_TH:
    case MD_BLOCK_TD:
        cell_begin(c, detail);
        break;
    default:
        break;                          // DOC, THEAD, TBODY
    }
    c->err = e;
    return e ? -1 : 0;
}

static int leave_block(MD_BLOCKTYPE type, void *detail, void *ud)
{
    ctx_t *c = ud;
    int e = 0;
    (void)detail;
    if (c->err) return -1;
    switch (type) {
    case MD_BLOCK_QUOTE:
        close_implicit(c);
        c->quote--;
        break;
    case MD_BLOCK_UL:
    case MD_BLOCK_OL:
        c->list--;
        break;
    case MD_BLOCK_LI:
        close_implicit(c);
        e = flush_marker(c);
        break;
    case MD_BLOCK_H:
        e = add_heading(c);
        end_block(c);
        break;
    case MD_BLOCK_CODE: {
        ui_view_model *d = c->d;
        // md4c ends every line with "\n"; the last one is not a line break.
        if (d->nruns > c->d->blocks[c->cur].first && d->text_len > 0 && d->text[d->text_len - 1] == '\n') {
            ui_view_run *r = &d->runs[d->nruns - 1];
            d->text[--d->text_len] = 0;
            if (--r->len == 0) d->nruns--;
        }
        end_block(c);
        break;
    }
    case MD_BLOCK_HTML:
    case MD_BLOCK_P:
        end_block(c);
        break;
    case MD_BLOCK_TABLE:
        end_block(c);
        c->tbl = -1;
        break;
    case MD_BLOCK_TH:
    case MD_BLOCK_TD:
        cell_end(c);
        break;
    default:
        break;
    }
    c->err = e;
    return e ? -1 : 0;
}

// The attribute's text with its entities decoded, malloc'd (NULL: no memory).
static char *attr_text(const MD_ATTRIBUTE *a)
{
    char *s = ui__view_realloc(NULL, (size_t)a->size + 1);
    if (!s) return NULL;
    size_t k = 0;
    for (int i = 0; a->substr_offsets[i] < a->size; i++) {
        size_t from = a->substr_offsets[i], to = a->substr_offsets[i + 1];
        char buf[4];
        int n = a->substr_types[i] == MD_TEXT_ENTITY ? entity_decode(a->text + from, to - from, buf) : 0;
        if (n) { memcpy(s + k, buf, (size_t)n); k += (size_t)n; }
        else { memcpy(s + k, a->text + from, to - from); k += to - from; }
    }
    s[k] = 0;
    return s;
}

static int span_bit(MD_SPANTYPE t)
{
    switch (t) {
    case MD_SPAN_STRONG: return 0;
    case MD_SPAN_EM: return 1;
    case MD_SPAN_CODE: return 2;
    case MD_SPAN_DEL: return 3;
    case MD_SPAN_IMG: return 5;
    default: return -1;
    }
}

static int enter_span(MD_SPANTYPE type, void *detail, void *ud)
{
    ctx_t *c = ud;
    ui_view_model *d = c->d;
    if (c->err) return -1;
    if (type == MD_SPAN_A) {
        char *href = attr_text(&((const MD_SPAN_A_DETAIL *)detail)->href);
        int e = href ? grow((void **)&d->links, &d->links_cap, d->nlinks + 1, sizeof *d->links) : ENOMEM;
        if (e) { free(href); c->err = e; return -1; }
        d->links[d->nlinks] = href;
        c->link = d->nlinks++;
        if (c->link > INT16_MAX) { c->err = ENOMEM; return -1; }
        c->can_merge = false;
        return 0;
    }
    int b = span_bit(type);
    // Images in table cells (and nested in an alt) stay "[alt]" only.
    if (type == MD_SPAN_IMG && c->cnt[b] == 0 && c->tbl < 0) {
        int e = img_begin(c, detail);
        if (e) { c->err = e; return -1; }
    }
    if (b >= 0) c->cnt[b]++;
    return 0;
}

static int leave_span(MD_SPANTYPE type, void *detail, void *ud)
{
    ctx_t *c = ud;
    (void)detail;
    if (type == MD_SPAN_A) { c->link = -1; return 0; }
    if (c->err) return -1;
    int b = span_bit(type);
    if (b >= 0) c->cnt[b]--;
    if (type == MD_SPAN_IMG && c->cnt[b] == 0 && c->img >= 0) {
        int e = img_end(c);
        if (e) { c->err = e; return -1; }
    }
    return 0;
}

static int text_cb(MD_TEXTTYPE type, const MD_CHAR *s, MD_SIZE n, void *ud)
{
    ctx_t *c = ud;
    int e = 0;
    char buf[4];
    if (c->err) return -1;
    if (c->cell == -2) return 0;                // a table cell past the header's width
    if ((e = ensure_block(c))) { c->err = e; return -1; }
    unsigned st = cur_style(c);
    switch (type) {
    case MD_TEXT_BR:
        c->pend_break = true;
        return 0;
    case MD_TEXT_SOFTBR:
        e = add_run(c, " ", 1, st);
        break;
    case MD_TEXT_NULLCHAR:
        e = add_run(c, FFFD, 3, st);
        break;
    case MD_TEXT_ENTITY: {
        int k = entity_decode(s, n, buf);
        e = k ? add_run(c, buf, (size_t)k, st) : add_run(c, s, n, st);
        break;
    }
    case MD_TEXT_CODE:
        e = add_run(c, s, n, st | UI_VIEW_CODE);
        break;
    default:                                    // NORMAL, HTML
        e = add_run(c, s, n, st);
        break;
    }
    c->err = e;
    return e ? -1 : 0;
}

// ---- public ----

void ui__view_free(ui_view_model *d)
{
    free(d->text);
    free(d->runs);
    free(d->blocks);
    for (int i = 0; i < d->ntables; i++) {
        free(d->tables[i].align);
        free(d->tables[i].span);
        free(d->tables[i].cell_first);
        free(d->tables[i].cell_count);
    }
    free(d->tables);
    for (int i = 0; i < d->nlinks; i++) free(d->links[i]);
    free(d->links);
    for (int i = 0; i < d->nheadings; i++) {
        free(d->headings[i].text);
        free(d->headings[i].anchor);
    }
    free(d->headings);
    for (int i = 0; i < d->nfields; i++) {
        ui_view_field *f = &d->fields[i];
        free(f->name);
        free(f->value);
        free(f->label);
        for (int k = 0; k < f->noptions; k++) {
            free(f->options[k].label);
            free(f->options[k].value);
        }
        free(f->options);
    }
    free(d->fields);
    for (int i = 0; i < d->nforms; i++) free(d->forms[i].action);
    free(d->forms);
    for (int i = 0; i < d->nanchors; i++) free(d->anchors[i].name);
    free(d->anchors);
    for (int i = 0; i < d->nimgs; i++) {
        free(d->imgs[i].src);
        free(d->imgs[i].alt);
    }
    free(d->imgs);
    free(d->title);
    memset(d, 0, sizeof *d);
}

int ui__view_parse_markdown(ui_view_model *d, const char *src, size_t len)
{
    memset(d, 0, sizeof *d);
    if (len > UINT32_MAX / 2) return EINVAL;
    ctx_t c = { .d = d, .link = -1, .cur = -1, .tbl = -1, .cell = -1, .img = -1 };
    MD_PARSER p = {
        .abi_version = 0,
        .flags = MD_DIALECT_GITHUB | MD_FLAG_NOHTML,
        .enter_block = enter_block, .leave_block = leave_block,
        .enter_span = enter_span, .leave_span = leave_span, .text = text_cb,
    };
    int rc = md_parse(src, (MD_SIZE)len, &p, &c);
    if (c.err || rc) {
        int e = c.err ? c.err : EINVAL;
        ui__view_free(d);
        return e;
    }
    return 0;
}
