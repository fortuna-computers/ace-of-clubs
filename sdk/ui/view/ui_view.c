// The Markdown view widget (task 9.2.18c). The document (view_markdown.c) and the
// layout (view_layout.c) are pure; this file keeps them, the scroll position
// and the focused link, maps keys and the mouse, and draws the fragments.
#include "ui_view.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "view_form.h"
#include "view_internal.h"
#include "view_theme.h"
#include "view_worker.h"
#include "ui_internal.h"
#include "ui_utf8.h"
#include "ui_hid.h"


#define BORDER 2              // the sunken bevel
#define MARGIN 4              // the layout's default margin around the page (view_layout.c)
#define WHEEL_LINES 3
#define HWHEEL_CELLS 8        // cells per Shift+wheel notch over a wide code block (16.49)
#define THUMB_MIN (2 * UI_VIEW_HBAR_H)
#define FIT_CELLS 60
#define FIT_ROWS 20
#define DRAG_PX 4             // a press on a link moves this far before it selects instead
#define CLIP_MAX 65536        // the most ui_clip_set_text takes
#define AUTOSCROLL_MS 50      // while a selection is dragged past the top or bottom edge
#define IMG_BUDGET (192 * 1024)   // card memory for one view's pictures: the sum of w*h/2
#define IMG_MAX_H 480         // UI_IMAGE's max_h
#define FVB_HEADER 9          // "FB", version, width, height, transparent color, format

// A doc image's picture (17.6c). NONE: not asked yet; ASKED: UI_IMAGE sent;
// SHOWN: uploaded to slot (fvb kept for UI_LOST); FAILED: "[alt]" for good.
// CONVERTING (18.16.6): ui_view_set_image_data took the bytes; the worker converts them.
enum { PIC_NONE, PIC_ASKED, PIC_CONVERTING, PIC_SHOWN, PIC_FAILED };
typedef struct {
    uint8_t state;
    int slot;
    void *fvb;
    size_t n;
    int max_w;                // the box asked for (ASKED, CONVERTING)
} md_pic;

typedef struct md md;
struct md {
    ui_view_model doc;
    ui_view_layout lay;
    ui_view_forms forms;
    bool has_text;
    bool bar_shown;
    int scroll;               // px
    int focus_link;           // doc link index with the focus box; -1: none
    int press_link;           // the link a button went down on; -1: none
    int press_button;         // that button (UI_BUTTON_LEFT or UI_BUTTON_MIDDLE)
    int font;                 // the font the layout was made for
    ui_widget *bar;
    bool charset_known;       // the last HTML page's charset could be decoded
    uint32_t anchor, end;     // the selection [min, max) in document offsets; equal: none
    bool dragging;
    bool by_word;             // the drag extends by whole words
    uint32_t word_from, word_to;   // the double-clicked word
    int press_x, press_y;     // where the left button went down
    int last_x, last_y;       // the pointer's last point while dragging
    int scroll_timer;         // autoscroll; -1: none
    bool own_menu;            // the built-in Copy / Select All menu is open
    md_pic *pics;             // per doc image
    int *lead;                // per doc image: the first image of the page with the same src (17.1h1)
    ui_view_isize *isz;         // per doc image: the shown picture's size, else 0x0
    int base;                 // this page's first UI_IMAGE index (pages never share one)
    int next_base;
    size_t img_used;          // card bytes of the shown pictures (IMG_BUDGET)
    bool requesting;          // request_images is running (a callback may answer at once)
    int *hx;                  // per doc block: its code block's sideways scroll, px; then (from nhx) its max
    int nhx;
    int hdrag;                // the block whose bar thumb is dragged; -1: none
    int hgrab;                // px from the thumb's left edge to the pointer
    bool themed;              // th is in force (ui_view_set_theme); else the global ui_color roles
    ui_text_theme th;
    int pad_extra;            // the theme's margin minus MARGIN (0 by default: zero-initialized)
    int spacing;              // extra px under every line (the theme's spacing)
    uint32_t id;              // names the view to the worker (18.16.5a); 0: never asked to load
    uint32_t gen;             // bumped by every new page; an answer for an older one is dropped
    uint32_t dgen;            // bumped when the document is replaced (install_laid): 18.16.5b
    uint32_t lver;            // bumped by every relayout request; only the last one's answer counts
    ui_view_link_check check; // ui_view_set_link_check; NULL: every link is active
    void *check_user;
    bool *link_off;           // per doc link: the check said the program does not follow it; NULL: none
};


static int md_proc(ui_widget *w, int msg, void *arg);
static int edit_cmd(ui_widget *w, md *m, ui_edit_cmd cmd);
static void request_images(ui_widget *w, md *m);
static md *md_of(ui_widget *w, const char *fn);
static void forget_view(md *m);
static int register_view(ui_widget *w, md *m);
static bool relayout_async(ui_widget *w, md *m, bool keep_offset);

size_t ui__view_async_min = 32 * 1024;

// ---- Inactive links (18.11.3a) -----------------------------------------------------

// Asks the program's link check about every link of the shown page (18.11.3a). A failed
// allocation leaves every link active (logged).
static void mark_links(md *m)
{
    free(m->link_off);
    m->link_off = NULL;
    if (m->check == NULL || m->doc.nlinks == 0)
        return;
    m->link_off = calloc((size_t)m->doc.nlinks, sizeof *m->link_off);
    if (m->link_off == NULL) {
        ui__fail("ui_view_set_link_check", ENOMEM, "marking %d links: all drawn as active",
                 m->doc.nlinks);
        return;
    }
    for (int i = 0; i < m->doc.nlinks; i++)
        m->link_off[i] = !m->check(m->doc.links[i], m->check_user);
}

static bool link_inactive(const md *m, int link)
{
    return m->link_off != NULL && link >= 0 && link < m->doc.nlinks && m->link_off[link];
}

// ---- Geometry ------------------------------------------------------------------------

static int view_h(ui_widget *w)
{
    int h = w->h - 2 * BORDER;
    return h > 1 ? h : 1;
}

static int view_w(ui_widget *w, bool bar)
{
    int n = w->w - 2 * BORDER - (bar ? UI_SCROLL_SIZE : 0);
    return n > 1 ? n : 1;
}

static int max_scroll(ui_widget *w, const md *m)
{
    int n = m->lay.height - view_h(w);
    return n > 0 ? n : 0;
}

// ---- The theme's colors (18.7.1b) ----

// The layout's margin around the page, px (the theme's margin, else MARGIN).
static int padv(const md *m)
{
    return MARGIN + m->pad_extra;
}


static int bg_color(const md *m)
{
    return m->themed ? m->th.bg : ui_color(UI_COLOR_FIELD);
}

static int code_bg_color(const md *m)
{
    return m->themed ? m->th.code_bg : ui_color(UI_COLOR_FACE);
}

// Rules, quote bars, table grids and task boxes.
static int edge_color(const md *m)
{
    return m->themed ? m->th.dim : ui_color(UI_COLOR_EDGE);
}

// ---- Wide code blocks (16.49) ----------------------------------------------------------

static int hx_max(const ui_view_wide *wd)
{
    return wd->content_w > wd->w ? wd->content_w - wd->w : 0;
}

static int block_hx(const md *m, const ui_view_wide *wd)
{
    return m->hx != NULL ? m->hx[wd->block] : 0;
}

// After a layout: a block's offset stays within its (new) bar's range; a block without one is 0.
static void clamp_hx(md *m)
{
    if (m->hx == NULL)
        return;
    int *max = m->hx + m->nhx;
    for (int i = 0; i < m->nhx; i++)
        max[i] = 0;
    for (int i = 0; i < m->lay.nwides; i++)
        max[m->lay.wides[i].block] = hx_max(&m->lay.wides[i]);
    for (int i = 0; i < m->nhx; i++)
        if (m->hx[i] > max[i])
            m->hx[i] = max[i];
}

// The wide block whose box holds page row py, or -1. The box spans the page's width.
static int wide_at(const md *m, int py)
{
    for (int i = 0; i < m->lay.nwides; i++) {
        const ui_view_wide *wd = &m->lay.wides[i];
        if (py >= wd->y - UI_VIEW_CODE_PAD && py < wd->bar_y + UI_VIEW_HBAR_H)
            return i;
    }
    return -1;
}

// The thumb: its left edge (page x) and width.
static void thumb_of(const md *m, const ui_view_wide *wd, int *x, int *len)
{
    int t = (int)((long long)wd->w * wd->w / wd->content_w);
    t = t < THUMB_MIN ? THUMB_MIN : t > wd->w ? wd->w : t;
    int max = hx_max(wd), hx = block_hx(m, wd);
    *len = t;
    *x = wd->x + (max > 0 ? (int)((long long)hx * (wd->w - t) / max) : 0);
}

// Sets wide wi's offset to x (clamped) and repaints: the card moves the text's pixels.
static void set_hx(ui_widget *w, md *m, int wi, int x)
{
    const ui_view_wide *wd = &m->lay.wides[wi];
    int max = hx_max(wd);
    x = x < 0 ? 0 : x > max ? max : x;
    int old = m->hx[wd->block];
    if (x == old)
        return;
    m->hx[wd->block] = x;
    int vx = BORDER, vy = BORDER, vw = view_w(w, m->bar_shown), vh = view_h(w);
    ui_rect text = { BORDER + wd->x, BORDER - m->scroll + wd->y, wd->w, wd->h };
    ui__scroll_area(w, text, x - old, 0, code_bg_color(m));
    // The strip (a thumb moved): only what is in the view.
    int bx = BORDER + wd->x, by = BORDER - m->scroll + wd->bar_y;
    int x1 = bx > vx ? bx : vx, y1 = by > vy ? by : vy;
    int x2 = bx + wd->w < vx + vw ? bx + wd->w : vx + vw;
    int y2 = by + UI_VIEW_HBAR_H < vy + vh ? by + UI_VIEW_HBAR_H : vy + vh;
    if (x2 > x1 && y2 > y1)
        ui_widget_invalidate_rect(w, x1, y1, x2 - x1, y2 - y1);
}

// ---- Layout --------------------------------------------------------------------------

// What the page is laid out for now: the widget's size and font, the view's padding.
static bool lay_params(ui_widget *w, const md *m, ui_view_lay_params *p)
{
    int cw, ch;
    if (!ui__font_cell(w->font, &cw, &ch))
        return false;
    *p = (ui_view_lay_params){ view_w(w, false), view_w(w, true), view_h(w), cw, ch, padv(m),
                               m->spacing, w->font };
    return true;
}

static int lay_out(ui_widget *w, const md *m, const ui_view_model *d, const ui_view_isize *isz,
                   ui_view_layout *l, bool *bar)
{
    ui_view_lay_params p;
    if (!lay_params(w, m, &p))
        return EINVAL;
    return ui__view_lay_out(&p, d, isz, l, bar);
}

static void place_bar(ui_widget *w, md *m)
{
    if (m->bar == NULL)
        return;
    ui_widget_move(m->bar, w->w - BORDER - UI_SCROLL_SIZE, BORDER, UI_SCROLL_SIZE, view_h(w));
    ui_widget_show(m->bar, m->bar_shown);
    ui_scroll_set(m->bar, 0, m->lay.height, view_h(w), m->scroll);
    ui__forms_view(&m->forms, BORDER, BORDER, view_w(w, m->bar_shown), view_h(w));
}

// The view scrolled from old to m->scroll: the card moves the pixels, only the strip scrolled
// in is painted (16.28d).
static void scrolled(ui_widget *w, md *m, int old)
{
    ui__scroll_area(w, (ui_rect){ BORDER, BORDER, view_w(w, m->bar_shown), view_h(w) }, 0,
                    m->scroll - old, bg_color(m));
    // After the card's scroll is queued: the moves repaint the fields' old and new places.
    ui__forms_place(&m->forms);
}

static void set_scroll(ui_widget *w, md *m, int y)
{
    int max = max_scroll(w, m);
    y = y < 0 ? 0 : y > max ? max : y;
    if (y == m->scroll)
        return;
    int old = m->scroll;
    m->scroll = y;
    ui_scroll_set_value(m->bar, y);
    scrolled(w, m, old);
    request_images(w, m);
}

// The block at the view's top, to keep it there after a new layout.
static int top_block(const md *m)
{
    int b = -1;
    for (int i = 0; i < m->doc.nblocks && m->lay.block_y != NULL; i++)
        if (m->lay.block_y[i] <= m->scroll)
            b = i;
    return b;
}

// Lay the page out again for the current size and font, keeping the first
// visible block at the top (keep_offset: also how far into it the view was,
// for a picture that arrived: the text doesn't wrap anew).
// Shows the laid-out page l (taken over) for the current document, keeping the first visible
// block at the top (see relayout_at).
static void apply_layout(ui_widget *w, md *m, ui_view_layout l, bool bar, bool keep_offset)
{
    int block = top_block(m);
    int offset = block >= 0 && keep_offset ? m->scroll - m->lay.block_y[block] : 0;
    ui__view_layout_free(&m->lay);
    m->lay = l;
    m->bar_shown = bar;
    clamp_hx(m);
    m->scroll = block >= 0 ? m->lay.block_y[block] + offset : 0;
    if (m->scroll < 0)
        m->scroll = 0;
    if (m->scroll > max_scroll(w, m))
        m->scroll = max_scroll(w, m);
    place_bar(w, m);
    ui_widget_invalidate(w);
}

static void relayout_at(ui_widget *w, md *m, bool keep_offset)
{
    if (m->font != w->font)
        ui__forms_set_font(&m->forms, w->font);
    m->font = w->font;
    if (!m->has_text)
        return;
    m->lver++;                   // an answer of an earlier request is out of date
    if (relayout_async(w, m, keep_offset))
        return;
    ui_view_layout l = { 0 };
    bool bar;
    int err = lay_out(w, m, &m->doc, m->isz, &l, &bar);
    if (err != 0) {
        ui__fail("ui_view", err, "laying the page out: %s", strerror(err));
        return;
    }
    apply_layout(w, m, l, bar, keep_offset);
}

static void relayout(ui_widget *w, md *m)
{
    relayout_at(w, m, false);
}

static void bar_changed(ui_widget *bar, int event, void *arg, void *user)
{
    ui_widget *w = user;
    md *m = ui_widget_data(w);
    (void)event;
    (void)arg;
    int old = m->scroll;
    m->scroll = ui_scroll_value(bar);
    scrolled(w, m, old);
    request_images(w, m);
}

// ---- Painting ------------------------------------------------------------------------

typedef struct {
    ui_widget *w;
    const md *m;
    int ox, oy;               // the page's origin in the widget (scroll applied)
    ui_paint clip;            // paint rectangle within the view, widget coordinates
    bool limited;             // clip_to also stays inside lim (a selected span's cells)
    ui_paint lim;
    bool boxed;               // clip_to also stays inside box (a wide code block's text area)
    ui_paint box;
    int dx;                   // added to the page x of the fragments (a scrolled code block)
    char *buf;
    size_t cap;
} pen;

static void clip_to(pen *p, int x, int y, int w, int h)
{
    int x1 = x < p->clip.x ? p->clip.x : x, y1 = y < p->clip.y ? p->clip.y : y;
    int x2 = x + w > p->clip.x + p->clip.w ? p->clip.x + p->clip.w : x + w;
    int y2 = y + h > p->clip.y + p->clip.h ? p->clip.y + p->clip.h : y + h;
    if (p->boxed) {
        if (p->box.x > x1) x1 = p->box.x;
        if (p->box.y > y1) y1 = p->box.y;
        if (p->box.x + p->box.w < x2) x2 = p->box.x + p->box.w;
        if (p->box.y + p->box.h < y2) y2 = p->box.y + p->box.h;
    }
    if (p->limited) {
        if (p->lim.x > x1) x1 = p->lim.x;
        if (p->lim.y > y1) y1 = p->lim.y;
        if (p->lim.x + p->lim.w < x2) x2 = p->lim.x + p->lim.w;
        if (p->lim.y + p->lim.h < y2) y2 = p->lim.y + p->lim.h;
    }
    ui_draw_clip(p->w, x1, y1, x2 > x1 ? x2 - x1 : 0, y2 > y1 ? y2 - y1 : 0);
}

static void paint_decos(pen *p)
{
    const ui_view_layout *l = &p->m->lay;
    ui_widget *w = p->w;
    int edge = edge_color(p->m);
    for (int i = 0; i < l->ndecos; i++) {
        const ui_view_deco *d = &l->decos[i];
        int x = p->ox + d->x, y = p->oy + d->y;
        if (y + d->h <= p->clip.y || y >= p->clip.y + p->clip.h)
            continue;
        switch (d->kind) {
        case UI_VIEW_D_BOX:
            ui_draw_rect(w, x, y, d->w, d->h, code_bg_color(p->m), true);
            break;
        case UI_VIEW_D_CHECK:
        case UI_VIEW_D_CHECKED:
            ui_draw_rect(w, x, y, d->w, d->h, edge, false);
            if (d->kind == UI_VIEW_D_CHECKED && d->w > 4 && d->h > 4) {
                ui_draw_line(w, x + 2, y + 2, x + d->w - 3, y + d->h - 3, edge);
                ui_draw_line(w, x + 2, y + d->h - 3, x + d->w - 3, y + 2, edge);
            }
            break;
        default:   // rule, quote bar, table grid
            ui_draw_rect(w, x, y, d->w, d->h, edge, true);
        }
    }
}

// The pictures, clipped at the text area's right edge (a view narrowed since keeps them whole).
static void paint_pics(pen *p)
{
    const ui_view_layout *l = &p->m->lay;
    int right = p->ox + l->width - padv(p->m);
    for (int i = 0; i < l->npics; i++) {
        const ui_view_pic *pc = &l->pics[i];
        int x = p->ox + pc->x, y = p->oy + pc->y;
        if (y + pc->h <= p->clip.y || y >= p->clip.y + p->clip.h || x >= right)
            continue;
        clip_to(p, x, y, x + pc->w > right ? right - x : pc->w, pc->h);
        ui_draw_image(p->w, x, y, p->m->pics[p->m->lead[pc->img]].slot);
    }
    clip_to(p, p->clip.x, p->clip.y, p->clip.w, p->clip.h);
}

// The fragment's text as a NUL-ended string in p->buf.
static const char *frag_text(pen *p, const ui_view_frag *f)
{
    const char *src = f->gen ? p->m->lay.gen : p->m->doc.text;
    if (p->cap < f->len + 1) {
        char *n = realloc(p->buf, f->len + 1);
        if (n == NULL)
            return NULL;
        p->buf = n;
        p->cap = f->len + 1;
    }
    memcpy(p->buf, src + f->off, f->len);
    p->buf[f->len] = '\0';
    return p->buf;
}

// The glyphs of s at (x, y) in color fg: bold by overstrike, italic by two clipped draws.
static void draw_glyphs(pen *p, const ui_view_frag *f, const char *s, int x, int y, int tw, int fg)
{
    ui_widget *w = p->w;
    int ch = p->m->lay.ch;
    bool bold = f->style & UI_VIEW_BOLD, italic = f->style & UI_VIEW_ITALIC;
    if (p->m->themed) {   // a theme may draw bold and italic as colors, plain
        bold = ui__view_style_real_bold(&p->m->th, f->style);
        italic = ui__view_style_real_italic(&p->m->th, f->style);
    }
    if (italic) {
        // Slanted: the top half one pixel to the right.
        for (int b = 0; b <= bold; b++) {
            clip_to(p, x, y, tw + 2, ch / 2);
            ui_draw_text(w, x + 1 + b, y, s, fg, -1);
            clip_to(p, x, y + ch / 2, tw + 2, ch - ch / 2);
            ui_draw_text(w, x + b, y, s, fg, -1);
        }
        clip_to(p, p->clip.x, p->clip.y, p->clip.w, p->clip.h);
    } else {
        clip_to(p, p->clip.x, p->clip.y, p->clip.w, p->clip.h);
        ui_draw_text(w, x, y, s, fg, -1);
        if (bold)
            ui_draw_text(w, x + 1, y, s, fg, -1);
    }
}

static void draw_lines(pen *p, const ui_view_frag *f, int x, int y, int tw, int fg)
{
    int ch = p->m->lay.ch;
    if (f->style & UI_VIEW_STRIKE)
        ui_draw_line(p->w, x, y + ch / 2, x + tw - 1, y + ch / 2, fg);
    if (f->style & UI_VIEW_LINK)
        ui_draw_line(p->w, x, y + ch - 1, x + tw - 1, y + ch - 1, fg);
}

// Code spans and blocks: the card's palette red, as the code editor's UI_CODE_CODE
// (code_syntax.c). The palette has no theme role for it.
#define CODE_COLOR 8

static void paint_frag_at(pen *p, int idx)
{
    const ui_view_frag *f = &p->m->lay.frags[idx];
    ui_widget *w = p->w;
    const char *s = frag_text(p, f);
    if (s == NULL)
        return;
    int ch = p->m->lay.ch, cw = p->m->lay.cw;
    int x = p->ox + p->dx + f->x, y = p->oy + f->y, tw = ui_text_width(w, s);
    int fg;
    if (p->m->themed) {
        fg = ui__view_style_color(&p->m->th, f->style);
    } else {
        fg = ui_color(f->style & UI_VIEW_LINK ? UI_COLOR_HIGHLIGHT
                      : f->style & UI_VIEW_DIM ? UI_COLOR_TEXT_DISABLED : UI_COLOR_FIELD_TEXT);
        if (!(f->style & (UI_VIEW_LINK | UI_VIEW_DIM)) && (f->style & UI_VIEW_CODE))
            fg = CODE_COLOR;
    }
    if ((f->style & UI_VIEW_LINK) && link_inactive(p->m, f->link))
        fg = p->m->themed ? p->m->th.link_off : ui_color(UI_COLOR_TEXT_DISABLED);
    if (p->boxed && (x + tw <= p->box.x || x >= p->box.x + p->box.w))
        return;
    p->limited = false;
    draw_glyphs(p, f, s, x, y, tw, fg);
    draw_lines(p, f, x, y, tw, fg);
    uint32_t from, to;
    if (p->m->anchor == p->m->end)
        return;
    uint32_t a = p->m->anchor < p->m->end ? p->m->anchor : p->m->end;
    uint32_t b = p->m->anchor < p->m->end ? p->m->end : p->m->anchor;
    if (!ui__view_frag_sel(&p->m->lay, idx, a, b, &from, &to))
        return;
    // The selected cells: their background, then the glyphs again on it. The
    // lines (underline, strike) go over it in the selection's text color.
    const char *t = f->gen ? p->m->lay.gen : p->m->doc.text;
    int c0 = (int)ui__utf8_count_n(t + f->off, from), c1 = c0 + (int)ui__utf8_count_n(t + f->off + from, to - from);
    int sx = x + c0 * cw, sw = (c1 - c0) * cw;
    int hl = p->m->themed ? p->m->th.sel_bg : ui_color(UI_COLOR_HIGHLIGHT);
    int ht = p->m->themed ? p->m->th.sel_fg : ui_color(UI_COLOR_HIGHLIGHT_TEXT);
    p->limited = true;
    p->lim = (ui_paint){ sx, y, sw, ch };
    clip_to(p, sx, y, sw, ch);
    ui_draw_rect(w, sx, y, sw, ch, hl, true);
    draw_glyphs(p, f, s, x, y, tw, ht);
    draw_lines(p, f, x, y, tw, ht);
    p->limited = false;
    clip_to(p, p->clip.x, p->clip.y, p->clip.w, p->clip.h);
}

// A fragment of a wide code block is drawn scrolled and clipped to the block's text area.
static void paint_frag(pen *p, int idx)
{
    const ui_view_frag *f = &p->m->lay.frags[idx];
    if (f->wide >= 0) {
        const ui_view_wide *wd = &p->m->lay.wides[f->wide];
        p->boxed = true;
        p->box = (ui_paint){ p->ox + wd->x, p->oy + wd->y, wd->w, wd->h };
        p->dx = -block_hx(p->m, wd);
    }
    paint_frag_at(p, idx);
    if (p->boxed) {
        p->boxed = false;
        p->dx = 0;
        clip_to(p, p->clip.x, p->clip.y, p->clip.w, p->clip.h);
    }
}

// The bar of each wide block: the track and a raised thumb, as ui_scroll without arrows.
static void paint_hbars(pen *p)
{
    const ui_view_layout *l = &p->m->lay;
    for (int i = 0; i < l->nwides; i++) {
        const ui_view_wide *wd = &l->wides[i];
        int y = p->oy + wd->bar_y, x = p->ox + wd->x;
        if (y + UI_VIEW_HBAR_H <= p->clip.y || y >= p->clip.y + p->clip.h)
            continue;
        clip_to(p, x, y, wd->w, UI_VIEW_HBAR_H);
        int tx, tl;
        thumb_of(p->m, wd, &tx, &tl);
        tx += p->ox;   // page x to widget x
        ui_draw_rect(p->w, x, y, wd->w, UI_VIEW_HBAR_H, ui_color(UI_COLOR_BEVEL_LIGHT), true);
        ui_draw_rect(p->w, tx, y, tl, UI_VIEW_HBAR_H, ui_color(UI_COLOR_FACE), true);
        ui_draw_bevel(p->w, tx, y, tl, UI_VIEW_HBAR_H, false);
    }
    clip_to(p, p->clip.x, p->clip.y, p->clip.w, p->clip.h);
}

static void paint(ui_widget *w, md *m, const ui_paint *pr)
{
    if (m->font != w->font)
        relayout(w, m);
    ui_draw_rect(w, 0, 0, w->w, w->h, bg_color(m), true);
    ui_draw_bevel(w, 0, 0, w->w, w->h, true);
    pen p = { .w = w, .m = m, .ox = BORDER, .oy = BORDER - m->scroll };
    // The paint rectangle inside the bevel and left of the bar.
    int vx = BORDER, vy = BORDER, vw = view_w(w, m->bar_shown), vh = view_h(w);
    int x1 = pr->x > vx ? pr->x : vx, y1 = pr->y > vy ? pr->y : vy;
    int x2 = pr->x + pr->w < vx + vw ? pr->x + pr->w : vx + vw;
    int y2 = pr->y + pr->h < vy + vh ? pr->y + pr->h : vy + vh;
    if (x2 <= x1 || y2 <= y1 || !m->has_text)
        return;
    p.clip = (ui_paint){ x1, y1, x2 - x1, y2 - y1 };
    clip_to(&p, x1, y1, x2 - x1, y2 - y1);
    paint_decos(&p);
    paint_pics(&p);
    const ui_view_layout *l = &m->lay;
    int top = y1 - p.oy, bottom = y2 - p.oy;   // page coordinates
    for (int i = ui__view_first_frag_at(l, top); i < l->nfrags && l->frags[i].y < bottom; i++)
        paint_frag(&p, i);
    paint_hbars(&p);
    if (m->focus_link >= 0 && ui_widget_has_focus(w) && ui_widget_enabled(w))
        for (int i = 0; i < l->nhits; i++)
            if (l->hits[i].link == m->focus_link)
                ui_draw_focus(w, p.ox + l->hits[i].x, p.oy + l->hits[i].y, l->hits[i].w,
                              l->hits[i].h);
    free(p.buf);
}

// ---- Links and keys ------------------------------------------------------------------

static void emit_link(ui_widget *w, md *m, int link, unsigned mods, int button)
{
    if (link < 0 || link >= m->doc.nlinks)
        return;
    ui_view_link l = { m->doc.links[link], mods, button };
    ui_emit(w, UI_LINK, &l);
}

// Scroll just enough to show the box [y, y + h) of the page.
static void show_span(ui_widget *w, md *m, int y, int h)
{
    if (y < m->scroll)
        set_scroll(w, m, y);
    else if (y + h > m->scroll + view_h(w))
        set_scroll(w, m, y + h - view_h(w));
}

// Scroll just enough to show the link's first piece.
static void show_link(ui_widget *w, md *m, int link)
{
    for (int i = 0; i < m->lay.nhits; i++) {
        const ui_view_hit *h = &m->lay.hits[i];
        if (h->link == link) {
            show_span(w, m, h->y, h->h);
            return;
        }
    }
}

static void show_field(ui_widget *w, md *m, int field)
{
    for (int i = 0; i < m->lay.nfboxes; i++) {
        const ui_view_fbox *b = &m->lay.fboxes[i];
        if (b->field == field) {
            show_span(w, m, b->y, b->h);
            return;
        }
    }
}

// The Tab stop (index in lay.tabs) that has the focus: a focused field, else the
// focused link; -1: none (before the first).
static int tab_pos(const md *m)
{
    int fld = ui__forms_focused(&m->forms);
    for (int i = 0; i < m->lay.ntabs; i++) {
        const ui_view_tab *t = &m->lay.tabs[i];
        if (fld >= 0 ? t->field && t->idx == fld : !t->field && t->idx == m->focus_link)
            return i;
    }
    return -1;
}

// Moves the focus to Tab stop i: a link (the widget's own focus box) or a field's
// widget. false: it can't (a disabled field, one with no widget).
static bool focus_tab(ui_widget *w, md *m, int i)
{
    const ui_view_tab *t = &m->lay.tabs[i];
    if (!t->field) {
        if (!ui_widget_has_focus(w))
            ui_widget_focus(w);
        m->focus_link = t->idx;
        show_link(w, m, t->idx);
        ui_widget_invalidate(w);
        return true;
    }
    if (m->doc.fields[t->idx].disabled)
        return false;
    show_field(w, m, t->idx);
    if (!ui__forms_focus(&m->forms, t->idx))
        return false;
    m->focus_link = -1;
    ui_widget_invalidate(w);
    return true;
}

// Tab (dir 1) or Shift+Tab (-1) over links and fields in document order. false:
// past the last one (or before the first): the focus leaves the widget.
static bool step_tab(ui_widget *w, md *m, int dir)
{
    int pos = tab_pos(m);
    if (pos < 0 && dir < 0)
        return false;
    for (int i = pos + dir; i >= 0 && i < m->lay.ntabs; i += dir)
        if (focus_tab(w, m, i))
            return true;
    return false;
}

static bool key_down(ui_widget *w, md *m, const ui_key *k)
{
    int line = m->lay.ch > 0 ? m->lay.ch : 1;
    int page = view_h(w) - line > line ? view_h(w) - line : line;
    unsigned others = k->mods & ~(unsigned)UI_MOD_SHIFT;
    if (ui_widget_has_focus(w) && !(k->mods & ~(unsigned)(UI_MOD_SHIFT | UI_MOD_CTRL))) {
        if (ui__clip_key(k) == UI_EDIT_COPY) {
            edit_cmd(w, m, UI_EDIT_COPY);
            return true;
        }
        if (k->hid == HID_A && k->mods == UI_MOD_CTRL) {
            edit_cmd(w, m, UI_EDIT_SELECT_ALL);
            return true;
        }
    }
    if (k->hid == HID_TAB && others == 0)
        return step_tab(w, m, (k->mods & UI_MOD_SHIFT) ? -1 : 1);
    if (!ui_widget_has_focus(w))      // a key a field passed on: only Tab is ours
        return false;
    if (k->mods != 0 && !((k->hid == HID_ENTER || k->hid == HID_KP_ENTER)
                          && !(k->mods & ~(unsigned)(UI_MOD_SHIFT | UI_MOD_CTRL))))
        return false;
    switch (k->hid) {
    case HID_ENTER:
    case HID_KP_ENTER:
        if (m->focus_link < 0)
            return false;
        emit_link(w, m, m->focus_link, k->mods, UI_BUTTON_LEFT);
        return true;
    case HID_UP:
        set_scroll(w, m, m->scroll - line);
        return true;
    case HID_DOWN:
        set_scroll(w, m, m->scroll + line);
        return true;
    case HID_PAGEUP:
        set_scroll(w, m, m->scroll - page);
        return true;
    case HID_PAGEDOWN:
    case HID_SPACE:
        set_scroll(w, m, m->scroll + page);
        return true;
    case HID_HOME:
        set_scroll(w, m, 0);
        return true;
    case HID_END:
        set_scroll(w, m, max_scroll(w, m));
        return true;
    }
    return false;
}

static int link_at(ui_widget *w, const md *m, const ui_mouse *mouse)
{
    (void)w;
    if (!m->has_text)
        return -1;
    return ui__view_hit_at(&m->lay, mouse->x - BORDER, mouse->y - BORDER + m->scroll);
}

// ---- Selection -----------------------------------------------------------------------

static bool has_sel(const md *m)
{
    return m->has_text && m->anchor != m->end;
}

static void sel_range(const md *m, uint32_t *a, uint32_t *b)
{
    *a = m->anchor < m->end ? m->anchor : m->end;
    *b = m->anchor < m->end ? m->end : m->anchor;
}

static void autoscroll_stop(md *m)
{
    if (m->scroll_timer >= 0)
        ui_timer_cancel(m->scroll_timer);
    m->scroll_timer = -1;
}

// Repaints the visible lines that hold some of [a, b): one rectangle from the
// first to the last such line, the full width of the view.
static void invalidate_span(ui_widget *w, const md *m, uint32_t a, uint32_t b)
{
    if (a >= b)
        return;
    const ui_view_layout *l = &m->lay;
    int top = -1, bottom = 0, limit = m->scroll + view_h(w);
    for (int i = ui__view_first_frag_at(l, m->scroll); i < l->nfrags && l->frags[i].y < limit; i++) {
        uint32_t from, to;
        if (!ui__view_frag_sel(l, i, a, b, &from, &to))
            continue;
        if (top < 0)
            top = l->frags[i].y;
        bottom = l->frags[i].y + l->ch;
    }
    if (top >= 0)
        ui_widget_invalidate_rect(w, BORDER, BORDER + top - m->scroll, view_w(w, m->bar_shown),
                                  bottom - top);
}

// Sets the selection and repaints only what changed (16.41): a drag that moves
// the end by a few characters must not repaint the whole page.
static void set_sel(ui_widget *w, md *m, uint32_t anchor, uint32_t end)
{
    uint32_t lo0, hi0, lo1, hi1;
    sel_range(m, &lo0, &hi0);
    m->anchor = anchor;
    m->end = end;
    sel_range(m, &lo1, &hi1);
    if (lo0 == hi0 || lo1 == hi1) {   // nothing before or after: the other one changed
        invalidate_span(w, m, lo0, hi0);
        invalidate_span(w, m, lo1, hi1);
        return;
    }
    // Both ends moved apart at most: what changed lies between the two starts
    // and between the two ends (a superset when the ranges are disjoint).
    invalidate_span(w, m, lo0 < lo1 ? lo0 : lo1, lo0 < lo1 ? lo1 : lo0);
    invalidate_span(w, m, hi0 < hi1 ? hi0 : hi1, hi0 < hi1 ? hi1 : hi0);
}

static void sel_clear(ui_widget *w, md *m)
{
    set_sel(w, m, 0, 0);
    m->dragging = m->by_word = false;
    autoscroll_stop(m);
}

// The offset under the widget point (x, y). While a drag is past an edge the
// view can still scroll toward, the point is held at the edge, so the end
// doesn't run ahead of the autoscroll.
static uint32_t pos_of(ui_widget *w, md *m, int x, int y, bool drag)
{
    if (drag) {
        if (y < BORDER && m->scroll > 0)
            y = BORDER;
        else if (y >= BORDER + view_h(w) && m->scroll < max_scroll(w, m))
            y = BORDER + view_h(w) - 1;
    }
    int py = y - BORDER + m->scroll, px = x - BORDER;
    int wi = wide_at(m, py);
    if (wi >= 0)
        px += block_hx(m, &m->lay.wides[wi]);
    return ui__view_pos_at(&m->lay, &m->doc, px, py);
}

// Moves the selection's end to pos; a drag by words keeps the first word whole.
static void sel_end(ui_widget *w, md *m, uint32_t pos)
{
    uint32_t anchor = m->anchor, end = pos;
    if (m->by_word) {
        uint32_t nf, nt;
        ui__view_word_at(&m->doc, pos, &nf, &nt);
        if (nf < m->word_from) {
            anchor = m->word_to;
            end = nf;
        } else {
            anchor = m->word_from;
            end = nt > m->word_to ? nt : m->word_to;
        }
    }
    set_sel(w, m, anchor, end);
}

static void autoscroll_tick(int id, void *user)
{
    (void)id;
    ui_widget *w = user;
    md *m = ui_widget_data(w);
    int dir = m->last_y < BORDER ? -1 : m->last_y >= BORDER + view_h(w) ? 1 : 0;
    if (!m->dragging || dir == 0) {
        autoscroll_stop(m);
        return;
    }
    set_scroll(w, m, m->scroll + dir * (m->lay.ch > 0 ? m->lay.ch : 1));
    sel_end(w, m, pos_of(w, m, m->last_x, m->last_y, true));
}

static int copy_selection(md *m)
{
    uint32_t a, b;
    sel_range(m, &a, &b);
    size_t len;
    char *text = ui__view_sel_text(&m->doc, a, b, &len);
    if (text == NULL)
        return ui__fail("ui_view", errno, "copying the selection: %s", strerror(errno));
    if (len > CLIP_MAX) {      // the clipboard's limit (ui_clip_set_text): refuse, never truncate
        free(text);
        return ui__fail("ui_view", EFBIG, "the selection is %zu bytes, over the clipboard's %d", len, CLIP_MAX);
    }
    int r = ui_clip_set_text(text, len);
    free(text);
    return r < 0 ? -1 : 1;
}

// UI_MSG_EDIT: Copy and Select All; Cut and Paste give 0 (the text is read-only).
static int edit_cmd(ui_widget *w, md *m, ui_edit_cmd cmd)
{
    switch (cmd) {
    case UI_EDIT_COPY:
        return has_sel(m) ? copy_selection(m) : 0;
    case UI_EDIT_SELECT_ALL:
        if (!m->has_text)
            return 0;
        m->by_word = false;
        set_sel(w, m, 0, (uint32_t)m->doc.text_len);
        return 1;
    default:
        return 0;
    }
}

static int can_edit(const md *m, ui_edit_cmd cmd)
{
    return cmd == UI_EDIT_COPY ? has_sel(m) : cmd == UI_EDIT_SELECT_ALL && m->has_text;
}

static int context(ui_widget *w, md *m, const ui_context *c)
{
    if (ui_emit(w, UI_CONTEXT, (void *)c) == 1)
        return 1;
    if (!ui_widget_has_focus(w))
        ui_widget_focus(w);
    if (ui__clip_menu(w, c, false, has_sel(m), false) == 0)
        m->own_menu = true;
    return 1;
}

// A press on a wide block's bar: the thumb starts a drag, the track pages toward the click.
// True when the press was on a bar (the selection is left alone).
static bool hbar_down(ui_widget *w, md *m, const ui_mouse *mouse)
{
    int px = mouse->x - BORDER, py = mouse->y - BORDER + m->scroll;
    int wi = wide_at(m, py);
    if (wi < 0)
        return false;
    const ui_view_wide *wd = &m->lay.wides[wi];
    if (py < wd->bar_y || px < wd->x || px >= wd->x + wd->w)
        return false;
    int tx, tl;
    thumb_of(m, wd, &tx, &tl);
    if (px >= tx && px < tx + tl) {
        m->hdrag = wd->block;
        m->hgrab = px - tx;
    } else {
        int page = wd->w - m->lay.cw;
        set_hx(w, m, wi, block_hx(m, wd) + (px < tx ? -page : page));
    }
    return true;
}

static void hbar_drag(ui_widget *w, md *m, const ui_mouse *mouse)
{
    for (int i = 0; i < m->lay.nwides; i++) {
        const ui_view_wide *wd = &m->lay.wides[i];
        if (wd->block != m->hdrag)
            continue;
        int tx, tl;
        thumb_of(m, wd, &tx, &tl);
        int room = wd->w - tl;
        int pos = mouse->x - BORDER - m->hgrab - wd->x;
        pos = pos < 0 ? 0 : pos > room ? room : pos;
        set_hx(w, m, i, room > 0 ? (int)((long long)pos * hx_max(wd) / room) : 0);
        return;
    }
}

static void mouse_down(ui_widget *w, md *m, const ui_mouse *mouse)
{
    m->press_link = -1;
    m->press_button = mouse->button;
    if (!m->has_text)
        return;
    if (mouse->button == UI_BUTTON_MIDDLE) {    // follows a link, selects nothing
        m->press_link = link_at(w, m, mouse);
        return;
    }
    if (hbar_down(w, m, mouse))
        return;
    uint32_t pos = pos_of(w, m, mouse->x, mouse->y, false);
    m->dragging = true;
    m->by_word = false;
    m->press_x = m->last_x = mouse->x;
    m->press_y = m->last_y = mouse->y;
    if (mouse->mods & UI_MOD_SHIFT) {
        sel_end(w, m, pos);
        return;
    }
    if (mouse->double_click) {
        ui__view_word_at(&m->doc, pos, &m->word_from, &m->word_to);
        m->by_word = true;
        set_sel(w, m, m->word_from, m->word_to);
    } else {
        m->press_link = link_at(w, m, mouse);
        set_sel(w, m, pos, pos);
    }
}

static void mouse_move(ui_widget *w, md *m, const ui_mouse *mouse)
{
    if (m->hdrag >= 0) {
        if (mouse->buttons & (1u << UI_BUTTON_LEFT))
            hbar_drag(w, m, mouse);
        else
            m->hdrag = -1;
        return;
    }
    if (!m->dragging || !(mouse->buttons & (1u << UI_BUTTON_LEFT)))
        return;
    if (m->press_link >= 0) {    // the link may still be clicked
        if (abs(mouse->x - m->press_x) < DRAG_PX && abs(mouse->y - m->press_y) < DRAG_PX)
            return;
        m->press_link = -1;
    }
    m->last_x = mouse->x;
    m->last_y = mouse->y;
    sel_end(w, m, pos_of(w, m, mouse->x, mouse->y, true));
    bool past = mouse->y < BORDER || mouse->y >= BORDER + view_h(w);
    if (!past)
        autoscroll_stop(m);
    else if (m->scroll_timer < 0)
        m->scroll_timer = ui_timer(AUTOSCROLL_MS, true, autoscroll_tick, w);
}

// ---- Images (17.6c) ------------------------------------------------------------------

static void free_pics(md *m)
{
    for (int i = 0; i < m->doc.nimgs && m->pics != NULL; i++)
        if (m->lead[i] == i && m->pics[i].state == PIC_SHOWN) {
            uib_image_free(m->pics[i].slot);
            free(m->pics[i].fvb);
        }
    free(m->pics);
    free(m->isz);
    free(m->lead);
    m->lead = NULL;
    m->pics = NULL;
    m->isz = NULL;
    m->img_used = 0;
}

static size_t pic_cost(int w, int h)
{
    return ((size_t)w * (size_t)h + 1) / 2;
}

// Asks for each image not asked yet that lies within one view height of the
// visible part. The program may answer (or change the page) in the callback.
static void request_images(ui_widget *w, md *m)
{
    if (m->requesting || !m->has_text)
        return;
    m->requesting = true;
    for (bool again = true; again;) {
        int base = m->base, vh = view_h(w);
        for (int i = 0; i < m->doc.nimgs && m->base == base; i++) {
            int y = m->lay.img_y[i], L = m->lead[i];
            if (m->pics[L].state != PIC_NONE || y < 0 || y + m->lay.ch <= m->scroll - vh
                || y >= m->scroll + 2 * vh)
                continue;
            m->pics[L].state = PIC_ASKED;
            const ui_view_img *g = &m->doc.imgs[L];
            ui_view_image_req r = { base + L, g->src, g->alt != NULL ? g->alt : "",
                                  m->lay.width - 2 * padv(m), IMG_MAX_H };
            m->pics[L].max_w = r.max_w;
            ui_emit(w, UI_IMAGE, &r);
        }
        again = m->base != base;      // a new page set in the callback: ask for its images
    }
    m->requesting = false;
}

// The doc image of a UI_IMAGE index: 1 and *i, 0 for an earlier page's, or -1 (logged).
static int pic_of(md *m, const char *fn, int index, int *i)
{
    if (index >= 0 && index < m->base)
        return 0;
    if (index < m->base || index - m->base >= m->doc.nimgs)
        return ui__fail(fn, EINVAL, "image index %d: not one of this page's", index);
    *i = index - m->base;
    if (m->lead[*i] != *i)
        return ui__fail(fn, EINVAL, "image %d (%s): not the page's first with this src", index,
                        m->doc.imgs[*i].src);
    if (m->pics[*i].state == PIC_SHOWN || m->pics[*i].state == PIC_FAILED)
        return ui__fail(fn, EINVAL, "image %d (%s): already answered", index, m->doc.imgs[*i].src);
    return 1;
}

// Copies a lead's size and state to the page's other images with its src.
static void pic_share(md *m, int i)
{
    for (int k = i + 1; k < m->doc.nimgs; k++)
        if (m->lead[k] == i) {
            m->pics[k] = (md_pic){ m->pics[i].state, -1, NULL, 0, 0 };
            m->isz[k] = m->isz[i];
        }
}

static void pic_failed(md *m, int i)
{
    md_pic *p = &m->pics[i];
    if (p->state == PIC_SHOWN) {
        free(p->fvb);
        m->img_used -= pic_cost(m->isz[i].w, m->isz[i].h);
    }
    *p = (md_pic){ PIC_FAILED, -1, NULL, 0, 0 };
    m->isz[i] = (ui_view_isize){ 0, 0 };
    pic_share(m, i);
}

int ui_view_set_image(ui_widget *w, int index, const void *fvb, size_t n)
{
    static const char fn[] = "ui_view_set_image";
    md *m = md_of(w, fn);
    if (m == NULL)
        return -1;
    int i, r = pic_of(m, fn, index, &i);
    if (r <= 0)
        return r;
    const uint8_t *b = fvb;
    const char *src = m->doc.imgs[i].src;
    if (b == NULL || n < FVB_HEADER || b[0] != 'F' || b[1] != 'B')
        return ui__fail(fn, EINVAL, "image %d (%s): not an FVB file", index, src);
    int iw = b[3] | b[4] << 8, ih = b[5] | b[6] << 8;
    if (iw == 0 || ih == 0)
        return ui__fail(fn, EINVAL, "image %d (%s): an FVB of %dx%d", index, src, iw, ih);
    if (m->img_used + pic_cost(iw, ih) > IMG_BUDGET) {
        pic_failed(m, i);
        return ui__fail(fn, ENOSPC, "image %d (%s): %dx%d is over the view's %d KB of pictures",
                        index, src, iw, ih, IMG_BUDGET / 1024);
    }
    void *copy = malloc(n);
    if (copy == NULL)
        return ui__fail(fn, ENOMEM, "image %d (%s): no memory for %zu bytes", index, src, n);
    memcpy(copy, fvb, n);
    int slot = uib_image_alloc();
    if (slot < 0) {
        int e = errno;
        free(copy);
        pic_failed(m, i);
        return ui__fail(fn, ENOSPC, "image %d (%s): no card image slot: %s", index, src, strerror(e));
    }
    if (uib_upload(slot, copy, n) < 0) {
        int e = errno;
        uib_image_free(slot);
        free(copy);
        pic_failed(m, i);
        return ui__fail(fn, ENOSPC, "image %d (%s): the card took no %dx%d: %s", index, src, iw, ih,
                        strerror(e));
    }
    m->pics[i] = (md_pic){ PIC_SHOWN, slot, copy, n, 0 };
    m->isz[i] = (ui_view_isize){ iw, ih };
    m->img_used += pic_cost(iw, ih);
    pic_share(m, i);
    relayout_at(w, m, true);
    request_images(w, m);       // what moved into reach
    return 0;
}

int ui_view_image_failed(ui_widget *w, int index)
{
    static const char fn[] = "ui_view_image_failed";
    md *m = md_of(w, fn);
    if (m == NULL)
        return -1;
    int i, r = pic_of(m, fn, index, &i);
    if (r <= 0)
        return r;
    pic_failed(m, i);
    return 0;
}

// The card forgot its images: upload the kept files again into the same slots.
static void lost(ui_widget *w, md *m)
{
    bool changed = false;
    for (int i = 0; i < m->doc.nimgs && m->pics != NULL; i++) {
        md_pic *p = &m->pics[i];
        if (m->lead[i] != i || p->state != PIC_SHOWN || uib_upload(p->slot, p->fvb, p->n) == 0)
            continue;
        ui__fail("ui_view", ENOSPC, "uploading image %s again: %s", m->doc.imgs[i].src, strerror(errno));
        uib_image_free(p->slot);
        pic_failed(m, i);
        changed = true;
    }
    if (changed)
        relayout_at(w, m, true);
}

// ---- The proc ------------------------------------------------------------------------

static int md_proc(ui_widget *w, int msg, void *arg)
{
    md *m = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_DESTROY:
        if (m->id != 0)
            ui__view_worker_cancel_relayouts(m->id);   // before the document goes
        forget_view(m);
        autoscroll_stop(m);
        ui__forms_free(&m->forms);   // the widgets die with this one
        free_pics(m);
        free(m->hx);
        free(m->link_off);
        ui__view_layout_free(&m->lay);
        ui__view_free(&m->doc);
        return 1;
    case UI_MSG_FIT: {
        ui_size *s = arg;
        int cw, ch;
        if (!ui__font_cell(w->font, &cw, &ch)) {
            cw = 7;
            ch = 14;
        }
        s->w = FIT_CELLS * cw + 2 * (BORDER + padv(m)) + UI_SCROLL_SIZE;
        s->h = FIT_ROWS * ch + 2 * (BORDER + padv(m));
        if (m->font != w->font && m->bar != NULL)
            relayout(w, m);
        return 1;
    }
    case UI_MSG_PAINT:
        paint(w, m, arg);
        return 1;
    case UI_MSG_RESIZE:
        relayout(w, m);
        request_images(w, m);
        return 1;
    case UI_MSG_LOST:
        lost(w, m);
        return 1;
    case UI_MSG_THEME:
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_FOCUS_OUT:
    case UI_MSG_ENABLE:
        m->press_link = -1;
        m->dragging = false;
        m->hdrag = -1;
        autoscroll_stop(m);
        if (msg == UI_MSG_FOCUS_OUT)
            m->focus_link = -1;
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_FOCUS_IN:
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_MOUSE_DOWN: {
        const ui_mouse *mouse = arg;
        if (mouse->button != UI_BUTTON_LEFT && mouse->button != UI_BUTTON_MIDDLE)
            return 0;
        mouse_down(w, m, mouse);
        return 1;
    }
    case UI_MSG_MOUSE_MOVE:
        mouse_move(w, m, arg);
        return 1;
    case UI_MSG_MOUSE_UP: {
        const ui_mouse *mouse = arg;
        if (mouse->button != UI_BUTTON_LEFT && mouse->button != UI_BUTTON_MIDDLE)
            return 0;
        if (mouse->button != m->press_button)
            return 1;
        int link = mouse->inside ? link_at(w, m, mouse) : -1;
        int pressed = m->press_link;
        m->press_link = -1;
        m->dragging = false;
        m->hdrag = -1;
        autoscroll_stop(m);
        if (pressed >= 0 && link == pressed)
            emit_link(w, m, link, mouse->mods, mouse->button);
        return 1;
    }
    case UI_MSG_WHEEL: {
        const ui_mouse *mouse = arg;
        int wi = (mouse->mods & UI_MOD_SHIFT) && m->has_text
                     ? wide_at(m, mouse->y - BORDER + m->scroll) : -1;
        if (wi >= 0) {
            set_hx(w, m, wi, block_hx(m, &m->lay.wides[wi]) - mouse->wheel * HWHEEL_CELLS * m->lay.cw);
            return 1;
        }
        set_scroll(w, m, m->scroll - ((ui_mouse *)arg)->wheel * WHEEL_LINES * m->lay.ch);
        return 1;
    }
    case UI_MSG_KEY_DOWN:
        return key_down(w, m, arg);
    case UI_MSG_EDIT:
        return edit_cmd(w, m, *(ui_edit_cmd *)arg);
    case UI_MSG_CAN_EDIT:
        return can_edit(m, *(ui_edit_cmd *)arg);
    case UI_MSG_CONTEXT:
        return context(w, m, arg);
    case UI_MSG_MENU: {
        int cmd = ui__clip_menu_cmd(*(int *)arg);
        if (!m->own_menu || cmd < 0)
            break;
        m->own_menu = false;
        edit_cmd(w, m, (ui_edit_cmd)cmd);
        return 1;
    }
    case UI_MSG_MENU_CLOSED:
        m->own_menu = false;
        return 1;
    }
    return ui_default_proc(w, msg, arg);
}

ui_widget *ui_view_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags)
{
    if (flags != 0) {
        ui__fail("ui_view_new", EINVAL, "unknown flags 0x%x", flags);
        return NULL;
    }
    ui_widget *n = ui__text_widget_new("ui_view_new", parent, md_proc, x, y, w, h, "", sizeof(md),
                                       UI_FOCUSABLE);
    if (n == NULL)
        return NULL;
    md *m = ui_widget_data(n);
    m->focus_link = m->press_link = -1;
    m->scroll_timer = -1;
    m->hdrag = -1;
    m->bar = ui_scroll_new(n, 0, 0, UI_SCROLL_SIZE, UI_SCROLL_SIZE, true);
    if (m->bar == NULL) {
        ui_widget_destroy(n);
        return NULL;
    }
    ui_on(m->bar, UI_CHANGED, bar_changed, n);
    ui_scroll_set_step(m->bar, 14);
    ui_widget_show(m->bar, false);
    m->font = n->font;
    if (ui__forms_init(&m->forms, n, &m->doc, &m->lay, &m->scroll) != 0) {
        ui_widget_destroy(n);
        return NULL;
    }
    return n;
}

static md *md_of(ui_widget *w, const char *fn)
{
    if (!ui__alive(w, fn))
        return NULL;
    if (w->proc != md_proc) {
        ui__fail(fn, EINVAL, "not a Markdown view");
        return NULL;
    }
    return ui_widget_data(w);
}

// Shows the parsed document d with its layout l (both taken over; freed on an error) in w.
static int install_laid(ui_widget *w, md *m, ui_view_model d, ui_view_layout l, bool bar,
                        const char *who)
{
    int err = 0;
    md_pic *pics = calloc((size_t)d.nimgs + 1, sizeof *pics);
    ui_view_isize *isz = calloc((size_t)d.nimgs + 1, sizeof *isz);
    int *hx = calloc(2 * ((size_t)d.nblocks + 1), sizeof *hx);
    int *lead = calloc((size_t)d.nimgs + 1, sizeof *lead);
    if (pics == NULL || isz == NULL || hx == NULL || lead == NULL)
        err = ENOMEM;
    if (err != 0) {
        free(hx);
        free(pics);
        free(isz);
        free(lead);
        ui__view_layout_free(&l);
        ui__view_free(&d);
        return ui__fail(who, err, "laying the text out: %s", strerror(err));
    }
    for (int i = 0; i < d.nimgs; i++) {      // one ask per distinct src
        lead[i] = i;
        for (int k = 0; k < i; k++)
            if (lead[k] == k && strcmp(d.imgs[k].src, d.imgs[i].src) == 0) { lead[i] = k; break; }
    }
    // The worker may be laying the old document out: wait for it before it is freed.
    m->lver++;
    if (m->id != 0)
        ui__view_worker_cancel_relayouts(m->id);
    free_pics(m);
    ui__forms_clear(&m->forms);   // its widgets name fields of the old document
    ui__view_layout_free(&m->lay);
    ui__view_free(&m->doc);
    free(m->hx);
    m->hx = hx;
    m->nhx = d.nblocks + 1;
    m->hdrag = -1;
    m->pics = pics;
    m->isz = isz;
    m->lead = lead;
    m->base = m->next_base;
    m->next_base += d.nimgs;
    m->doc = d;
    mark_links(m);
    m->lay = l;
    m->has_text = true;
    m->bar_shown = bar;
    m->gen++;                     // a page asked for before this one is out of date
    m->dgen++;
    clamp_hx(m);
    m->scroll = 0;
    m->font = w->font;
    m->focus_link = m->press_link = -1;
    sel_clear(w, m);
    ui_scroll_set_step(m->bar, m->lay.ch);
    ui__forms_build(&m->forms);   // failures are logged; the fields that were made work
    place_bar(w, m);
    ui_widget_invalidate(w);
    request_images(w, m);
    return 0;
}

// Shows the parsed document d (taken over; freed on an error) in w.
static int install(ui_widget *w, md *m, ui_view_model d, const char *who)
{
    ui_view_layout l = { 0 };
    bool bar;
    int err = lay_out(w, m, &d, NULL, &l, &bar);
    if (err != 0) {
        ui__view_free(&d);
        return ui__fail(who, err, "laying the text out: %s", strerror(err));
    }
    return install_laid(w, m, d, l, bar, who);
}

// ---- Pages made on the worker thread (18.16.5a) ----

// The views that asked for a page: the worker names them by id (a view may be destroyed
// while its page is made).
static ui_widget **loaders;
static int nloaders, caploaders;
static uint32_t next_id;

static md *loader_md(uint32_t id)
{
    for (int i = 0; i < nloaders; i++) {
        md *m = ui_widget_data(loaders[i]);
        if (m->id == id)
            return m;
    }
    return NULL;
}

static void forget_view(md *m)
{
    for (int i = 0; i < nloaders; i++) {
        if (ui_widget_data(loaders[i]) == m) {
            loaders[i] = loaders[--nloaders];
            break;
        }
    }
}

static ui_widget *widget_of_md(const md *m)
{
    for (int i = 0; i < nloaders; i++)
        if (ui_widget_data(loaders[i]) == m)
            return loaders[i];
    return NULL;
}

static int register_view(ui_widget *w, md *m)
{
    if (m->id != 0)
        return 0;
    if (nloaders == caploaders) {
        int cap = caploaders ? 2 * caploaders : 4;
        ui_widget **n = realloc(loaders, (size_t)cap * sizeof *n);
        if (n == NULL)
            return ENOMEM;
        loaders = n;
        caploaders = cap;
    }
    loaders[nloaders++] = w;
    m->id = ++next_id;
    return 0;
}

// A relayout asked with relayout_async came back.
static void relayouted(ui_view_job *j)
{
    md *m = loader_md(j->view);
    if (m == NULL || j->dgen != m->dgen || j->ver != m->lver) {   // gone, a new page, or a newer ask
        ui__view_job_free(j);
        return;
    }
    ui_widget *w = widget_of_md(m);
    if (j->err != 0) {
        ui__fail("ui_view", j->err, "laying the page out: %s", strerror(j->err));
    } else {
        ui_view_layout l = j->layout;
        bool bar = j->bar;
        j->layout = (ui_view_layout){ 0 };
        apply_layout(w, m, l, bar, j->keep_offset);
        request_images(w, m);
    }
    ui__view_job_free(j);
}

// Asks the worker for a relayout of a big page; the old layout stays shown until it arrives.
// False: do it here (a small page, or no worker).
static bool relayout_async(ui_widget *w, md *m, bool keep_offset)
{
    if (m->doc.text_len < ui__view_async_min || register_view(w, m) != 0)
        return false;
    ui_view_job *j = calloc(1, sizeof *j);
    if (j != NULL)
        j->isz = calloc((size_t)m->doc.nimgs + 1, sizeof *j->isz);
    if (j == NULL || j->isz == NULL || !lay_params(w, m, &j->lay)) {
        ui__view_job_free(j);
        return false;
    }
    memcpy(j->isz, m->isz, (size_t)m->doc.nimgs * sizeof *j->isz);
    j->relayout = true;
    j->src = &m->doc;
    j->view = m->id;
    j->dgen = m->dgen;
    j->ver = m->lver;
    j->keep_offset = keep_offset;
    if (ui__view_worker_submit(j) < 0) {
        ui__view_job_free(j);
        return false;
    }
    return true;
}

// A picture converted on the worker (ui_view_set_image_data): show it, unless its page is gone.
static void image_loaded(ui_view_job *j)
{
    md *m = loader_md(j->view);
    int i = m != NULL ? j->index - m->base : -1;
    if (m == NULL || j->dgen != m->dgen || i < 0 || i >= m->doc.nimgs
        || m->pics[i].state != PIC_CONVERTING) {
        ui__view_job_free(j);
        return;
    }
    ui_widget *w = widget_of_md(m);
    const char *src = m->doc.imgs[i].src;
    ui_view_image_done d = { .index = j->index, .err = j->err };
    if (j->err != 0) {
        ui__fail("ui_view_set_image_data", j->err, "image %s: can't decode it: %s", src, strerror(j->err));
        ui_view_image_failed(w, j->index);
    } else {
        errno = 0;
        if (ui_view_set_image(w, j->index, j->fvb, j->fvb_n) < 0)     // logs its own failures
            d.err = errno != 0 ? errno : EINVAL;
        if (m->pics[i].state == PIC_CONVERTING) {
            ui_view_image_failed(w, j->index);
            if (d.err == 0)
                d.err = EINVAL;
        }
        if (d.err == 0) {
            d.fvb = j->fvb;
            d.n = j->fvb_n;
            d.w = j->w;
            d.h = j->h;
        }
    }
    // The callback may destroy the view or load another page: the job is freed after it and
    // nothing of the view is used once it has run.
    ui_emit(w, UI_IMAGE_DONE, &d);
    ui__view_job_free(j);
}

void ui__view_loaded(ui_view_job *j)
{
    if (j->image) {
        image_loaded(j);
        return;
    }
    if (j->relayout) {
        relayouted(j);
        return;
    }
    md *m = loader_md(j->view);
    if (m == NULL || j->gen != m->gen) {      // the view is gone, or a newer page was set
        ui__view_job_free(j);
        return;
    }
    ui_widget *w = widget_of_md(m);
    int err = j->err;
    if (err != 0) {
        ui__fail("ui_view_load", err, "making the page: %s", strerror(err));
    } else {
        ui_view_lay_params now;
        bool stale = !lay_params(w, m, &now) || memcmp(&now, &j->lay, sizeof now) != 0;
        m->charset_known = j->known;
        ui_view_model d = j->doc;
        ui_view_layout l = j->layout;
        bool bar = j->bar;
        j->doc = (ui_view_model){ 0 };       // the widget owns them now
        j->layout = (ui_view_layout){ 0 };
        if (install_laid(w, m, d, l, bar, "ui_view_load") != 0)
            err = errno;
        else if (stale)
            relayout(w, m);                  // resized or re-fonted meanwhile
    }
    ui__view_job_free(j);
    int arg = err;
    ui_emit(w, UI_LOADED, &arg);
}

static int load(ui_widget *w, bool html, const char *text, size_t len, const char *charset,
                const char *who)
{
    md *m = md_of(w, who);
    if (m == NULL)
        return -1;
    if (text == NULL && len > 0)
        return ui__fail(who, EINVAL, "no text (NULL)");
    ui_view_job *j = calloc(1, sizeof *j);
    if (j != NULL) {
        j->text = malloc(len + 1);
        j->charset = charset != NULL ? strdup(charset) : NULL;
    }
    int err = j == NULL || j->text == NULL || (charset != NULL && j->charset == NULL) ? ENOMEM : 0;
    if (err == 0 && !lay_params(w, m, &j->lay))
        err = EINVAL;
    if (err == 0)
        err = register_view(w, m);
    if (err != 0) {
        ui__view_job_free(j);
        return ui__fail(who, err, "asking for the page: %s", strerror(err));
    }
    if (len > 0)
        memcpy(j->text, text, len);
    j->text[len] = '\0';
    j->len = len;
    j->html = html;
    j->view = m->id;
    j->gen = ++m->gen;
    if (ui__view_worker_submit(j) < 0) {
        err = errno;
        ui__view_job_free(j);
        return ui__fail(who, err, "starting the worker: %s", strerror(err));
    }
    return 0;
}

int ui_view_set_image_data(ui_widget *w, int index, const void *data, size_t n)
{
    static const char fn[] = "ui_view_set_image_data";
    md *m = md_of(w, fn);
    if (m == NULL)
        return -1;
    int i, r = pic_of(m, fn, index, &i);
    if (r <= 0)
        return r;
    if (m->pics[i].state == PIC_CONVERTING)
        return ui__fail(fn, EINVAL, "image %d (%s): already answered", index, m->doc.imgs[i].src);
    if (data == NULL || n == 0)
        return ui__fail(fn, EINVAL, "image %d (%s): no data", index, m->doc.imgs[i].src);
    ui_view_job *j = calloc(1, sizeof *j);
    if (j != NULL)
        j->text = malloc(n);
    int err = j == NULL || j->text == NULL ? ENOMEM : register_view(w, m);
    if (err == 0) {
        memcpy(j->text, data, n);
        j->len = n;
        j->image = true;
        j->index = index;
        j->view = m->id;
        j->dgen = m->dgen;
        j->max_w = m->pics[i].max_w > 0 ? m->pics[i].max_w : m->lay.width - 2 * padv(m);
        j->max_h = IMG_MAX_H;
        j->bg = bg_color(m);
        if (ui__view_worker_submit(j) < 0)
            err = errno;
    }
    if (err != 0) {
        ui__view_job_free(j);
        return ui__fail(fn, err, "image %d (%s): %s", index, m->doc.imgs[i].src, strerror(err));
    }
    m->pics[i].state = PIC_CONVERTING;
    return 0;
}

int ui_view_load_markdown(ui_widget *w, const char *text, size_t len)
{
    return load(w, false, text, len, NULL, "ui_view_load_markdown");
}

int ui_view_load_html(ui_widget *w, const char *html, size_t len, const char *charset)
{
    return load(w, true, html, len, charset, "ui_view_load_html");
}

int ui_view_set_markdown(ui_widget *w, const char *text, size_t len)
{
    md *m = md_of(w, "ui_view_set_markdown");
    if (m == NULL)
        return -1;
    if (text == NULL && len > 0)
        return ui__fail("ui_view_set_markdown", EINVAL, "no text (NULL)");
    ui_view_model d;
    int err = ui__view_parse_markdown(&d, text != NULL ? text : "", len);
    if (err != 0)
        return ui__fail("ui_view_set_markdown", err, "parsing the text: %s", strerror(err));
    m->charset_known = true;
    return install(w, m, d, "ui_view_set_markdown");
}

int ui_view_set_html(ui_widget *w, const char *html, size_t len, const char *charset)
{
    md *m = md_of(w, "ui_view_set_html");
    if (m == NULL)
        return -1;
    if (html == NULL && len > 0)
        return ui__fail("ui_view_set_html", EINVAL, "no text (NULL)");
    ui_view_model d;
    bool known = true;
    int err = ui__view_parse_html(&d, html != NULL ? html : "", len, charset, &known);
    if (err != 0)
        return ui__fail("ui_view_set_html", err, "parsing the page: %s", strerror(err));
    m->charset_known = known;
    return install(w, m, d, "ui_view_set_html");
}

const char *ui_view_title(ui_widget *w)
{
    md *m = md_of(w, "ui_view_title");
    if (m == NULL)
        return NULL;
    return m->doc.title != NULL ? m->doc.title : "";
}

bool ui_view_charset_known(ui_widget *w)
{
    md *m = md_of(w, "ui_view_charset_known");
    return m != NULL && m->charset_known;
}

int ui_view_heading_count(ui_widget *w)
{
    md *m = md_of(w, "ui_view_heading_count");
    return m == NULL ? -1 : m->doc.nheadings;
}

int ui_view_heading(ui_widget *w, int i, int *level, const char **text, const char **anchor)
{
    md *m = md_of(w, "ui_view_heading");
    if (m == NULL)
        return -1;
    if (i < 0 || i >= m->doc.nheadings)
        return ui__fail("ui_view_heading", EINVAL, "heading %d of %d", i, m->doc.nheadings);
    const ui_view_head *h = &m->doc.headings[i];
    if (level != NULL)
        *level = h->level;
    if (text != NULL)
        *text = h->text;
    if (anchor != NULL)
        *anchor = h->anchor;
    return 0;
}

int ui_view_scroll_to_anchor(ui_widget *w, const char *anchor)
{
    md *m = md_of(w, "ui_view_scroll_to_anchor");
    if (m == NULL)
        return -1;
    if (anchor == NULL)
        return ui__fail("ui_view_scroll_to_anchor", EINVAL, "no anchor (NULL)");
    for (int i = 0; i < m->doc.nanchors; i++) {
        const ui_view_anchor *a = &m->doc.anchors[i];
        if (strcmp(a->name, anchor) != 0)
            continue;
        int y = ui__view_y_of(&m->lay, a->off);
        set_scroll(w, m, y >= 0 ? y : m->lay.block_y[a->block]);
        return 0;
    }
    errno = ENOENT;
    return -1;
}

int ui_view_scroll(ui_widget *w)
{
    md *m = md_of(w, "ui_view_scroll");
    return m == NULL ? -1 : m->scroll;
}

// A match in a wide code block's hidden part: scroll the block so it starts a third in.
static void reveal_sideways(ui_widget *w, md *m, uint32_t off)
{
    int fi = ui__view_frag_of(&m->lay, off);
    if (fi < 0 || m->lay.frags[fi].wide < 0)
        return;
    const ui_view_frag *f = &m->lay.frags[fi];
    int wi = f->wide;
    const ui_view_wide *wd = &m->lay.wides[wi];
    int rel = f->x - wd->x + (int)ui__utf8_count_n(m->doc.text + f->off, off - f->off) * m->lay.cw;
    int hx = block_hx(m, wd);
    if (rel < hx || rel + m->lay.cw > hx + wd->w)
        set_hx(w, m, wi, rel - wd->w / 3);
}

int ui_view_find(ui_widget *w, const char *what, unsigned flags)
{
    md *m = md_of(w, "ui_view_find");
    if (m == NULL)
        return -1;
    if (what == NULL || what[0] == 0 || (flags & ~(unsigned)(UI_FIND_CASE | UI_FIND_WORD | UI_FIND_UP | UI_FIND_WRAP))) {
        errno = EINVAL;
        return -1;
    }
    if (!m->has_text)
        return 0;
    bool up = flags & UI_FIND_UP;
    uint32_t from;
    if (m->anchor != m->end) {
        uint32_t lo, hi;
        sel_range(m, &lo, &hi);
        from = up ? lo : hi;
    } else {
        const ui_view_layout *l = &m->lay;
        int vh = view_h(w);
        from = up ? (uint32_t)m->doc.text_len : 0;
        if (!up) {
            for (int i = ui__view_first_frag_at(l, m->scroll); i < l->nfrags; i++)
                if (!l->frags[i].gen) { from = l->frags[i].off; break; }
        } else {
            for (int i = l->nfrags - 1; i >= 0; i--)
                if (!l->frags[i].gen && l->frags[i].y < m->scroll + vh) {
                    from = l->frags[i].off + l->frags[i].len;
                    break;
                }
        }
    }
    uint32_t s, e;
    if (!ui__view_find(&m->doc, from, what, (unsigned)flags, &s, &e))
        return 0;
    set_sel(w, m, s, e);
    int y = ui__view_y_of(&m->lay, s);
    if (y >= 0 && (y < m->scroll || y + m->lay.ch > m->scroll + view_h(w)))
        set_scroll(w, m, y - view_h(w) / 3);
    reveal_sideways(w, m, s);
    return 1;
}

int ui_view_set_scroll(ui_widget *w, int y)
{
    md *m = md_of(w, "ui_view_set_scroll");
    if (m == NULL)
        return -1;
    set_scroll(w, m, y);
    return 0;
}

int ui_view_set_link_check(ui_widget *w, ui_view_link_check active, void *user)
{
    md *m = md_of(w, "ui_view_set_link_check");
    if (m == NULL)
        return -1;
    m->check = active;
    m->check_user = user;
    mark_links(m);
    ui_widget_invalidate(w);
    return 0;
}

int ui_view_set_theme(ui_widget *w, const ui_text_theme *t)
{
    md *m = md_of(w, "ui_view_set_theme");
    if (m == NULL)
        return -1;
    if (t == NULL) {
        m->themed = false;
            m->spacing = 0;
    } else {
        m->themed = true;
        m->th = *t;
        m->pad_extra = (t->margin < 0 ? 0 : t->margin) - MARGIN;
        m->spacing = t->spacing < 0 ? 0 : t->spacing;
        ui__theme_font(w, t->font);
    }
    // A new font shows as m->font != w->font in paint; a new margin or spacing needs the layout.
    m->font = -1;
    relayout_at(w, m, true);
    ui_widget_invalidate(w);
    return 0;
}
