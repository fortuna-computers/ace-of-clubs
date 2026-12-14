// The Markdown view widget (task 9.2.18c). The document (md_doc.c) and the
// layout (md_layout.c) are pure; this file keeps them, the scroll position
// and the focused link, maps keys and the mouse, and draws the fragments.
#include "ui_md.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "md_internal.h"
#include "ui_internal.h"

#define HID_ENTER 0x28
#define HID_TAB 0x2B
#define HID_SPACE 0x2C
#define HID_PAGEUP 0x4B
#define HID_HOME 0x4A
#define HID_END 0x4D
#define HID_PAGEDOWN 0x4E
#define HID_DOWN 0x51
#define HID_UP 0x52
#define HID_KP_ENTER 0x58

#define BORDER 2              // the sunken bevel
#define MARGIN 4              // the layout's own margin around the page (md_layout.c)
#define WHEEL_LINES 3
#define FIT_CELLS 60
#define FIT_ROWS 20

typedef struct {
    ui_md_doc doc;
    ui_md_layout lay;
    bool has_text;
    bool bar_shown;
    int scroll;               // px
    int focus_link;           // doc link index with the focus box; -1: none
    int press_link;           // the link the left button went down on; -1: none
    int font;                 // the font the layout was made for
    ui_widget *bar;
} md;

static int md_proc(ui_widget *w, int msg, void *arg);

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
}

static void set_scroll(ui_widget *w, md *m, int y)
{
    int max = max_scroll(w, m);
    y = y < 0 ? 0 : y > max ? max : y;
    if (y == m->scroll)
        return;
    m->scroll = y;
    ui_scroll_set_value(m->bar, y);
    ui_widget_invalidate(w);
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
    m->scroll = ui_scroll_value(bar);
    ui_widget_invalidate(w);
}

// ---- Painting ------------------------------------------------------------------------

typedef struct {
    ui_widget *w;
    const md *m;
    int ox, oy;               // the page's origin in the widget (scroll applied)
    ui_paint clip;            // paint rectangle within the view, widget coordinates
    char *buf;
    size_t cap;
} pen;

static void clip_to(pen *p, int x, int y, int w, int h)
{
    int x1 = x < p->clip.x ? p->clip.x : x, y1 = y < p->clip.y ? p->clip.y : y;
    int x2 = x + w > p->clip.x + p->clip.w ? p->clip.x + p->clip.w : x + w;
    int y2 = y + h > p->clip.y + p->clip.h ? p->clip.y + p->clip.h : y + h;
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

static void paint_frag(pen *p, const ui_md_frag *f)
{
    ui_widget *w = p->w;
    const char *s = frag_text(p, f);
    if (s == NULL)
        return;
    int ch = p->m->lay.ch;
    int x = p->ox + f->x, y = p->oy + f->y, tw = ui_text_width(w, s);
    int fg = ui_color(f->style & UI_MD_LINK ? UI_COLOR_HIGHLIGHT
                      : f->style & UI_MD_DIM ? UI_COLOR_TEXT_DISABLED : UI_COLOR_FIELD_TEXT);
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
        ui_draw_text(w, x, y, s, fg, -1);
        if (bold)
            ui_draw_text(w, x + 1, y, s, fg, -1);
    }
    if (f->style & UI_MD_STRIKE)
        ui_draw_line(w, x, y + ch / 2, x + tw - 1, y + ch / 2, fg);
    if (f->style & UI_MD_LINK)
        ui_draw_line(w, x, y + ch - 1, x + tw - 1, y + ch - 1, fg);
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
        paint_frag(&p, &l->frags[i]);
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

// The link after (dir > 0) or before cur in document order; -1: none.
static int step_link(const md *m, int cur, int dir)
{
    int best = -1;
    for (int i = 0; i < m->lay.nhits; i++) {
        int k = m->lay.hits[i].link;
        if (dir > 0 ? k > cur && (best < 0 || k < best) : k < cur && k > best)
            best = k;
    }
    return best;
}

// Scroll just enough to show the link's first piece.
static void show_link(ui_widget *w, md *m, int link)
{
    for (int i = 0; i < m->lay.nhits; i++) {
        const ui_md_hit *h = &m->lay.hits[i];
        if (h->link != link)
            continue;
        if (h->y < m->scroll)
            set_scroll(w, m, h->y);
        else if (h->y + h->h > m->scroll + view_h(w))
            set_scroll(w, m, h->y + h->h - view_h(w));
        return;
    }
}

static bool key_down(ui_widget *w, md *m, const ui_key *k)
{
    int line = m->lay.ch > 0 ? m->lay.ch : 1;
    int page = view_h(w) - line > line ? view_h(w) - line : line;
    unsigned others = k->mods & ~(unsigned)UI_MOD_SHIFT;
    if (k->hid == HID_TAB && others == 0) {
        bool back = k->mods & UI_MOD_SHIFT;
        int next = step_link(m, m->focus_link, back ? -1 : 1);
        if (next < 0)
            return false;
        m->focus_link = next;
        show_link(w, m, next);
        ui_widget_invalidate(w);
        return true;
    }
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

// ---- The proc ------------------------------------------------------------------------

static int md_proc(ui_widget *w, int msg, void *arg)
{
    md *m = ui_widget_data(w);
    switch (msg) {
    case UI_MSG_DESTROY:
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
        m->press_link = link_at(w, m, mouse);
        return 1;
    }
    case UI_MSG_MOUSE_UP: {
        const ui_mouse *mouse = arg;
        if (mouse->button != UI_BUTTON_LEFT)
            return 0;
        int link = mouse->inside ? link_at(w, m, mouse) : -1;
        int pressed = m->press_link;
        m->press_link = -1;
        if (pressed >= 0 && link == pressed)
            emit_link(w, m, link);
        return 1;
    }
    case UI_MSG_WHEEL:
        set_scroll(w, m, m->scroll - ((ui_mouse *)arg)->wheel * WHEEL_LINES * m->lay.ch);
        return 1;
    case UI_MSG_KEY_DOWN:
        return key_down(w, m, arg);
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
    m->bar = ui_scroll_new(n, 0, 0, UI_SCROLL_SIZE, UI_SCROLL_SIZE, true);
    if (m->bar == NULL) {
        ui_widget_destroy(n);
        return NULL;
    }
    ui_on(m->bar, UI_CHANGED, bar_changed, n);
    ui_scroll_set_step(m->bar, 14);
    ui_widget_show(m->bar, false);
    m->font = n->font;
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
    ui_md_layout l = { 0 };
    bool bar;
    err = lay_out(w, &d, &l, &bar);
    if (err != 0) {
        ui__md_free(&d);
        return ui__fail("ui_md_set_text", err, "laying the text out: %s", strerror(err));
    }
    ui__md_layout_free(&m->lay);
    ui__md_free(&m->doc);
    m->doc = d;
    m->lay = l;
    m->has_text = true;
    m->bar_shown = bar;
    m->scroll = 0;
    m->font = w->font;
    m->focus_link = m->press_link = -1;
    ui_scroll_set_step(m->bar, m->lay.ch);
    place_bar(w, m);
    ui_widget_invalidate(w);
    return 0;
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
