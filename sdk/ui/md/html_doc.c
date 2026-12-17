// HTML into the Markdown view's document model (task 14.3e): the tokens of
// html_tok.c become the same blocks, runs and links md_doc.c builds from md4c.
// Pure: no drawing. The page is forgiving: a stack of the open elements gives
// the implied closes (a new <li> closes the open one, </ul> closes its items,
// an end tag with no open match is ignored) and the end of input closes all.
//
// Whitespace collapses outside <pre>. A block is opened by its first visible
// text, so empty containers leave nothing. Inside a table cell no blocks are
// made (the cell holds runs): block elements there only break the line.
#include "md_internal.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "html_tok.h"

#define MAX_LISTS 32    // as md_doc.c: deeper lists share the last state
#define MAX_STACK 256   // open elements kept; deeper ones are not tracked
#define ALT_MAX 200

enum {
    T_NONE, T_BLOCK, T_P, T_UL, T_OL, T_LI, T_DL, T_DT, T_DD, T_BQ, T_TABLE, T_TR, T_TD,
    T_PRE, T_H, T_A, T_INL, T_BR, T_HR, T_IMG, T_IFRAME, T_TITLE,
    T_FORM, T_INPUT, T_SELECT, T_OPTION, T_OPTGROUP, T_TEXTAREA, T_BUTTON,
};

// Style bits are the bit positions of md_doc.c's counters (UI_MD_BOLD..STRIKE).
static const struct { const char *name; uint8_t tag, arg; } tags[] = {
    {"p", T_P, 0}, {"ul", T_UL, 0}, {"ol", T_OL, 0}, {"li", T_LI, 0}, {"dl", T_DL, 0},
    {"dt", T_DT, 0}, {"dd", T_DD, 0}, {"blockquote", T_BQ, 0}, {"table", T_TABLE, 0},
    {"tr", T_TR, 0}, {"td", T_TD, 0}, {"th", T_TD, 1}, {"pre", T_PRE, 0},
    {"h1", T_H, 1}, {"h2", T_H, 2}, {"h3", T_H, 3}, {"h4", T_H, 4}, {"h5", T_H, 5}, {"h6", T_H, 6},
    {"a", T_A, 0}, {"br", T_BR, 0}, {"hr", T_HR, 0}, {"img", T_IMG, 0}, {"iframe", T_IFRAME, 0},
    {"title", T_TITLE, 0},
    {"form", T_FORM, 0}, {"input", T_INPUT, 0}, {"select", T_SELECT, 0}, {"option", T_OPTION, 0},
    {"optgroup", T_OPTGROUP, 0}, {"textarea", T_TEXTAREA, 0}, {"button", T_BUTTON, 0},
    {"b", T_INL, 0}, {"strong", T_INL, 0}, {"i", T_INL, 1}, {"em", T_INL, 1}, {"cite", T_INL, 1},
    {"var", T_INL, 1}, {"code", T_INL, 2}, {"tt", T_INL, 2}, {"kbd", T_INL, 2}, {"samp", T_INL, 2},
    {"s", T_INL, 3}, {"del", T_INL, 3}, {"strike", T_INL, 3},
    {"div", T_BLOCK, 0}, {"section", T_BLOCK, 0}, {"article", T_BLOCK, 0}, {"header", T_BLOCK, 0},
    {"footer", T_BLOCK, 0}, {"nav", T_BLOCK, 0}, {"aside", T_BLOCK, 0}, {"main", T_BLOCK, 0},
    {"figure", T_BLOCK, 0}, {"figcaption", T_BLOCK, 0}, {"address", T_BLOCK, 0},
    {"fieldset", T_BLOCK, 0}, {"center", T_BLOCK, 0}, {"details", T_BLOCK, 0},
    {"summary", T_BLOCK, 0}, {"body", T_BLOCK, 0}, {"html", T_BLOCK, 0},
    {"head", T_BLOCK, 0}, {"menu", T_BLOCK, 0}, {"dir", T_BLOCK, 0}, {"legend", T_BLOCK, 0},
    {"noscript", T_BLOCK, 0},
};

// Stack entry. aux: T_H the level; T_INL the style bit; T_TD 1 for <th>; and
// "skip": the element made no structure (see start()).
typedef struct { uint8_t tag, arg; bool skip; } el;

typedef struct { int row, col, first, count; uint8_t align; } cell_t;

// A growing string (the title, a button's label, an option's label, a textarea).
typedef struct { char *p; size_t len, cap; } sbuf;

// What an element that swallows its content is collecting (field_token()).
enum { M_NONE, M_BUTTON, M_SELECT, M_TEXTAREA };
typedef struct { bool tight, ordered; int next; } list_state;

typedef struct {
    ui_md_doc *d;
    int err;
    el stack[MAX_STACK]; int depth;
    int cnt[6];                 // open spans per style bit
    int link;                   // current link index, or -1
    int quote, list;
    list_state lists[MAX_LISTS];
    uint8_t pend_marker; int pend_number;
    int cur;                    // the open block, or -1
    bool pend_break, can_merge, last_space;
    bool explicit_p;            // the next paragraph came from <p> (not tight in a list)
    bool pre, pre_first;
    bool in_title, title_done;
    sbuf title;
    int form;                   // the open form's index, or -1
    int mode, fld;              // M_*: the field being filled, doc.fields[fld]
    bool in_opt, opt_has_value; // inside an <option> of the open select
    sbuf txt;                   // the label or textarea text being collected
    bool ta_first;              // textarea: the next text starts the value
    char *head_id;              // the open heading's id attribute, or NULL
    // tables: tdepth counts open <table>s; only the outermost builds a table
    int tdepth, row, col, cell;     // cell: index in cells of the open one, or -1
    bool in_row;
    cell_t *cells; int ncells, cells_cap;
    int tblock;                 // the table's block
} ctx_t;

// ---- runs and blocks ----

static unsigned cur_style(const ctx_t *c)
{
    unsigned st = 0;
    for (int b = 0; b < 6; b++)
        if (c->cnt[b] > 0) st |= 1u << b;
    if (c->link >= 0) st |= UI_MD_LINK;
    return st;
}

static int add_run(ctx_t *c, const char *s, size_t n, unsigned style)
{
    ui_md_doc *d = c->d;
    if (n == 0) return 0;
    if (c->pend_break) style |= UI_MD_BREAK;
    int link = (style & UI_MD_LINK) ? c->link : -1;
    int e = ui__md_text_reserve(d, n);
    if (e) return e;
    bool merge = c->can_merge && !(style & UI_MD_BREAK) && d->nruns > 0
              && d->runs[d->nruns - 1].style == style && d->runs[d->nruns - 1].link == link;
    if (!merge) {
        if ((e = ui__md_grow((void **)&d->runs, &d->runs_cap, d->nruns + 1, sizeof *d->runs))) return e;
        d->runs[d->nruns++] = (ui_md_run){ (uint32_t)d->text_len, 0, (uint8_t)style, (int16_t)link };
    }
    memcpy(d->text + d->text_len, s, n);
    d->text_len += n;
    d->text[d->text_len] = 0;
    d->runs[d->nruns - 1].len += (uint32_t)n;
    c->pend_break = false;
    c->can_merge = true;
    return 0;
}

// Takes one trailing space off the last run if it belongs to [first, nruns).
static void trim_space(ctx_t *c, int first)
{
    ui_md_doc *d = c->d;
    if (c->pre || d->nruns <= first || d->text_len == 0 || d->text[d->text_len - 1] != ' ') return;
    ui_md_run *r = &d->runs[d->nruns - 1];
    if ((r->style & UI_MD_FIELD) || r->off + r->len != d->text_len) return;
    d->text[--d->text_len] = 0;
    if (--r->len == 0) d->nruns--;
}

static void end_block(ctx_t *c)
{
    if (c->cur >= 0) {
        ui_md_block *b = &c->d->blocks[c->cur];
        if (b->kind == UI_MD_PARA || b->kind == UI_MD_HEADING) trim_space(c, b->first);
        if (b->kind != UI_MD_TABLE) b->count = c->d->nruns - b->first;
    }
    c->cur = -1;
    c->pend_break = false;
    c->can_merge = false;
    c->last_space = true;
}

static int begin_block(ctx_t *c, int kind, int level)
{
    ui_md_doc *d = c->d;
    end_block(c);
    int e = ui__md_grow((void **)&d->blocks, &d->blocks_cap, d->nblocks + 1, sizeof *d->blocks);
    if (e) return e;
    ui_md_block *b = &d->blocks[d->nblocks];
    *b = (ui_md_block){ .kind = (uint8_t)kind, .level = (uint8_t)level,
        .quote = (uint8_t)(c->quote > 255 ? 255 : c->quote),
        .list = (uint8_t)(c->list > 255 ? 255 : c->list),
        .marker = c->pend_marker, .number = c->pend_number,
        .first = d->nruns, .table = -1 };
    if (c->list > 0)
        b->tight = !c->explicit_p &&
                   c->lists[(c->list > MAX_LISTS ? MAX_LISTS : c->list) - 1].tight;
    c->explicit_p = false;
    c->pend_marker = 0;
    c->cur = d->nblocks++;
    return 0;
}

// A list item that ended without a block of its own still shows its marker.
static int flush_marker(ctx_t *c)
{
    if (!c->pend_marker) return 0;
    int e = begin_block(c, UI_MD_PARA, 0);
    if (e) return e;
    end_block(c);
    return 0;
}

static bool in_cell(const ctx_t *c) { return c->cell >= 0; }

// A block is open that holds what comes next and must not be broken by a new
// one: a code block, a heading, or a table outside its cells.
static bool blocked(const ctx_t *c)
{
    if (in_cell(c) || c->cur < 0) return false;
    int k = c->d->blocks[c->cur].kind;
    return k == UI_MD_CODEBLOCK || k == UI_MD_HEADING || k == UI_MD_TABLE;
}

static bool has_runs(const ctx_t *c)
{
    if (in_cell(c)) return c->d->nruns > c->cells[c->cell].first;
    return c->cur >= 0 && c->d->nruns > c->d->blocks[c->cur].first;
}

// A block element starts or ends: close the paragraph, or in a cell break the line.
static void block_break(ctx_t *c)
{
    if (blocked(c)) return;
    if (in_cell(c)) {
        if (has_runs(c)) c->pend_break = true;
        c->last_space = true;
    } else {
        end_block(c);
    }
}

// Makes sure text has a place: the open block, a cell, or a new paragraph.
// False: the text has none (inside a table, outside its cells) and is dropped.
static bool place_for_text(ctx_t *c, int *e)
{
    *e = 0;
    if (in_cell(c)) return true;
    if (c->cur >= 0) return c->d->blocks[c->cur].kind != UI_MD_TABLE;
    *e = begin_block(c, UI_MD_PARA, 0);
    return *e == 0;
}

// ---- text ----

static bool is_ws(unsigned char ch) { return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == '\f'; }

// Adds page text: collapses whitespace (not in <pre>), turns a no-break space
// into a plain one, drops control characters.
static int add_text(ctx_t *c, const char *s, size_t n)
{
    char buf[256];
    size_t k = 0;
    int e = 0;
    for (size_t i = 0; i < n && !e; i++) {
        unsigned char ch = (unsigned char)s[i];
        if (ch == 0xC2 && i + 1 < n && (unsigned char)s[i + 1] == 0xA0) { ch = ' '; i++; }
        if (c->pre) {
            if (ch == '\r') continue;
            if (ch == '\n' && c->pre_first) { c->pre_first = false; continue; }
            if (ch < 0x20 && ch != '\n' && ch != '\t') continue;
        } else if (is_ws(ch)) {
            if (c->last_space) continue;
            ch = ' ';
        } else if (ch < 0x20 || ch == 0x7F) {
            continue;
        }
        if (k == 0) {                   // the first byte kept: there must be a place for it
            if (!place_for_text(c, &e)) {
                if (e) return e;
                return 0;               // the rest has no place either
            }
        }
        c->pre_first = false;
        buf[k++] = (char)ch;
        c->last_space = ch == ' ' && !c->pre;
        if (k == sizeof buf) {
            e = add_run(c, buf, k, c->pre ? (cur_style(c) & ~(unsigned)UI_MD_LINK) | UI_MD_CODE : cur_style(c));
            k = 0;
        }
    }
    if (!e && k) e = add_run(c, buf, k, c->pre ? (cur_style(c) & ~(unsigned)UI_MD_LINK) | UI_MD_CODE : cur_style(c));
    return e;
}

static int sb_put(sbuf *b, char ch)
{
    if (b->len + 2 > b->cap) {
        size_t nc = b->cap ? b->cap * 2 : 64;
        char *np = ui__md_realloc(b->p, nc);
        if (!np) return ENOMEM;
        b->p = np;
        b->cap = nc;
    }
    b->p[b->len++] = ch;
    b->p[b->len] = 0;
    return 0;
}

// Adds s[0..n) with whitespace collapsed and no leading space.
static int sb_collapse(sbuf *b, const char *s, size_t n)
{
    int e = 0;
    for (size_t i = 0; i < n && !e; i++) {
        unsigned char ch = (unsigned char)s[i];
        if (is_ws(ch)) {
            if (b->len == 0 || b->p[b->len - 1] == ' ') continue;
            ch = ' ';
        } else if (ch < 0x20 || ch == 0x7F) {
            continue;
        }
        e = sb_put(b, (char)ch);
    }
    return e;
}

static void sb_trim(sbuf *b)
{
    while (b->len > 0 && b->p[b->len - 1] == ' ') b->p[--b->len] = 0;
}

// ---- links and images ----

static const char *attr(const ui__html_token *t, const char *name)
{
    for (int i = 0; i < t->nattrs; i++)
        if (strcmp(t->attrs[i].name, name) == 0) return t->attrs[i].value ? t->attrs[i].value : "";
    return NULL;
}

// A new link target (copied, whitespace trimmed); its index, or -1 with c->err.
static int new_link(ctx_t *c, const char *href)
{
    ui_md_doc *d = c->d;
    while (is_ws((unsigned char)*href)) href++;
    size_t n = strlen(href);
    while (n > 0 && is_ws((unsigned char)href[n - 1])) n--;
    if (d->nlinks > INT16_MAX - 1) return -1;       // no more links: the text stays plain
    int e = ui__md_grow((void **)&d->links, &d->links_cap, d->nlinks + 1, sizeof *d->links);
    char *copy = e ? NULL : ui__md_realloc(NULL, n + 1);
    if (e || !copy) { c->err = ENOMEM; return -1; }
    memcpy(copy, href, n);
    copy[n] = 0;
    d->links[d->nlinks] = copy;
    return d->nlinks++;
}

// Whitespace-collapsed copy of s into out (cap bytes with the NUL); the length.
static size_t collapse(char *out, size_t cap, const char *s)
{
    size_t k = 0;
    bool sp = true;
    for (const unsigned char *p = (const unsigned char *)s; *p && k + 4 < cap; p++) {
        if (is_ws(*p)) { if (!sp) { out[k++] = ' '; sp = true; } continue; }
        if (*p < 0x20 || *p == 0x7F) continue;
        out[k++] = (char)*p;
        sp = false;
    }
    while (k > 0 && out[k - 1] == ' ') k--;
    while (k > 0 && ((unsigned char)out[k - 1] & 0xC0) == 0x80 && k >= cap - 8) k--;   // cut sequence
    out[k] = 0;
    return k;
}

// Adds a run of its own (an image's alt text, a frame's mark) as a link to
// target (NULL: none; inside an <a> the <a>'s link is kept).
static int add_piece(ctx_t *c, const char *text, size_t n, unsigned extra, const char *target)
{
    int e;
    if (!place_for_text(c, &e)) return e;
    int saved = c->link;
    if (target && c->link < 0) {
        c->link = new_link(c, target);
        if (c->err) return c->err;
    }
    c->can_merge = false;
    e = add_run(c, text, n, cur_style(c) | extra);
    c->can_merge = false;
    c->link = saved;
    c->last_space = false;
    return e;
}

static int do_img(ctx_t *c, const ui__html_token *t)
{
    const char *src = attr(t, "src"), *alt = attr(t, "alt");
    char text[ALT_MAX + 8];
    size_t n = alt ? collapse(text, sizeof text, alt) : 0;
    if (n == 0) {
        const char *w = attr(t, "width"), *h = attr(t, "height");
        if ((w && (strcmp(w, "0") == 0 || strcmp(w, "1") == 0)) ||
            (h && (strcmp(h, "0") == 0 || strcmp(h, "1") == 0)))
            return 0;                                   // a tracking pixel
        if (!src || !*src) return 0;
        const char *name = src, *end = src + strlen(src);
        for (const char *p = src; p < end; p++) {
            if (*p == '?' || *p == '#') { end = p; break; }
        }
        for (const char *p = src; p < end; p++)
            if (*p == '/') name = p + 1;
        char tmp[ALT_MAX + 8];
        size_t m = (size_t)(end - name) < sizeof tmp - 1 ? (size_t)(end - name) : sizeof tmp - 1;
        memcpy(tmp, name, m);
        tmp[m] = 0;
        n = strncmp(src, "data:", 5) == 0 ? 0 : collapse(text, sizeof text, tmp);
        if (n == 0) { memcpy(text, "image", 5); n = 5; }
    }
    const char *target = src && *src && strncmp(src, "data:", 5) != 0 ? src : NULL;
    return add_piece(c, text, n, UI_MD_ALT, target);
}

// ---- headings ----

static int add_heading(ctx_t *c, const char *id)
{
    ui_md_doc *d = c->d;
    ui_md_block *b = &d->blocks[c->cur];
    size_t n = 0;
    for (int i = b->first; i < d->nruns; i++) n += d->runs[i].len;
    char *text = ui__md_realloc(NULL, n + 1);
    if (!text) return ENOMEM;
    size_t k = 0;
    for (int i = b->first; i < d->nruns; i++) {
        memcpy(text + k, d->text + d->runs[i].off, d->runs[i].len);
        k += d->runs[i].len;
    }
    text[k] = 0;
    char *anchor;
    if (id && *id) {
        anchor = ui__md_realloc(NULL, strlen(id) + 1);
        if (anchor) strcpy(anchor, id);
    } else {
        anchor = ui__md_make_anchor(d, text);
    }
    int e = anchor ? ui__md_grow((void **)&d->headings, &d->headings_cap, d->nheadings + 1, sizeof *d->headings) : ENOMEM;
    if (e) { free(text); free(anchor); return e; }
    d->headings[d->nheadings++] = (ui_md_head){ c->cur, b->level, text, anchor };
    return 0;
}

// ---- forms ----

static bool ci_eq(const char *a, const char *b)
{
    for (; *a && *b; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return false;
    }
    return *a == *b;
}

static bool ci_has(const char *s, const char *lit)
{
    for (; *s; s++) {
        size_t i = 0;
        while (lit[i] && s[i] && (s[i] | 0x20) == lit[i]) i++;
        if (!lit[i]) return true;
    }
    return false;
}

static char *dup_n(ctx_t *c, const char *s, size_t n)
{
    char *p = ui__md_realloc(NULL, n + 1);
    if (!p) { c->err = ENOMEM; return NULL; }
    memcpy(p, s, n);
    p[n] = 0;
    return p;
}

static char *dup_str(ctx_t *c, const char *s) { return dup_n(c, s, strlen(s)); }

static int attr_int(const ui__html_token *t, const char *name)
{
    const char *v = attr(t, name);
    long n = v ? strtol(v, NULL, 10) : 0;
    return n < 0 ? 0 : n > 10000 ? 10000 : (int)n;
}

static void new_form(ctx_t *c, const ui__html_token *t)
{
    ui_md_doc *d = c->d;
    c->form = -1;
    if (d->nforms >= INT16_MAX) return;
    if ((c->err = ui__md_grow((void **)&d->forms, &d->forms_cap, d->nforms + 1, sizeof *d->forms))) return;
    ui_md_form *f = &d->forms[d->nforms];
    const char *act = attr(t, "action"), *enc = attr(t, "enctype");
    *f = (ui_md_form){ .method = (attr(t, "method") && ci_eq(attr(t, "method"), "post")) ? UI_MD_POST : UI_MD_GET,
                       .multipart = enc && ci_has(enc, "multipart/form-data") };
    f->action = dup_str(c, act ? act : "");
    d->nforms++;                                // counted now so ui__md_free releases it
    if (!c->err) c->form = d->nforms - 1;
}

// A new field of the open form (or none) with the attributes every kind shares;
// its index, or -1 with c->err (or at the limit of fields).
static int new_field(ctx_t *c, int kind, const ui__html_token *t)
{
    ui_md_doc *d = c->d;
    if (d->nfields >= INT16_MAX - 1) return -1;
    if ((c->err = ui__md_grow((void **)&d->fields, &d->fields_cap, d->nfields + 1, sizeof *d->fields))) return -1;
    ui_md_field *f = &d->fields[d->nfields];
    const char *name = attr(t, "name"), *value = attr(t, "value");
    *f = (ui_md_field){ .kind = (uint8_t)kind, .form = c->form,
        .checked = attr(t, "checked") != NULL, .disabled = attr(t, "disabled") != NULL,
        .size = attr_int(t, "size"), .maxlength = attr_int(t, "maxlength"),
        .rows = attr_int(t, "rows"), .cols = attr_int(t, "cols") };
    d->nfields++;                               // counted now so ui__md_free releases it
    f->name = dup_str(c, name ? name : "");
    if (!value) value = kind == UI_MD_F_CHECK || kind == UI_MD_F_RADIO ? "on" : "";
    f->value = dup_str(c, value);
    f->label = dup_str(c, "");
    return c->err ? -1 : d->nfields - 1;
}

// The field as a run of its own in the flow (not in <pre>: it keeps its record only).
static int add_field_run(ctx_t *c, int idx)
{
    ui_md_doc *d = c->d;
    int e = 0;
    if (c->pre || !place_for_text(c, &e)) return e;
    if ((e = ui__md_grow((void **)&d->runs, &d->runs_cap, d->nruns + 1, sizeof *d->runs))) return e;
    unsigned style = UI_MD_FIELD | (c->pend_break ? UI_MD_BREAK : 0);
    d->runs[d->nruns++] = (ui_md_run){ (uint32_t)d->text_len, 0, (uint16_t)style, (int16_t)idx };
    c->pend_break = false;
    c->can_merge = false;
    c->last_space = false;
    return 0;
}

static void set_label(ctx_t *c, ui_md_field *f, const char *text)
{
    char *l = dup_str(c, text);
    if (!l) return;
    free(f->label);
    f->label = l;
}

static void do_input(ctx_t *c, const ui__html_token *t)
{
    const char *ty = attr(t, "type");
    int kind = UI_MD_F_TEXT;
    if (ty) {
        if (ci_eq(ty, "password")) kind = UI_MD_F_PASSWORD;
        else if (ci_eq(ty, "hidden")) kind = UI_MD_F_HIDDEN;
        else if (ci_eq(ty, "checkbox")) kind = UI_MD_F_CHECK;
        else if (ci_eq(ty, "radio")) kind = UI_MD_F_RADIO;
        else if (ci_eq(ty, "submit") || ci_eq(ty, "image")) kind = UI_MD_F_SUBMIT;
        else if (ci_eq(ty, "reset")) kind = UI_MD_F_RESET;
        else if (ci_eq(ty, "button")) kind = UI_MD_F_BUTTON;
        else if (ci_eq(ty, "file")) kind = UI_MD_F_UNSUPPORTED;
    }
    int idx = new_field(c, kind, t);
    if (idx < 0 || kind == UI_MD_F_HIDDEN) return;
    ui_md_field *f = &c->d->fields[idx];
    if (kind == UI_MD_F_SUBMIT || kind == UI_MD_F_RESET || kind == UI_MD_F_BUTTON) {
        const char *alt = attr(t, "alt");
        set_label(c, f, attr(t, "value") ? f->value : kind == UI_MD_F_RESET ? "Reset"
                        : kind == UI_MD_F_SUBMIT ? (alt && *alt ? alt : "Submit") : "");
        if (c->err) return;
    }
    c->err = add_field_run(c, idx);
}

// ---- fields that swallow their content: <button>, <select>, <textarea> ----

static void finish_option(ctx_t *c)
{
    if (!c->in_opt) return;
    c->in_opt = false;
    ui_md_field *f = &c->d->fields[c->fld];
    ui_md_option *o = &f->options[f->noptions - 1];
    sb_trim(&c->txt);
    free(o->label);
    o->label = dup_str(c, c->txt.p ? c->txt.p : "");
    if (!c->opt_has_value && !c->err) {
        free(o->value);
        o->value = dup_str(c, o->label);
    }
}

static void new_option(ctx_t *c, const ui__html_token *t)
{
    finish_option(c);
    if (c->err) return;
    ui_md_field *f = &c->d->fields[c->fld];
    ui_md_option *arr = ui__md_realloc(f->options, ((size_t)f->noptions + 1) * sizeof *arr);
    if (!arr) { c->err = ENOMEM; return; }      // one at a time: a select has few options
    f->options = arr;
    ui_md_option *o = &f->options[f->noptions];
    const char *v = attr(t, "value");
    bool sel = attr(t, "selected") != NULL;
    *o = (ui_md_option){ .selected = sel };
    f->noptions++;
    o->label = dup_str(c, "");
    if (v) o->value = dup_str(c, v);
    c->opt_has_value = v != NULL;
    c->in_opt = true;
    c->txt.len = 0;
    if (c->txt.p) c->txt.p[0] = 0;
    if (sel)                                    // one choice: the last "selected" wins
        for (int i = 0; i < f->noptions - 1; i++) f->options[i].selected = false;
}

// Ends the open button, select or textarea (also at the end of the page).
static void finish_mode(ctx_t *c)
{
    if (c->mode == M_NONE) return;
    ui_md_field *f = &c->d->fields[c->fld];
    switch (c->mode) {
    case M_BUTTON:
        sb_trim(&c->txt);
        if (c->txt.len) set_label(c, f, c->txt.p);
        else if (!*f->label) set_label(c, f, f->kind == UI_MD_F_RESET ? "Reset"
                                              : f->kind == UI_MD_F_SUBMIT ? "Submit" : "Button");
        break;
    case M_SELECT: {
        finish_option(c);
        bool any = false;
        for (int i = 0; i < f->noptions; i++) any |= f->options[i].selected;
        if (!any && f->noptions > 0) f->options[0].selected = true;
        break;
    }
    case M_TEXTAREA:
        free(f->value);
        f->value = dup_str(c, c->txt.p ? c->txt.p : "");
        break;
    }
    c->mode = M_NONE;
    c->txt.len = 0;
    if (c->txt.p) c->txt.p[0] = 0;
}

static void begin_mode(ctx_t *c, int mode, int kind, const ui__html_token *t)
{
    finish_mode(c);
    if (c->err) return;
    int idx = new_field(c, kind, t);
    if (idx < 0) return;
    if (!c->err) c->err = add_field_run(c, idx);
    if (c->err) return;
    c->mode = mode;
    c->fld = idx;
    c->txt.len = 0;
    if (c->txt.p) c->txt.p[0] = 0;
    c->ta_first = true;
}

// While a button, select or textarea is open its content is not page text.
// True when the token was consumed; false: finish_mode() ran and the token goes on.
static bool field_token(ctx_t *c, const ui__html_token *t)
{
    const char *nm = t->kind == UI__HTML_TEXT ? "" : t->name;
    switch (c->mode) {
    case M_TEXTAREA:
        if (t->kind == UI__HTML_END && strcmp(nm, "textarea") == 0) { finish_mode(c); return true; }
        for (size_t i = 0; t->kind == UI__HTML_TEXT && i < t->len && !c->err; i++) {
            if (t->text[i] == '\r') continue;
            if (c->ta_first && t->text[i] == '\n') { c->ta_first = false; continue; }
            c->ta_first = false;
            c->err = sb_put(&c->txt, t->text[i]);
        }
        return true;
    case M_BUTTON:
        if (t->kind == UI__HTML_TEXT) { c->err = sb_collapse(&c->txt, t->text, t->len); return true; }
        if (strcmp(nm, "button") == 0 && t->kind == UI__HTML_END) { finish_mode(c); return true; }
        if (t->kind == UI__HTML_START ? strcmp(nm, "button") != 0 : strcmp(nm, "form") != 0) return true;
        finish_mode(c);
        return false;
    case M_SELECT:
        if (t->kind == UI__HTML_TEXT) {
            if (c->in_opt) c->err = sb_collapse(&c->txt, t->text, t->len);
            return true;
        }
        if (t->kind == UI__HTML_START) {
            if (strcmp(nm, "option") == 0) { new_option(c, t); return true; }
            if (strcmp(nm, "optgroup") == 0) { finish_option(c); return true; }
        } else {
            if (strcmp(nm, "select") == 0) { finish_mode(c); return true; }
            if (strcmp(nm, "option") == 0 || strcmp(nm, "optgroup") == 0) { finish_option(c); return true; }
            if (strcmp(nm, "form") != 0) return true;
        }
        finish_mode(c);                         // another element ends the select
        return false;
    }
    return false;
}

// ---- tables ----

static int cell_begin(ctx_t *c, const ui__html_token *t, bool th)
{
    (void)th;
    int e = ui__md_grow((void **)&c->cells, &c->cells_cap, c->ncells + 1, sizeof *c->cells);
    if (e) return e;
    if (!c->in_row) { c->row++; c->col = 0; c->in_row = true; }
    const char *al = attr(t, "align");
    uint8_t a = al && strcmp(al, "center") == 0 ? 1 : al && strcmp(al, "right") == 0 ? 2 : 0;
    c->cells[c->ncells] = (cell_t){ c->row, c->col++, c->d->nruns, 0, a };
    c->cell = c->ncells++;
    c->can_merge = false;
    c->pend_break = false;
    c->last_space = true;
    return 0;
}

static void cell_end(ctx_t *c)
{
    if (c->cell < 0) return;
    cell_t *ce = &c->cells[c->cell];
    trim_space(c, ce->first);
    ce->count = c->d->nruns - ce->first;
    c->cell = -1;
    c->pend_break = false;
    c->can_merge = false;
}

static int table_end(ctx_t *c)
{
    ui_md_doc *d = c->d;
    int rows = c->ncells ? c->row + 1 : 0, cols = 0;
    for (int i = 0; i < c->ncells; i++)
        if (c->cells[i].col + 1 > cols) cols = c->cells[i].col + 1;
    c->cur = -1;
    if (rows == 0) { d->nblocks--; return 0; }      // no cells: no table
    int e = ui__md_grow((void **)&d->tables, &d->tables_cap, d->ntables + 1, sizeof *d->tables);
    if (e) return e;
    size_t ncell = (size_t)rows * (size_t)cols;
    ui_md_table *tb = &d->tables[d->ntables];
    *tb = (ui_md_table){ .rows = rows, .cols = cols };
    tb->align = ui__md_realloc(NULL, (size_t)cols + 1);
    tb->cell_first = ui__md_realloc(NULL, (ncell + 1) * sizeof(int));
    tb->cell_count = ui__md_realloc(NULL, (ncell + 1) * sizeof(int));
    d->ntables++;                                   // counted now so ui__md_free releases it
    if (!tb->align || !tb->cell_first || !tb->cell_count) return ENOMEM;
    memset(tb->align, 0, (size_t)cols + 1);
    memset(tb->cell_first, 0, (ncell + 1) * sizeof(int));
    memset(tb->cell_count, 0, (ncell + 1) * sizeof(int));
    for (int i = 0; i < c->ncells; i++) {
        const cell_t *ce = &c->cells[i];
        size_t k = (size_t)ce->row * (size_t)cols + (size_t)ce->col;
        tb->cell_first[k] = ce->first;
        tb->cell_count[k] = ce->count;
        if (ce->row == 0) tb->align[ce->col] = ce->align;
    }
    d->blocks[c->tblock].table = d->ntables - 1;
    return 0;
}

// ---- the element stack ----

static int rank(uint8_t tag)
{
    switch (tag) {
    case T_LI: case T_DT: case T_DD: case T_TD: return 1;
    case T_UL: case T_OL: case T_DL: case T_TR: return 2;
    case T_TABLE: case T_BQ: return 3;
    default: return 0;
    }
}

// Elements that close each other: both table cells, all headings, all styles
// of one bit.
static int key(uint8_t tag, uint8_t arg)
{
    return tag == T_INL ? 100 + arg : tag;
}

static void pop_entry(ctx_t *c)
{
    el e = c->stack[--c->depth];
    ui_md_doc *d = c->d;
    if (c->err) return;
    switch (e.tag) {
    case T_FORM:
        c->form = -1;
        block_break(c);
        break;
    case T_UL: case T_OL:
        end_block(c);
        c->list--;
        break;
    case T_LI:
        if (!e.skip) { end_block(c); c->err = flush_marker(c); }
        else block_break(c);
        break;
    case T_DT:
        c->cnt[0]--;
        block_break(c);
        break;
    case T_DD:
        c->list--;
        block_break(c);
        break;
    case T_BQ:
        block_break(c);
        c->quote--;
        break;
    case T_H:
        if (e.skip) break;
        if (in_cell(c)) { c->cnt[0]--; block_break(c); break; }
        if (c->cur >= 0 && d->blocks[c->cur].kind == UI_MD_HEADING) {
            if (d->nruns == d->blocks[c->cur].first) {      // empty heading: none
                d->nblocks--;
                c->cur = -1;
            } else {
                trim_space(c, d->blocks[c->cur].first);
                c->err = add_heading(c, c->head_id);
                end_block(c);
            }
        }
        break;
    case T_PRE:
        if (e.skip) break;
        if (e.arg) { c->cnt[2]--; block_break(c); break; }  // inside a cell
        c->pre = false;
        if (c->cur >= 0 && d->blocks[c->cur].kind == UI_MD_CODEBLOCK) {
            if (d->nruns > d->blocks[c->cur].first && d->text_len > 0 && d->text[d->text_len - 1] == '\n') {
                ui_md_run *r = &d->runs[d->nruns - 1];
                d->text[--d->text_len] = 0;
                if (--r->len == 0) d->nruns--;
            }
            if (d->nruns == d->blocks[c->cur].first) { d->nblocks--; c->cur = -1; }
            else end_block(c);
        }
        break;
    case T_A:
        if (!e.skip) { c->link = -1; c->can_merge = false; }
        break;
    case T_INL:
        c->cnt[e.arg]--;
        break;
    case T_TD:
        if (!e.skip) cell_end(c);
        else block_break(c);
        break;
    case T_TR:
        if (!e.skip) { cell_end(c); c->in_row = false; }
        else block_break(c);
        break;
    case T_TABLE:
        c->tdepth--;
        if (!e.skip) {
            cell_end(c);
            c->in_row = false;
            c->err = table_end(c);
            c->ncells = 0;
            c->row = -1;
            c->col = 0;
            c->last_space = true;
        } else {
            block_break(c);
        }
        break;
    default:
        break;
    }
}

// An end tag (or an implied one): closes the nearest open element of the
// same kind it may reach; nothing happens if there is none.
static void end_tag(ctx_t *c, uint8_t tag, uint8_t arg)
{
    int r = rank(tag), k = key(tag, arg);
    int i = c->depth - 1;
    for (; i >= 0; i--) {
        if (key(c->stack[i].tag, c->stack[i].arg) == k) break;
        if (rank(c->stack[i].tag) > r) return;
    }
    if (i < 0) return;
    while (c->depth > i && !c->err) pop_entry(c);
}

static void push(ctx_t *c, uint8_t tag, uint8_t arg, bool skip)
{
    if (c->depth >= MAX_STACK) return;      // too deep: its end tag will match nothing
    c->stack[c->depth++] = (el){ tag, arg, skip };
}

// ---- tags ----

static void start_list(ctx_t *c, const ui__html_token *t, bool ordered)
{
    block_break(c);
    if (!in_cell(c)) c->err = flush_marker(c);
    list_state ls = { .tight = true, .ordered = ordered, .next = 1 };
    const char *st = attr(t, "start");
    if (ordered && st) ls.next = atoi(st);
    c->lists[c->list < MAX_LISTS ? c->list : MAX_LISTS - 1] = ls;
    c->list++;
    push(c, ordered ? T_OL : T_UL, 0, false);
}

static void start_item(ctx_t *c)
{
    end_tag(c, T_LI, 0);
    block_break(c);
    if (c->list == 0) { push(c, T_LI, 0, true); return; }
    list_state *ls = &c->lists[(c->list > MAX_LISTS ? MAX_LISTS : c->list) - 1];
    if (in_cell(c)) {
        char mark[24] = "\xE2\x80\xA2 ";
        if (ls->ordered) snprintf(mark, sizeof mark, "%d. ", ls->next);
        if (ls->ordered) ls->next++;
        push(c, T_LI, 0, true);
        c->err = add_text(c, mark, strlen(mark));
        c->last_space = true;
        return;
    }
    c->pend_marker = ls->ordered ? UI_MD_NUMBER : UI_MD_BULLET;
    c->pend_number = ls->ordered ? ls->next : 0;
    if (ls->ordered) ls->next++;
    push(c, T_LI, 0, false);
}

static void start(ctx_t *c, const ui__html_token *t)
{
    const char *nm = t->name;
    uint8_t tag = T_NONE, arg = 0;
    for (size_t i = 0; i < sizeof tags / sizeof tags[0]; i++)
        if (strcmp(tags[i].name, nm) == 0) { tag = tags[i].tag; arg = tags[i].arg; break; }
    ui_md_doc *d = c->d;
    switch (tag) {
    case T_BLOCK:
        block_break(c);
        break;
    case T_P:
        block_break(c);
        c->explicit_p = true;
        break;
    case T_TITLE:
        if (!c->title_done) c->in_title = true;
        break;
    case T_FORM:
        end_tag(c, T_FORM, 0);
        block_break(c);
        new_form(c, t);
        push(c, T_FORM, 0, false);
        break;
    case T_INPUT:
        do_input(c, t);
        break;
    case T_SELECT:
        begin_mode(c, M_SELECT, UI_MD_F_SELECT, t);
        break;
    case T_TEXTAREA:
        begin_mode(c, M_TEXTAREA, UI_MD_F_TEXTAREA, t);
        break;
    case T_BUTTON: {
        const char *ty = attr(t, "type");
        begin_mode(c, M_BUTTON, ty && ci_eq(ty, "reset") ? UI_MD_F_RESET
                              : ty && ci_eq(ty, "button") ? UI_MD_F_BUTTON : UI_MD_F_SUBMIT, t);
        break;
    }
    case T_OPTION: case T_OPTGROUP:             // outside a select: plain blocks
        block_break(c);
        break;
    case T_BR:
        if (c->pre) { c->err = add_text(c, "\n", 1); break; }
        if (has_runs(c)) c->pend_break = true;
        c->last_space = true;
        break;
    case T_HR:
        block_break(c);
        if (blocked(c) || in_cell(c)) break;
        if (!(c->err = begin_block(c, UI_MD_RULE, 0))) end_block(c);
        break;
    case T_IMG:
        c->err = do_img(c, t);
        break;
    case T_IFRAME: {
        const char *src = attr(t, "src");
        if (src && *src) c->err = add_piece(c, "[frame]", 7, 0, src);
        break;
    }
    case T_UL: case T_OL:
        start_list(c, t, tag == T_OL);
        break;
    case T_LI:
        start_item(c);
        break;
    case T_DL:
        block_break(c);
        push(c, T_DL, 0, false);
        break;
    case T_DT:
    case T_DD:
        end_tag(c, T_DT, 0);
        end_tag(c, T_DD, 0);
        block_break(c);
        if (tag == T_DT) {
            c->cnt[0]++;
        } else {
            c->lists[c->list < MAX_LISTS ? c->list : MAX_LISTS - 1] = (list_state){ .tight = true };
            c->list++;
        }
        push(c, tag, 0, false);
        break;
    case T_BQ:
        block_break(c);
        c->quote++;
        push(c, T_BQ, 0, false);
        break;
    case T_H: {
        end_tag(c, T_H, 0);
        if (in_cell(c)) { block_break(c); c->cnt[0]++; push(c, T_H, arg, false); break; }
        if (blocked(c)) { push(c, T_H, arg, true); break; }
        block_break(c);
        if ((c->err = begin_block(c, UI_MD_HEADING, arg))) break;
        free(c->head_id);
        c->head_id = NULL;
        const char *id = attr(t, "id");
        if (id && *id) {
            c->head_id = ui__md_realloc(NULL, strlen(id) + 1);
            if (!c->head_id) { c->err = ENOMEM; break; }
            strcpy(c->head_id, id);
        }
        push(c, T_H, arg, false);
        break;
    }
    case T_PRE:
        if (in_cell(c)) { block_break(c); c->cnt[2]++; push(c, T_PRE, 1, false); break; }
        if (blocked(c)) { push(c, T_PRE, 0, true); break; }
        block_break(c);
        if ((c->err = begin_block(c, UI_MD_CODEBLOCK, 0))) break;
        c->pre = c->pre_first = true;
        push(c, T_PRE, 0, false);
        break;
    case T_A: {
        end_tag(c, T_A, 0);
        const char *href = attr(t, "href");
        if (!href || c->pre) { push(c, T_A, 0, true); break; }
        int l = new_link(c, href);
        if (c->err) break;
        if (l >= 0) { c->link = l; c->can_merge = false; }
        push(c, T_A, 0, l < 0);
        break;
    }
    case T_INL:
        c->cnt[arg]++;
        push(c, T_INL, arg, false);
        break;
    case T_TABLE: {
        bool real = c->tdepth == 0;
        c->tdepth++;
        if (real && (in_cell(c) || blocked(c))) real = false;
        if (!real) { block_break(c); push(c, T_TABLE, 0, true); break; }
        block_break(c);
        if ((c->err = begin_block(c, UI_MD_TABLE, 0))) break;
        c->tblock = d->nblocks - 1;
        c->row = -1;
        c->col = 0;
        c->ncells = 0;
        c->in_row = false;
        push(c, T_TABLE, 0, false);
        break;
    }
    case T_TR:
        end_tag(c, T_TD, 0);
        end_tag(c, T_TR, 0);
        if (c->tdepth != 1 || in_cell(c)) { block_break(c); push(c, T_TR, 0, true); break; }
        c->in_row = true;
        c->row++;
        c->col = 0;
        push(c, T_TR, 0, false);
        break;
    case T_TD:
        end_tag(c, T_TD, 0);
        if (c->tdepth != 1 || in_cell(c)) { block_break(c); push(c, T_TD, arg, true); break; }
        if ((c->err = cell_begin(c, t, arg == 1))) break;
        push(c, T_TD, arg, false);
        break;
    default:
        break;                              // unknown: its text shows, the tag is ignored
    }
}

static void end(ctx_t *c, const ui__html_token *t)
{
    const char *nm = t->name;
    uint8_t tag = T_NONE, arg = 0;
    for (size_t i = 0; i < sizeof tags / sizeof tags[0]; i++)
        if (strcmp(tags[i].name, nm) == 0) { tag = tags[i].tag; arg = tags[i].arg; break; }
    switch (tag) {
    case T_BLOCK: case T_P: case T_DL: case T_OPTION: case T_OPTGROUP:
        if (tag == T_DL) end_tag(c, T_DL, 0);
        block_break(c);
        break;
    case T_TITLE:
        c->in_title = false;
        if (c->title.len) c->title_done = true;
        break;
    case T_UL: case T_OL: case T_LI: case T_DT: case T_DD: case T_BQ: case T_TABLE:
    case T_TR: case T_TD: case T_PRE: case T_H: case T_A: case T_INL: case T_FORM:
        end_tag(c, tag, arg);
        break;
    default:
        break;
    }
}

static int on_token(void *ctx, const ui__html_token *t)
{
    ctx_t *c = ctx;
    if (c->err) return c->err;
    if (c->mode != M_NONE && field_token(c, t)) return c->err;
    if (c->err) return c->err;
    switch (t->kind) {
    case UI__HTML_START: start(c, t); break;
    case UI__HTML_END: end(c, t); break;
    default:
        if (c->in_title) { if (!c->title_done) c->err = sb_collapse(&c->title, t->text, t->len); }
        else c->err = add_text(c, t->text, t->len);
        break;
    }
    return c->err;
}

// ---- charset ----

static bool ci_prefix(const char *s, const char *end, const char *lit)
{
    size_t n = strlen(lit);
    if ((size_t)(end - s) < n) return false;
    for (size_t i = 0; i < n; i++) {
        char ch = s[i];
        if (ch >= 'A' && ch <= 'Z') ch = (char)(ch + 32);
        if (ch != lit[i]) return false;
    }
    return true;
}

// The charset named by a <meta> in the first 1024 bytes, copied to out.
static bool sniff_charset(const char *html, size_t len, char *out, size_t cap)
{
    const char *end = html + (len < 1024 ? len : 1024);
    for (const char *p = html; p < end; p++) {
        if (*p != '<' || !ci_prefix(p + 1, end, "meta")) continue;
        const char *q = p + 5, *close = q;
        while (close < end && *close != '>') close++;
        for (; q < close; q++) {
            if (!ci_prefix(q, close, "charset")) continue;
            q += 7;
            while (q < close && is_ws((unsigned char)*q)) q++;
            if (q >= close || *q != '=') continue;
            q++;
            while (q < close && (is_ws((unsigned char)*q) || *q == '"' || *q == '\'')) q++;
            size_t k = 0;
            while (q < close && k + 1 < cap && (*q == '-' || *q == '_' || *q == '.' || *q == ':' ||
                   (*q >= '0' && *q <= '9') || (*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z')))
                out[k++] = *q++;
            out[k] = 0;
            if (k) return true;
        }
    }
    return false;
}

// ---- public ----

int ui__html_parse(ui_md_doc *d, const char *html, size_t len, const char *charset, bool *known)
{
    memset(d, 0, sizeof *d);
    if (len > UINT32_MAX / 2 || (html == NULL && len > 0)) return EINVAL;
    char name[32];
    if (charset == NULL && sniff_charset(html, len, name, sizeof name)) charset = name;
    int cs = UI__HTML_UTF8;
    bool kn = true;
    if (charset != NULL) {
        cs = ui__html_charset_by_name(charset);
        if (cs < 0) { cs = UI__HTML_UTF8; kn = false; }
    }
    if (known) *known = kn;

    ctx_t *c = ui__md_realloc(NULL, sizeof *c);
    if (!c) return ENOMEM;
    memset(c, 0, sizeof *c);
    c->d = d;
    c->link = -1;
    c->cur = -1;
    c->cell = -1;
    c->row = -1;
    c->last_space = true;
    c->form = -1;
    ui__html_tok tok;
    ui__html_tok_init(&tok, cs, on_token, c);
    int rc = ui__html_tok_feed(&tok, html, len);
    if (rc == 0) rc = ui__html_tok_end(&tok);
    ui__html_tok_free(&tok);
    if (!c->err && rc == 0) {
        finish_mode(c);
        while (c->depth > 0 && !c->err) pop_entry(c);
        if (!c->err) end_block(c);
    }
    int e = c->err ? c->err : rc != 0 ? ENOMEM : 0;
    if (!e && c->title.len) {
        sb_trim(&c->title);
        d->title = c->title.p;              // owned by d now
        c->title.p = NULL;
    }
    free(c->title.p);
    free(c->txt.p);
    free(c->head_id);
    free(c->cells);
    free(c);
    if (e) ui__md_free(d);
    return e;
}
