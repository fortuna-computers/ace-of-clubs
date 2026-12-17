// The Markdown view widget (task 9.2.18c). The document (md_doc.c) and the
// layout (md_layout.c) are pure; this file keeps them, the scroll position
// and the focused link, maps keys and the mouse, and draws the fragments.
#include "ui_md.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "md_form.h"
#include "md_internal.h"
#include "ui_internal.h"
#include "ui_utf8.h"
#include "ui_hid.h"


#define BORDER 2              // the sunken bevel
#define MARGIN 4              // the layout's own margin around the page (md_layout.c)
#define WHEEL_LINES 3
#define FIT_CELLS 60
#define FIT_ROWS 20
#define DRAG_PX 4             // a press on a link moves this far before it selects instead
#define CLIP_MAX 65536        // the most ui_clip_set_text takes
#define AUTOSCROLL_MS 50      // while a selection is dragged past the top or bottom edge

typedef struct md md;
struct md {
    ui_md_doc doc;
    ui_md_layout lay;
    ui_md_forms forms;
    bool has_text;
    bool charset_known;     // the last ui_md_set_html page's charset was one we decode
    bool bar_shown;
    int scroll;               // px
    int focus_link;           // doc link index with the focus box; -1: none
    int press_link;           // the link the left button went down on; -1: none
    int font;                 // the font the layout was made for
    ui_widget *bar;
    uint32_t anchor, end;     // the selection [min, max) in document offsets; equal: none
    bool dragging;
    bool by_word;             // the drag extends by whole words
    uint32_t word_from, word_to;   // the double-clicked word
    int press_x, press_y;     // where the left button went down
    int last_x, last_y;       // the pointer's last point while dragging
    int scroll_timer;         // autoscroll; -1: none
    bool own_menu;            // the built-in Copy / Select All menu is open
};


static int md_proc(ui_widget *w, int msg, void *arg);
static int edit_cmd(ui_widget *w, md *m, ui_edit_cmd cmd);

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

// ---- Layout --------------------------------------------------------------------------

static bool has_glyph(uint32_t cp, void *ctx)
{
    // Of the built-in fonts only fortuna (0) and tiny5 (4) have the small
    // bullets and squares; the others have the plain bullet.
    int slot = (int)(intptr_t)ctx;
    if (cp == 0x2022)
        return true;
    return (cp == 0x25E6 || cp == 0x25AA) && (slot == 0 || slot == 4);
}

static int lay_out(ui_widget *w, const ui_md_doc *d, ui_md_layout *l, bool *bar)
{
    int cw, ch;
    if (!ui__font_cell(w->font, &cw, &ch))
        return EINVAL;
    void *ctx = (void *)(intptr_t)w->font;
    // Without the bar first; if the page is taller than the view, again with it
    // (narrower text is never shorter, so the bar stays).
    for (int pass = 0; pass < 2; pass++) {
        int err = ui__md_layout(l, d, view_w(w, pass == 1), cw, ch, has_glyph, ctx);
        if (err != 0)
            return err;
        *bar = pass == 1;
        if (l->height <= view_h(w))
            return 0;
        if (pass == 0) {
            ui__md_layout_free(l);
        }
    }
    return 0;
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
                    m->scroll - old, ui_color(UI_COLOR_FIELD));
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
// visible block at the top.
static void relayout(ui_widget *w, md *m)
{
    if (m->font != w->font)
        ui__forms_set_font(&m->forms, w->font);
    m->font = w->font;
    if (!m->has_text)
        return;
    int block = top_block(m);
    ui_md_layout l = { 0 };
    bool bar;
    int err = lay_out(w, &m->doc, &l, &bar);
    if (err != 0) {
        ui__fail("ui_md", err, "laying the page out: %s", strerror(err));
        return;
    }
    ui__md_layout_free(&m->lay);
    m->lay = l;
    m->bar_shown = bar;
    m->scroll = block >= 0 ? m->lay.block_y[block] : 0;
    if (m->scroll > max_scroll(w, m))
        m->scroll = max_scroll(w, m);
    place_bar(w, m);
    ui_widget_invalidate(w);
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
}

// ---- Painting ------------------------------------------------------------------------

typedef struct {
    ui_widget *w;
    const md *m;
    int ox, oy;               // the page's origin in the widget (scroll applied)
    ui_paint clip;            // paint rectangle within the view, widget coordinates
    bool limited;             // clip_to also stays inside lim (a selected span's cells)
    ui_paint lim;
    char *buf;
    size_t cap;
} pen;

static void clip_to(pen *p, int x, int y, int w, int h)
{
    int x1 = x < p->clip.x ? p->clip.x : x, y1 = y < p->clip.y ? p->clip.y : y;
    int x2 = x + w > p->clip.x + p->clip.w ? p->clip.x + p->clip.w : x + w;
    int y2 = y + h > p->clip.y + p->clip.h ? p->clip.y + p->clip.h : y + h;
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
    const ui_md_layout *l = &p->m->lay;
    ui_widget *w = p->w;
    int edge = ui_color(UI_COLOR_EDGE);
    for (int i = 0; i < l->ndecos; i++) {
        const ui_md_deco *d = &l->decos[i];
        int x = p->ox + d->x, y = p->oy + d->y;
        if (y + d->h <= p->clip.y || y >= p->clip.y + p->clip.h)
            continue;
        switch (d->kind) {
        case UI_MD_D_BOX:
            ui_draw_rect(w, x, y, d->w, d->h, ui_color(UI_COLOR_FACE), true);
            break;
        case UI_MD_D_CHECK:
        case UI_MD_D_CHECKED:
            ui_draw_rect(w, x, y, d->w, d->h, edge, false);
            if (d->kind == UI_MD_D_CHECKED && d->w > 4 && d->h > 4) {
                ui_draw_line(w, x + 2, y + 2, x + d->w - 3, y + d->h - 3, edge);
                ui_draw_line(w, x + 2, y + d->h - 3, x + d->w - 3, y + 2, edge);
            }
            break;
        default:   // rule, quote bar, table grid
            ui_draw_rect(w, x, y, d->w, d->h, edge, true);
        }
    }
}

// The fragment's text as a NUL-ended string in p->buf.
static const char *frag_text(pen *p, const ui_md_frag *f)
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
static void draw_glyphs(pen *p, const ui_md_frag *f, const char *s, int x, int y, int tw, int fg)
{
    ui_widget *w = p->w;
    int ch = p->m->lay.ch;
    bool bold = f->style & UI_MD_BOLD, italic = f->style & UI_MD_ITALIC;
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

static void draw_lines(pen *p, const ui_md_frag *f, int x, int y, int tw, int fg)
{
    int ch = p->m->lay.ch;
    if (f->style & UI_MD_STRIKE)
        ui_draw_line(p->w, x, y + ch / 2, x + tw - 1, y + ch / 2, fg);
    if (f->style & UI_MD_LINK)
        ui_draw_line(p->w, x, y + ch - 1, x + tw - 1, y + ch - 1, fg);
}

// Code spans and blocks: the card's palette red, as the code editor's UI_CODE_CODE
// (code_syntax.c). The palette has no theme role for it.
#define CODE_COLOR 8

static void paint_frag(pen *p, int idx)
{
    const ui_md_frag *f = &p->m->lay.frags[idx];
    ui_widget *w = p->w;
    const char *s = frag_text(p, f);
    if (s == NULL)
        return;
    int ch = p->m->lay.ch, cw = p->m->lay.cw;
    int x = p->ox + f->x, y = p->oy + f->y, tw = ui_text_width(w, s);
    int fg = ui_color(f->style & UI_MD_LINK ? UI_COLOR_HIGHLIGHT
                      : f->style & UI_MD_DIM ? UI_COLOR_TEXT_DISABLED : UI_COLOR_FIELD_TEXT);
    if (!(f->style & (UI_MD_LINK | UI_MD_DIM)) && (f->style & UI_MD_CODE))
        fg = CODE_COLOR;
    p->limited = false;
    draw_glyphs(p, f, s, x, y, tw, fg);
    draw_lines(p, f, x, y, tw, fg);
    uint32_t from, to;
    if (p->m->anchor == p->m->end)
        return;
    uint32_t a = p->m->anchor < p->m->end ? p->m->anchor : p->m->end;
    uint32_t b = p->m->anchor < p->m->end ? p->m->end : p->m->anchor;
    if (!ui__md_frag_sel(&p->m->lay, idx, a, b, &from, &to))
        return;
    // The selected cells: their background, then the glyphs again on it. The
    // lines (underline, strike) go over it in the selection's text color.
    const char *t = f->gen ? p->m->lay.gen : p->m->doc.text;
    int c0 = (int)ui__utf8_count_n(t + f->off, from), c1 = c0 + (int)ui__utf8_count_n(t + f->off + from, to - from);
    int sx = x + c0 * cw, sw = (c1 - c0) * cw;
    int hl = ui_color(UI_COLOR_HIGHLIGHT), ht = ui_color(UI_COLOR_HIGHLIGHT_TEXT);
    p->limited = true;
    p->lim = (ui_paint){ sx, y, sw, ch };
    clip_to(p, sx, y, sw, ch);
    ui_draw_rect(w, sx, y, sw, ch, hl, true);
    draw_glyphs(p, f, s, x, y, tw, ht);
    draw_lines(p, f, x, y, tw, ht);
    p->limited = false;
    clip_to(p, p->clip.x, p->clip.y, p->clip.w, p->clip.h);
}

static void paint(ui_widget *w, md *m, const ui_paint *pr)
{
    if (m->font != w->font)
        relayout(w, m);
    ui_draw_rect(w, 0, 0, w->w, w->h, ui_color(UI_COLOR_FIELD), true);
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
    const ui_md_layout *l = &m->lay;
    int top = y1 - p.oy, bottom = y2 - p.oy;   // page coordinates
    for (int i = ui__md_first_frag_at(l, top); i < l->nfrags && l->frags[i].y < bottom; i++)
        paint_frag(&p, i);
    if (m->focus_link >= 0 && ui_widget_has_focus(w) && ui_widget_enabled(w))
        for (int i = 0; i < l->nhits; i++)
            if (l->hits[i].link == m->focus_link)
                ui_draw_focus(w, p.ox + l->hits[i].x, p.oy + l->hits[i].y, l->hits[i].w,
                              l->hits[i].h);
    free(p.buf);
}

// ---- Links and keys ------------------------------------------------------------------

static void emit_link(ui_widget *w, md *m, int link)
{
    if (link >= 0 && link < m->doc.nlinks)
        ui_emit(w, UI_LINK, m->doc.links[link]);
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
        const ui_md_hit *h = &m->lay.hits[i];
        if (h->link == link) {
            show_span(w, m, h->y, h->h);
            return;
        }
    }
}

static void show_field(ui_widget *w, md *m, int field)
{
    for (int i = 0; i < m->lay.nfboxes; i++) {
        const ui_md_fbox *b = &m->lay.fboxes[i];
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
        const ui_md_tab *t = &m->lay.tabs[i];
        if (fld >= 0 ? t->field && t->idx == fld : !t->field && t->idx == m->focus_link)
            return i;
    }
    return -1;
}

// Moves the focus to Tab stop i: a link (the widget's own focus box) or a field's
// widget. false: it can't (a disabled field, one with no widget).
static bool focus_tab(ui_widget *w, md *m, int i)
{
    const ui_md_tab *t = &m->lay.tabs[i];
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
    if (k->mods != 0)
        return false;
    switch (k->hid) {
    case HID_ENTER:
    case HID_KP_ENTER:
        if (m->focus_link < 0)
            return false;
        emit_link(w, m, m->focus_link);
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
    return ui__md_hit_at(&m->lay, mouse->x - BORDER, mouse->y - BORDER + m->scroll);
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
    const ui_md_layout *l = &m->lay;
    int top = -1, bottom = 0, limit = m->scroll + view_h(w);
    for (int i = ui__md_first_frag_at(l, m->scroll); i < l->nfrags && l->frags[i].y < limit; i++) {
        uint32_t from, to;
        if (!ui__md_frag_sel(l, i, a, b, &from, &to))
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
    return ui__md_pos_at(&m->lay, &m->doc, x - BORDER, y - BORDER + m->scroll);
}

// Moves the selection's end to pos; a drag by words keeps the first word whole.
static void sel_end(ui_widget *w, md *m, uint32_t pos)
{
    uint32_t anchor = m->anchor, end = pos;
    if (m->by_word) {
        uint32_t nf, nt;
        ui__md_word_at(&m->doc, pos, &nf, &nt);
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
    char *text = ui__md_sel_text(&m->doc, a, b, &len);
    if (text == NULL)
        return ui__fail("ui_md", errno, "copying the selection: %s", strerror(errno));
    if (len > CLIP_MAX) {      // the clipboard's limit (ui_clip_set_text): refuse, never truncate
        free(text);
        return ui__fail("ui_md", EFBIG, "the selection is %zu bytes, over the clipboard's %d", len, CLIP_MAX);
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

static void mouse_down(ui_widget *w, md *m, const ui_mouse *mouse)
{
    m->press_link = -1;
    if (!m->has_text)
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
        ui__md_word_at(&m->doc, pos, &m->word_from, &m->word_to);
        m->by_word = true;
        set_sel(w, m, m->word_from, m->word_to);
    } else {
        m->press_link = link_at(w, m, mouse);
        set_sel(w, m, pos, pos);
    }
}

static void mouse_move(ui_widget *w, md *m, const ui_mouse *mouse)
{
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

// ---- The proc ------------------------------------------------------------------------

static int md_proc(ui_widget *w, int msg, void *arg)
{
    md *m = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_DESTROY:
        autoscroll_stop(m);
        ui__forms_free(&m->forms);   // the widgets die with this one
        ui__md_layout_free(&m->lay);
        ui__md_free(&m->doc);
        return 1;
    case UI_MSG_FIT: {
        ui_size *s = arg;
        int cw, ch;
        if (!ui__font_cell(w->font, &cw, &ch)) {
            cw = 7;
            ch = 14;
        }
        s->w = FIT_CELLS * cw + 2 * (BORDER + MARGIN) + UI_SCROLL_SIZE;
        s->h = FIT_ROWS * ch + 2 * (BORDER + MARGIN);
        if (m->font != w->font && m->bar != NULL)
            relayout(w, m);
        return 1;
    }
    case UI_MSG_PAINT:
        paint(w, m, arg);
        return 1;
    case UI_MSG_RESIZE:
        relayout(w, m);
        return 1;
    case UI_MSG_THEME:
        ui_widget_invalidate(w);
        return 1;
    case UI_MSG_FOCUS_OUT:
    case UI_MSG_ENABLE:
        m->press_link = -1;
        m->dragging = false;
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
        if (mouse->button != UI_BUTTON_LEFT)
            return 0;
        mouse_down(w, m, mouse);
        return 1;
    }
    case UI_MSG_MOUSE_MOVE:
        mouse_move(w, m, arg);
        return 1;
    case UI_MSG_MOUSE_UP: {
        const ui_mouse *mouse = arg;
        if (mouse->button != UI_BUTTON_LEFT)
            return 0;
        int link = mouse->inside ? link_at(w, m, mouse) : -1;
        int pressed = m->press_link;
        m->press_link = -1;
        m->dragging = false;
        autoscroll_stop(m);
        if (pressed >= 0 && link == pressed)
            emit_link(w, m, link);
        return 1;
    }
    case UI_MSG_WHEEL:
        set_scroll(w, m, m->scroll - ((ui_mouse *)arg)->wheel * WHEEL_LINES * m->lay.ch);
        return 1;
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

ui_widget *ui_md_new(ui_widget *parent, int x, int y, int w, int h, unsigned flags)
{
    if (flags != 0) {
        ui__fail("ui_md_new", EINVAL, "unknown flags 0x%x", flags);
        return NULL;
    }
    ui_widget *n = ui__text_widget_new("ui_md_new", parent, md_proc, x, y, w, h, "", sizeof(md),
                                       UI_FOCUSABLE);
    if (n == NULL)
        return NULL;
    md *m = ui_widget_data(n);
    m->focus_link = m->press_link = -1;
    m->scroll_timer = -1;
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

// Installs the parsed document d (taken over on success; the caller frees it on -1).
static int install(ui_widget *w, md *m, ui_md_doc *d, const char *fn)
{
    ui_md_layout l = { 0 };
    bool bar;
    int err = lay_out(w, d, &l, &bar);
    if (err != 0)
        return ui__fail(fn, err, "laying the text out: %s", strerror(err));
    ui__forms_clear(&m->forms);   // its widgets name fields of the old document
    ui__md_layout_free(&m->lay);
    ui__md_free(&m->doc);
    m->doc = *d;
    m->lay = l;
    m->has_text = true;
    m->bar_shown = bar;
    m->scroll = 0;
    m->font = w->font;
    m->focus_link = m->press_link = -1;
    sel_clear(w, m);
    ui_scroll_set_step(m->bar, m->lay.ch);
    ui__forms_build(&m->forms);   // failures are logged; the fields that were made work
    place_bar(w, m);
    ui_widget_invalidate(w);
    return 0;
}

int ui_md_set_text(ui_widget *w, const char *text, size_t len)
{
    md *m = md_of(w, "ui_md_set_text");
    if (m == NULL)
        return -1;
    if (text == NULL && len > 0)
        return ui__fail("ui_md_set_text", EINVAL, "no text (NULL)");
    ui_md_doc d;
    int err = ui__md_parse(&d, text != NULL ? text : "", len);
    if (err != 0)
        return ui__fail("ui_md_set_text", err, "parsing the text: %s", strerror(err));
    if (install(w, m, &d, "ui_md_set_text") != 0) {
        ui__md_free(&d);
        return -1;
    }
    m->charset_known = true;
    return 0;
}

int ui_md_set_html(ui_widget *w, const char *html, size_t len, const char *charset)
{
    md *m = md_of(w, "ui_md_set_html");
    if (m == NULL)
        return -1;
    if (html == NULL && len > 0)
        return ui__fail("ui_md_set_html", EINVAL, "no text (NULL)");
    ui_md_doc d;
    bool known;
    int err = ui__html_parse(&d, html != NULL ? html : "", len, charset, &known);
    if (err != 0)
        return ui__fail("ui_md_set_html", err, "parsing the page: %s", strerror(err));
    if (install(w, m, &d, "ui_md_set_html") != 0) {
        ui__md_free(&d);
        return -1;
    }
    m->charset_known = known;
    return 0;
}

const char *ui_md_title(ui_widget *w)
{
    md *m = md_of(w, "ui_md_title");
    return m == NULL || m->doc.title == NULL ? "" : m->doc.title;
}

bool ui_md_charset_known(ui_widget *w)
{
    md *m = md_of(w, "ui_md_charset_known");
    return m == NULL || m->charset_known;
}

int ui_md_heading_count(ui_widget *w)
{
    md *m = md_of(w, "ui_md_heading_count");
    return m == NULL ? -1 : m->doc.nheadings;
}

int ui_md_heading(ui_widget *w, int i, int *level, const char **text, const char **anchor)
{
    md *m = md_of(w, "ui_md_heading");
    if (m == NULL)
        return -1;
    if (i < 0 || i >= m->doc.nheadings)
        return ui__fail("ui_md_heading", EINVAL, "heading %d of %d", i, m->doc.nheadings);
    const ui_md_head *h = &m->doc.headings[i];
    if (level != NULL)
        *level = h->level;
    if (text != NULL)
        *text = h->text;
    if (anchor != NULL)
        *anchor = h->anchor;
    return 0;
}

int ui_md_scroll_to_anchor(ui_widget *w, const char *anchor)
{
    md *m = md_of(w, "ui_md_scroll_to_anchor");
    if (m == NULL)
        return -1;
    if (anchor == NULL)
        return ui__fail("ui_md_scroll_to_anchor", EINVAL, "no anchor (NULL)");
    for (int i = 0; i < m->doc.nheadings; i++)
        if (strcmp(m->doc.headings[i].anchor, anchor) == 0) {
            set_scroll(w, m, m->lay.heading_y[i]);
            return 0;
        }
    errno = ENOENT;
    return -1;
}

int ui_md_scroll(ui_widget *w)
{
    md *m = md_of(w, "ui_md_scroll");
    return m == NULL ? -1 : m->scroll;
}

int ui_md_set_scroll(ui_widget *w, int y)
{
    md *m = md_of(w, "ui_md_set_scroll");
    if (m == NULL)
        return -1;
    set_scroll(w, m, y);
    return 0;
}
