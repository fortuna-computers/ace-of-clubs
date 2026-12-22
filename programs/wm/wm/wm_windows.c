// The window table, frames, the desktop and the card's window commands
// (wm.h).
//
// A normal window gets a frame drawn from the theme (wm_theme.h): an edge
// line around it, a title bar as tall as the bar with the title and, on its
// right, the minimize, maximize (restore, while maximized) and close boxes
// (button zones 2, 1 and 0), a line under it, and a drop shadow on the
// right and bottom inside the window's rectangle. The frame's kind is also
// its zone set: 0, which the card gives every new normal window, moves the
// window by its title bar and resizes it by its edges and corners; fixed
// windows (1) only move, maximized ones (2) neither (task 9.1.3). Popups
// have no frame. Clients see only client parts: GEOMETRY and their requests
// are in client coordinates on screen; the table keeps the card's outer
// rectangles. No window goes above the bar's bottom (the strip is the
// bar's).
//
// States (task 9.1.3): maximized, the window fills the work area (the
// screen below the bar) and its normal rectangle is kept for the restore;
// minimized, the card has it off screen (it has no hide command), so it
// isn't drawn and gets no mouse events, while the table keeps where it was.
// The focus goes back to the most recently used visible window (wm_mru).
//
// Modal dialogs (task 9.2.12a; doc/wm.md "Modal windows"): a window with
// an owner_id is a dialog that blocks its owner. The windows a window owns,
// directly or through its dialogs, are its chain; the newest at the end is
// its top. A blocked window never keeps the focus (it goes to its top), its
// client part gets no mouse events, and its chain follows it when it is
// minimized, restored or destroyed. Owned dialogs stay out of the MRU
// order (so out of Alt+Tab), which lists their root window instead.
#include "wm.h"
#include "wm_art.h"
#include "wm_art_data.h"
#include "wm_aspect.h"
#include "wm_desks.h"

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EDGE 1
#define TILE 64                    // the desktop tile's side (a multiple of the patterns')

win_t wm_windows[WM_WINDOWS_MAX];
uint16_t wm_focus;

static wm_ids ids;
static uint32_t stamps;
static wm_mru mru;                 // the normal windows, last focused first
static uint8_t desk_cur;           // the current virtual desktop
static int tile_slot = -1;         // the desktop tile's image slot

int wm_bar_h(void)
{
    return wm_theme_bar_h(&wm_theme_now);
}

static int shadow_w(void)
{
    return wm_theme_shadow_w(&wm_theme_now);
}

// A title bar is as tall as the menu bar (wm_bar_h).
FcInsets wm_frame_insets(void)
{
    int s = shadow_w();
    return (FcInsets){ .top = (uint16_t)(EDGE + wm_bar_h() + 1), .left = EDGE,
                       .bottom = (uint16_t)(EDGE + s), .right = (uint16_t)(EDGE + s) };
}

// The title bar's boxes, right to left, per frame kind: their button zone
// numbers (BOX_NONE: no more).
enum { BOX_CLOSE = 0, BOX_MAXIMIZE = 1, BOX_MINIMIZE = 2, BOX_NONE = -1, BOXES = 3 };
static const struct {
    int8_t box[BOXES];
    bool moves, resizes;
} kinds[WM_FRAME_KINDS] = {
    [WM_FRAME_NORMAL] = { { BOX_CLOSE, BOX_MAXIMIZE, BOX_MINIMIZE }, true, true },
    [WM_FRAME_FIXED] = { { BOX_CLOSE, BOX_MINIMIZE, BOX_NONE }, true, false },
    [WM_FRAME_MAXIMIZED] = { { BOX_NONE, BOX_NONE, BOX_NONE }, false, false },   // no frame at all (9.20)
    [WM_FRAME_DIALOG] = { { BOX_CLOSE, BOX_NONE, BOX_NONE }, true, false },
};

static int box_count(int kind)
{
    int n = 0;
    while (n < BOXES && kinds[kind].box[n] != BOX_NONE)
        n++;
    return n;
}

// The title bar's boxes sit 2 px closer than a bar height apart (Andre, 9.15): the close box
// takes a bar height at the right, each box left of it BOX_PULL less.
#define BOX_PULL 2

// Distance from the frame's right inner edge to the left of box i (0: the close box).
static int box_left(int i)
{
    int t = wm_bar_h();
    return t + i * (t - BOX_PULL);
}

// The width of the first n boxes, from the right.
static int boxes_w(int n)
{
    return n == 0 ? 0 : box_left(n - 1);
}

// The zone sets, one per frame kind, from the theme: first match wins, so
// the boxes and the corners come before the title bar and the edges. The
// shadow (s) is no zone.
static void define_zones(wm_cmd *c)
{
    int16_t s = (int16_t)shadow_w(), t = (int16_t)wm_bar_h();
    for (int kind = 0; kind < WM_FRAME_KINDS; kind++) {
        if (kind == WM_FRAME_MAXIMIZED)
            continue;   // no frame, no zones: its windows have no zone set (zone_set_of)
        FcZone z[FC_ZONE_MAX];
        int n = 0, boxes = box_count(kind);
        for (int i = 0; i < boxes; i++)
            z[n++] = (FcZone){ (int16_t)(-box_left(i) - EDGE - s), EDGE,
                               (int16_t)(-boxes_w(i) - EDGE - s), (int16_t)(EDGE + t),
                               FC_ZONE_BUTTON(kinds[kind].box[i]) };
        if (kinds[kind].resizes) {
            const FcZone resize[] = {
                { 0, 0, 6, 6, FC_ZONE_RESIZE_TOP_LEFT },
                { (int16_t)(-6 - s), 0, (int16_t)-s, 6, FC_ZONE_RESIZE_TOP_RIGHT },
                { 0, (int16_t)(-6 - s), 6, (int16_t)-s, FC_ZONE_RESIZE_BOTTOM_LEFT },
                { (int16_t)(-6 - s), (int16_t)(-6 - s), (int16_t)-s, (int16_t)-s,
                  FC_ZONE_RESIZE_BOTTOM_RIGHT },
                { 0, 0, (int16_t)-s, EDGE, FC_ZONE_RESIZE_TOP },
                { 0, (int16_t)(-EDGE - s), (int16_t)-s, (int16_t)-s, FC_ZONE_RESIZE_BOTTOM },
                { 0, 0, EDGE, (int16_t)-s, FC_ZONE_RESIZE_LEFT },
                { (int16_t)(-EDGE - s), 0, (int16_t)-s, (int16_t)-s, FC_ZONE_RESIZE_RIGHT },
            };
            memcpy(&z[n], resize, sizeof resize);
            n += (int)(sizeof resize / sizeof resize[0]);
        }
        if (kinds[kind].moves)
            z[n++] = (FcZone){ EDGE, EDGE, (int16_t)(-boxes_w(boxes) - EDGE - s), (int16_t)(EDGE + t),
                               FC_ZONE_MOVE };
        WM_CMD(*c, fc_define_zone_set, (uint8_t)kind, z, (uint8_t)n);
    }
}

// The frame insets of the theme before the current one: a maximized window
// has none, but its restore rectangle (normal) is framed with these.
static FcInsets frame_before;

void wins_setup(wm_cmd *c)
{
    frame_before = wm_frame_insets();
    WM_CMD(*c, fc_mode_switch, FC_MODE_GUI, wm_res_asked);
    WM_CMD(*c, fc_set_background, 0, wm_theme_now.desktop);
    WM_CMD(*c, fc_set_target, 0, FC_PART_CLIENT);
    WM_CMD(*c, fc_clear, wm_theme_now.desktop);
    define_zones(c);
}

// ---- The desktop ----------------------------------------------------------

static bool pattern_dot(int x, int y)
{
    switch (wm_theme_now.desktop_pattern) {
    case WM_PATTERN_DOTS:
        return y % 4 == 0 && x % 4 == (y / 4 % 2) * 2;
    case WM_PATTERN_CHECKER:
        return (x + y) % 2 == 0;
    default:
        return false;
    }
}

// The tile as an FVB file (format 0: two pixels a byte, high nibble first).
static size_t tile_file(uint8_t *f)
{
    static const uint8_t header[9] = { 'F', 'B', 1, TILE, 0, TILE, 0, 255, 0 };
    memcpy(f, header, sizeof header);
    uint8_t bg = wm_theme_now.desktop, fg = wm_theme_now.desktop_pattern_color;
    uint8_t *p = f + sizeof header;
    for (int y = 0; y < TILE; y++) {
        for (int x = 0; x < TILE; x += 2) {
            uint8_t a = pattern_dot(x, y) ? fg : bg, b = pattern_dot(x + 1, y) ? fg : bg;
            *p++ = (uint8_t)(a << 4 | b);
        }
    }
    return (size_t)(p - f);
}

// The pattern over a rectangle of the root, tile by tile, each cut to it.
static void paint_pattern(int x, int y, int w, int h)
{
    if (wm_theme_now.desktop_pattern == WM_PATTERN_NONE || tile_slot < 0 || w <= 0 || h <= 0)
        return;
    static wm_cmd c;   // off the stack: 8 KB, which the kernel's calls share
    WM_CMD(c, fc_set_target, 0, FC_PART_CLIENT);
    for (int ty = y / TILE * TILE; ty < y + h; ty += TILE) {
        for (int tx = x / TILE * TILE; tx < x + w; tx += TILE) {
            int x0 = tx > x ? tx : x, y0 = ty > y ? ty : y;
            int x1 = tx + TILE < x + w ? tx + TILE : x + w;
            int y1 = ty + TILE < y + h ? ty + TILE : y + h;
            FcImageOptions o = { .region = true, .rx = (uint16_t)(x0 - tx),
                                 .ry = (uint16_t)(y0 - ty), .rw = (uint16_t)(x1 - x0),
                                 .rh = (uint16_t)(y1 - y0) };
            WM_CMD(c, fc_image_advanced, (int16_t)x0, (int16_t)y0, (uint16_t)tile_slot, &o);
            if (c.n > sizeof c.b - 32)
                wm_cmd_flush(&c);
        }
    }
    wm_cmd_flush(&c);
}

// The pattern, except under the monitor panel (which paints its own fill),
// then the panel's part of the rectangle.
static void paint_desktop(int x, int y, int w, int h)
{
    wm_rect p;
    if (!monitor_rect(&p)) {
        paint_pattern(x, y, w, h);
        return;
    }
    int x1 = x + w, y1 = y + h, px1 = p.x + p.w, py1 = p.y + p.h;
    int top = p.y > y ? (p.y < y1 ? p.y : y1) : y;                  // rows above the panel
    int bottom = py1 < y1 ? (py1 > y ? py1 : y) : y1;               // rows below it
    paint_pattern(x, y, w, top - y);
    paint_pattern(x, bottom, w, y1 - bottom);
    int mid0 = top, mid1 = bottom;
    int left = p.x > x ? (p.x < x1 ? p.x : x1) : x;
    int right = px1 < x1 ? (px1 > x ? px1 : x) : x1;
    paint_pattern(x, mid0, left - x, mid1 - mid0);
    paint_pattern(right, mid0, x1 - right, mid1 - mid0);
    monitor_paint(x, y, w, h);
}

void desktop_setup(void)
{
    monitor_setup();
    if (tile_slot < 0)
        tile_slot = wm_slot_alloc(&wm_images, WM_SELF);
    if (tile_slot < 0) {
        wm_log("no image slot for the desktop tile: no pattern");
        return;
    }
    static uint8_t cmd[16 + 9 + TILE * TILE / 2], file[9 + TILE * TILE / 2];
    size_t n = tile_file(file);
    int k = fc_delete_image(cmd, sizeof cmd, (uint16_t)tile_slot);
    k += fc_upload_image(cmd + k, sizeof cmd - (size_t)k, (uint16_t)tile_slot, file, (uint32_t)n);
    wm_card_write(cmd, (size_t)k);
    long start = wm_now_ms();
    wm_cmd c = { 0 };
    WM_CMD(c, fc_set_background, 0, wm_theme_now.desktop);
    WM_CMD(c, fc_set_target, 0, FC_PART_CLIENT);
    WM_CMD(c, fc_clear, wm_theme_now.desktop);
    wm_cmd_flush(&c);
    paint_desktop(0, 0, wm_screen_now.width, wm_screen_now.height);
    wm_debug("desktop painted in %ld ms (%ux%u, %d-px tiles)", wm_now_ms() - start,
             wm_screen_now.width, wm_screen_now.height, TILE);
}

void desktop_exposed(const FcEvent *ev)
{
    paint_desktop(ev->expose.x, ev->expose.y, ev->expose.w, ev->expose.h);
}

// ---- The table --------------------------------------------------------------

win_t *win_find(uint16_t id)
{
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {
        if (wm_windows[i].used && wm_windows[i].id == id)
            return &wm_windows[i];
    }
    return NULL;
}

static bool id_used(void *ctx, uint16_t id)
{
    (void)ctx;
    return win_find(id) != NULL || bar_owns(id) || pmenu_owns(id) || dialog_owns(id)
           || switcher_owns(id);
}

uint16_t win_new_id(void)
{
    return wm_ids_next(&ids, id_used, NULL);
}

win_t *win_focused(void)
{
    win_t *w = wm_focus != 0 ? win_find(wm_focus) : NULL;
    return w != NULL && !w->popup ? w : NULL;
}

win_t *win_focused_maximized(void)
{
    win_t *w = win_focused();
    return w != NULL && w->state == WM_STATE_MAXIMIZED ? w : NULL;
}

int win_count(const client_t *owner)
{
    int n = 0;
    for (int i = 0; i < WM_WINDOWS_MAX; i++)
        n += wm_windows[i].used && (owner == NULL || wm_windows[i].owner == owner);
    return n;
}

wm_rect win_client(const win_t *w)
{
    const FcInsets *in = &w->insets;
    int cw = w->outer.w - in->left - in->right;
    int ch = w->outer.h - in->top - in->bottom;
    return (wm_rect){ (int16_t)(w->outer.x + in->left), (int16_t)(w->outer.y + in->top),
                      (uint16_t)(cw > 0 ? cw : 0), (uint16_t)(ch > 0 ? ch : 0) };
}

bool win_origin(void *ctx, uint16_t window, FcPart part, int *x, int *y)
{
    (void)ctx;
    if (window == 0) {
        *x = *y = 0;
        return true;
    }
    win_t *w = win_find(window);
    if (w == NULL)
        return false;
    *x = w->outer.x + (part == FC_PART_CLIENT ? w->insets.left : 0);
    *y = w->outer.y + (part == FC_PART_CLIENT ? w->insets.top : 0);
    return true;
}

static void send_geometry(win_t *w)
{
    wm_msg m = { .type = WM_GEOMETRY, .id = w->id, .geometry = win_client(w) };
    cli_send(w->owner, &m);
}

// A box's image (the art sheet's close_box ...: outline included) centred in the k x k spot
// at (x0, y0), its ink in color (shared by the frame's boxes and the bar's buttons over a
// maximized window).
void wm_box_glyph(wm_cmd *c, int glyph, int x0, int y0, int k, uint8_t color)
{
    const art_image *img = glyph == WM_GLYPH_CLOSE ? &ART_CLOSE_BOX
                         : glyph == WM_GLYPH_MINIMIZE ? &ART_MINIMIZE_BOX
                         : glyph == WM_GLYPH_RESTORE ? &ART_RESTORE_BOX
                         : &ART_MAXIMIZE_BOX;
    wm_art_draw(c, img, x0 + (k - img->w) / 2, y0 + (k - img->h) / 2, color);
}

// Box i of the title bar (0: the rightmost) at x, its glyph in color.
static void draw_box(wm_cmd *c, int box, int x, uint8_t color)
{
    int k = wm_bar_h() - 8;   // the box's outline: k x k
    int glyph = box == BOX_CLOSE ? WM_GLYPH_CLOSE
              : box == BOX_MINIMIZE ? WM_GLYPH_MINIMIZE
              : WM_GLYPH_MAXIMIZE;
    wm_box_glyph(c, glyph, x + 4, EDGE + 4, k, color);
}

void wm_frame_draw(uint16_t id, wm_rect outer, const char *title, bool focused, int kind)
{
    const wm_theme *t = &wm_theme_now;
    uint8_t bg = focused ? t->title_focused : t->title;
    uint8_t fg = focused ? t->title_focused_text : t->title_text;
    int sh = shadow_w(), th = wm_bar_h();
    int fw = outer.w - sh, fh = outer.h - sh;   // the frame without its shadow
    if (fw < 2 * EDGE + 1 || fh < 2 * EDGE + 1)
        return;
    wm_cmd c = { 0 };
    WM_CMD(c, fc_set_target, id, FC_PART_FRAME);
    WM_CMD(c, fc_rect, 0, 0, (uint16_t)fw, (uint16_t)fh, t->edge, false);
    WM_CMD(c, fc_rect, EDGE, EDGE, (uint16_t)(fw - 2 * EDGE), (uint16_t)th, bg, true);
    WM_CMD(c, fc_rect, EDGE, (int16_t)(EDGE + th), (uint16_t)(fw - 2 * EDGE), 1, t->edge, true);
    if (t->bevel != WM_THEME_NONE) {
        WM_CMD(c, fc_line, EDGE, EDGE, (int16_t)(fw - EDGE - 1), EDGE, t->bevel);
        WM_CMD(c, fc_line, EDGE, EDGE, EDGE, (int16_t)(EDGE + th - 1), t->bevel);
    }
    if (sh > 0) {
        WM_CMD(c, fc_rect, (int16_t)sh, (int16_t)fh, (uint16_t)fw, (uint16_t)sh, t->shadow, true);
        WM_CMD(c, fc_rect, (int16_t)fw, (int16_t)sh, (uint16_t)sh, (uint16_t)fh, t->shadow, true);
        // The corners the shadow leaves: the desktop's color (not its pattern).
        WM_CMD(c, fc_rect, (int16_t)fw, 0, (uint16_t)sh, (uint16_t)sh, t->desktop, true);
        WM_CMD(c, fc_rect, 0, (int16_t)fh, (uint16_t)sh, (uint16_t)sh, t->desktop, true);
    }
    // The title, cut to the room left of the boxes (at a character's start).
    int boxes = box_count(kind);
    int font_w = wm_font_w(t->font);
    int room = (fw - boxes_w(boxes) - 2 * EDGE - 8) / font_w;
    size_t len = 0;
    for (int chars = 0; title[len] != '\0' && chars < room; chars++) {
        len++;
        while ((title[len] & 0xC0) == 0x80)
            len++;
    }
    if (len > 0)
        WM_CMD(c, fc_text, EDGE + 4, EDGE + 2, t->font, fg, FC_TRANSPARENT, title,
               (uint16_t)len);
    for (int i = 0; i < boxes; i++)
        draw_box(&c, kinds[kind].box[i], fw - EDGE - box_left(i), fg);
    wm_cmd_flush(&c);
}

static int frame_kind(const win_t *w)
{
    return w->owner_id != 0 ? WM_FRAME_DIALOG
         : w->state == WM_STATE_MAXIMIZED ? WM_FRAME_MAXIMIZED
         : w->fixed ? WM_FRAME_FIXED
         : WM_FRAME_NORMAL;
}

// The window's zone set: none (255) when it has no frame.
static uint8_t zone_set_of(const win_t *w)
{
    return frame_kind(w) == WM_FRAME_MAXIMIZED ? 255 : (uint8_t)frame_kind(w);
}

// The insets w has in its state: none for a popup and for a frameless
// (maximized) window, else the theme's frame.
static FcInsets insets_for(const win_t *w)
{
    if (w->popup || wm_state_frameless(w->state, w->unminimize))
        return (FcInsets){ 0 };
    return wm_frame_insets();
}

static void draw_frame(win_t *w)
{
    if (!w->popup && w->outer.w != 0 && w->state != WM_STATE_MINIMIZED
        && w->state != WM_STATE_MAXIMIZED)   // maximized: no frame (the bar has the buttons)
        wm_frame_draw(w->id, w->outer, w->title, w->id == wm_focus, frame_kind(w));
}

int desk_now(void)
{
    return desk_cur;
}

bool win_hidden(const win_t *w)
{
    return w->desk != desk_cur;
}

// Off screen: minimized, or on another desktop.
static bool off_screen(const win_t *w)
{
    return w->state == WM_STATE_MINIMIZED || win_hidden(w);
}

// The card's configure for w to outer, or off screen while minimized or on
// another desktop: a
// screen's width further right (at least at the screen's right edge), so
// the card's move copies none of its pixels. A move that kept a 1-pixel
// column to copy at the right edge left the card sending no more window
// events (seen 1 run in 4, 2026-12-07; the card's side not investigated).
static void card_configure(wm_cmd *c, const win_t *w, wm_rect outer)
{
    int w0 = wm_screen_now.width;
    int16_t x = !off_screen(w) ? outer.x
              : (int16_t)(outer.x > 0 ? outer.x + w0 : w0);
    WM_CMD(*c, fc_configure_window, w->id, x, outer.y, outer.w, outer.h);
}

static bool visible(void *ctx, uint16_t id)
{
    (void)ctx;
    win_t *w = win_find(id);
    return w != NULL && !off_screen(w);
}

// The focus to the most recently used visible window, or the root.
static void focus_elsewhere(wm_cmd *c)
{
    WM_CMD(*c, fc_set_focus, wm_mru_first(&mru, visible, NULL));
}

const wm_mru *wins_mru(void)
{
    return &mru;
}

void win_label(const win_t *w, char *buf, size_t size)
{
    char name[WM_TITLE_MAX + 1];
    if (w->title[0] != '\0')
        snprintf(name, sizeof name, "%s", w->title);
    else
        snprintf(name, sizeof name, "Window %u", w->id);
    bool min = w->state == WM_STATE_MINIMIZED;
    size_t room = (size < WM_MENU_LABEL_MAX + 1 ? size - 1 : WM_MENU_LABEL_MAX) - (min ? 2 : 0);
    size_t len = strlen(name);
    if (len > room) {   // cut at a character's start
        len = room;
        while (len > 0 && (name[len] & 0xC0) == 0x80)
            len--;
    }
    name[len] = '\0';
    snprintf(buf, size, min ? "[%s]" : "%s", name);
}

// ---- Modal dialogs --------------------------------------------------------------

static uint32_t births;

// The newest dialog id owns; 0: none.
static uint16_t dialog_of(void *ctx, uint16_t id)
{
    (void)ctx;
    const win_t *newest = NULL;
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {
        const win_t *d = &wm_windows[i];
        if (d->used && d->owner_id == id && (newest == NULL || d->born > newest->born))
            newest = d;
    }
    return newest != NULL ? newest->id : 0;
}

bool win_blocked(const win_t *w)
{
    return dialog_of(NULL, w->id) != 0;
}

win_t *win_top(win_t *w)
{
    win_t *top = win_find(wm_modal_top(w->id, dialog_of, NULL));
    return top != NULL ? top : w;
}

win_t *win_root(win_t *w)
{
    for (int steps = 0; steps < WM_WINDOWS_MAX && w->owner_id != 0; steps++) {
        win_t *owner = win_find(w->owner_id);
        if (owner == NULL)
            break;
        w = owner;
    }
    return w;
}

static wm_rect work_area(void);
static void popups_outside(const client_t *owner);

// WINDOW_CREATE's owner: 0 when it may own a dialog, or a negative errno.
static int check_owner(const client_t *c, const wm_msg *m, win_t **owner)
{
    uint8_t flags = m->create.flags;
    bool modal = (flags & WM_WINDOW_MODAL) != 0;
    *owner = NULL;
    if (modal && (flags & WM_WINDOW_POPUP)) {
        wm_log("client %d: WINDOW_CREATE modal and popup", c->pid);
        return -EINVAL;
    }
    if (m->create.owner == 0)
        return 0;
    win_t *o = win_find(m->create.owner);
    const char *why = !modal ? "an owner without modal (reserved)"
                    : o == NULL ? "an unknown owner"
                    : o->popup ? "a popup owner"
                    : NULL;
    if (why == NULL && o->owner != c) {
        wm_log("client %d: WINDOW_CREATE owner %u is another program's", c->pid, o->id);
        return -EPERM;
    }
    if (why != NULL) {
        wm_log("client %d: WINDOW_CREATE %s (%u)", c->pid, why, m->create.owner);
        return -EINVAL;
    }
    *owner = o;
    return 0;
}

// A dialog opens over owner: it is visible (a minimized owner is restored:
// the user must see the question), its pointer grab ends, and its
// program's popups and popup menu close.
static void block_owner(win_t *owner)
{
    if (owner->state == WM_STATE_MINIMIZED)
        win_set_state(owner, owner->unminimize);
    wm_window_gone(owner->id);
    pmenu_window_going(owner, false);
    popups_outside(owner->owner);
}

// Keep the outer rectangle's top at or below the bar's bottom.
static int16_t below_bar(int y)
{
    return (int16_t)(y < wm_bar_h() ? wm_bar_h() : y);
}

// ---- Double buffering and frame events (task 9.17f1) -------------------------

// The back buffer needs the card's memory figures: ask (the answer, FC_EV_INFO,
// comes in order after the card's other events; wins_card_info decides).
static void ask_double(win_t *w, wm_cmd *c)
{
    w->double_pending = true;
    w->double_on = false;
    WM_CMD(*c, fc_info);
}

uint32_t wins_card_info(const FcInfo *info)
{
    uint32_t avail = info->available_memory;
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {
        win_t *w = &wm_windows[i];
        if (!w->used || !w->double_pending)
            continue;
        w->double_pending = false;
        wm_rect cl = win_client(w);
        unsigned cw = cl.w != 0 ? cl.w : (unsigned)(w->outer.w > w->insets.left + w->insets.right
                                                    ? w->outer.w - w->insets.left - w->insets.right : 0);
        unsigned ch = cl.h != 0 ? cl.h : (unsigned)(w->outer.h > w->insets.top + w->insets.bottom
                                                    ? w->outer.h - w->insets.top - w->insets.bottom : 0);
        if (!wm_double_fits(avail, info->largest_free_block, cw, ch)) {
            wm_log("window %u: no room for a back buffer (%ux%u, card has %u, largest %u)",
                   w->id, cw, ch, (unsigned)avail, (unsigned)info->largest_free_block);
            wm_msg m = { .type = WM_ERROR, .id = w->id,
                         .error = { .err = ENOMEM, .msg_type = WM_WINDOW_CREATE } };
            cli_send(w->owner, &m);
            continue;
        }
        avail -= 2u * (uint32_t)(((cw + 1) / 2) * ch);   // the next window sees what is left
        wm_cmd c = { 0 };
        WM_CMD(c, fc_double_buffer, w->id, true);
        wm_cmd_flush(&c);
        w->double_on = true;
        wm_log("window %u: back buffer on (%ux%u)", w->id, cw, ch);
    }
    return avail;
}

void win_frame_shown(const FcEvent *ev)
{
    win_t *w = win_find(ev->window);
    if (w != NULL && w->frames)
        cli_card_event(w->owner, ev);
}

// A double-buffered window's client area stays at an even screen x (the
// buffer is nibble-packed: a half-byte offset would make the card shift
// every row). Moves the outer rectangle 1 pixel left (right at the screen's
// left edge) when the client part's x is odd.
static wm_rect even_x(const win_t *w, wm_rect outer)
{
    if (!w->double_wanted || ((outer.x + w->insets.left) & 1) == 0)
        return outer;
    outer.x = (int16_t)(outer.x > 0 ? outer.x - 1 : outer.x + 1);
    wm_log("window %u: moved 1 pixel to keep its client x even", w->id);
    return outer;
}

int win_create(client_t *owner, const wm_msg *m)
{
    wm_rect r = m->create.r;
    bool popup = (m->create.flags & WM_WINDOW_POPUP) != 0;
    bool modal = (m->create.flags & WM_WINDOW_MODAL) != 0;
    bool place = r.x == WM_PLACE_AUTO && r.y == WM_PLACE_AUTO;
    if ((r.w == 0) != (r.h == 0)
        || (m->create.flags
            & ~(WM_WINDOW_MOTION | WM_WINDOW_POPUP | WM_WINDOW_FIXED | WM_WINDOW_MODAL
                | WM_WINDOW_DOUBLE | WM_WINDOW_FRAMES)))
        return -EINVAL;
    if (popup && (m->create.flags & WM_WINDOW_DOUBLE))
        return -EINVAL;   // no frame, no client area to buffer
    win_t *dlg_owner;
    int err = check_owner(owner, m, &dlg_owner);
    if (err < 0)
        return err;
    if (win_count(NULL) + 1 + WM_OWN_WINDOWS >= wm_screen_now.max_windows)
        return -ENOSPC;
    win_t *w = NULL;
    for (int i = 0; i < WM_WINDOWS_MAX && w == NULL; i++) {
        if (!wm_windows[i].used)
            w = &wm_windows[i];
    }
    if (w == NULL)
        return -ENOSPC;

    FcInsets in = popup ? (FcInsets){ 0 } : wm_frame_insets();
    long ow = r.w == 0 ? 0 : (long)r.w + in.left + in.right;
    long oh = r.h == 0 ? 0 : (long)r.h + in.top + in.bottom;
    if (ow > 65535 || oh > 65535)
        return -EINVAL;
    uint16_t id = win_new_id();
    if (id == 0)
        return -ENOSPC;
    if (dlg_owner != NULL)
        block_owner(dlg_owner);
    int16_t left = (int16_t)(r.x - in.left);
    int16_t top = place ? FC_PLACE_AUTO : below_bar(r.y - in.top);
    if (modal && place && r.w != 0) {   // centered over its owner, or the work area
        wm_rect over = dlg_owner != NULL && dlg_owner->outer.w != 0 ? dlg_owner->outer
                                                                    : work_area();
        wm_rect at = wm_center_over(over, (int)ow, (int)oh, work_area());
        left = at.x;
        top = at.y;
        place = false;
    }
    *w = (win_t){ .used = true, .id = id, .owner = owner, .insets = in, .popup = popup,
                  .motion = (m->create.flags & WM_WINDOW_MOTION) != 0,
                  .fixed = (m->create.flags & WM_WINDOW_FIXED) != 0, .modal = modal,
                  .double_wanted = (m->create.flags & WM_WINDOW_DOUBLE) != 0,
                  .frames = (m->create.flags & WM_WINDOW_FRAMES) != 0,
                  .owner_id = dlg_owner != NULL ? dlg_owner->id : 0, .born = ++births,
                  .desk = dlg_owner != NULL ? dlg_owner->desk : desk_cur,
                  .pending = -1, .background = m->create.background, .stamp = ++stamps };
    strcpy(w->title, m->create.title);
    owner->last_window_ms = (uint32_t)wm_now_ms();
    // Until the card says where (FC_EV_CONFIGURED), the geometry is unknown: w 0.
    if (!place && r.w != 0) {
        w->outer = even_x(w, (wm_rect){ left, top, (uint16_t)ow, (uint16_t)oh });
        left = w->outer.x;
    }

    // A dialog of a window on another desktop is created off screen.
    FcWindow fw = { .id = id,
                    .x = place ? FC_PLACE_AUTO
                       : win_hidden(w) ? (int16_t)(left > 0 ? left + wm_screen_now.width : wm_screen_now.width)
                       : left,
                    .y = top,
                    .w = (uint16_t)ow, .h = (uint16_t)oh, .background = m->create.background,
                    .flags = (uint8_t)((popup ? FC_WINDOW_POPUP : 0)
                                       | (w->motion ? FC_WINDOW_MOTION : 0)),
                    .insets = in };
    wm_cmd c = { 0 };
    WM_CMD(c, fc_create_window, &fw);
    if (!popup && frame_kind(w) != WM_FRAME_NORMAL)   // fixed, an owned dialog
        WM_CMD(c, fc_window_zone_set, id, zone_set_of(w));
    if (!popup && !win_hidden(w)) {
        WM_CMD(c, fc_set_focus, id);
        wm_mru_front(&mru, win_root(w)->id);
    }
    if (w->frames)
        WM_CMD(c, fc_frame_events, id, true);
    if (w->double_wanted)
        ask_double(w, &c);
    wm_cmd_flush(&c);
    if (popup) {
        bar_raise();
        pmenu_raise();
    }
    bar_windows_changed();
    return id;
}

void win_announce(win_t *w)
{
    if (w->outer.w != 0)
        send_geometry(w);
}

// d is in w's chain (w owns it, directly or through its dialogs).
static bool in_chain(const win_t *w, win_t *d)
{
    for (int steps = 0; steps < WM_WINDOWS_MAX && d != NULL && d->owner_id != 0; steps++) {
        if (d->owner_id == w->id)
            return true;
        d = win_find(d->owner_id);
    }
    return false;
}

void win_destroy(win_t *w)
{
    // Its chain first, newest first (its program asked: no events).
    bool chain_focused = wm_focus != 0 && in_chain(w, win_find(wm_focus));
    for (uint16_t d; (d = dialog_of(NULL, w->id)) != 0;)
        win_destroy(win_find(d));
    uint16_t id = w->id;
    wm_mru_remove(&mru, id);
    wm_cmd c = { 0 };
    WM_CMD(c, fc_destroy_window, id);
    // The card's pick is the topmost; the WM's, the last used.
    if (id == wm_focus || chain_focused)
        focus_elsewhere(&c);
    wm_cmd_flush(&c);
    bar_menus_changing(w);
    pmenu_window_going(w, true);
    wm_menu_free(w->menu);
    *w = (win_t){ 0 };
    bar_windows_changed();
    wm_window_gone(id);
}

static void set_outer(win_t *w, wm_rect outer)
{
    wm_rect before = win_client(w);
    bool known = w->outer.w != 0;
    w->outer = outer;
    wm_rect after = win_client(w);
    if (!known || memcmp(&before, &after, sizeof before) != 0)
        send_geometry(w);
}

static void send_state(win_t *w)
{
    wm_msg m = { .type = WM_STATE, .id = w->id, .state = w->state };
    cli_send(w->owner, &m);
}

void win_configure(win_t *w, wm_rect client)
{
    wm_cmd c = { 0 };
    // Maximized: restored first (provisional). Minimized: the rectangle a
    // restore gives back, the window staying off screen. Either way the
    // frame comes back, and the client part is the requested one inside it.
    bool restored = w->state == WM_STATE_MAXIMIZED;
    if (restored)
        w->state = WM_STATE_NORMAL;
    if (w->state == WM_STATE_MINIMIZED)
        w->unminimize = WM_STATE_NORMAL;
    FcInsets want = insets_for(w);
    if (memcmp(&want, &w->insets, sizeof want) != 0) {
        w->insets = want;
        WM_CMD(c, fc_set_insets, w->id, want);
    }
    if (restored)
        WM_CMD(c, fc_window_zone_set, w->id, zone_set_of(w));
    const FcInsets *in = &w->insets;
    wm_rect outer = { (int16_t)(client.x - in->left), below_bar(client.y - in->top),
                      (uint16_t)(client.w + in->left + in->right),
                      (uint16_t)(client.h + in->top + in->bottom) };
    if (w->state == WM_STATE_NORMAL)
        outer = even_x(w, outer);
    card_configure(&c, w, outer);
    wm_cmd_flush(&c);
    set_outer(w, outer);
    if (restored) {
        draw_frame(w);
        send_state(w);
        bar_state_changed();
    }
}

void win_set_title(win_t *w, const char *title)
{
    strcpy(w->title, title);
    draw_frame(w);
}

void win_set_motion(win_t *w, bool on)
{
    w->motion = on;
    wm_cmd c = { 0 };
    WM_CMD(c, fc_motion_events, w->id, on);
    wm_cmd_flush(&c);
}

void win_configured(uint16_t id, wm_rect outer)
{
    win_t *w = win_find(id);
    if (w == NULL)
        return;
    // Unknown until now: the card has just placed a new window (a drag by hand comes later).
    bool first = w->outer.w == 0 && !w->popup && w->state == WM_STATE_NORMAL;
    wm_rect at = outer;
    if (at.y < wm_bar_h())   // placed or dragged into the bar's strip: back below it
        at.y = below_bar(at.y);
    if (first)   // moved to fit the screen; before even_x, which moves 1 pixel at most
        at = wm_fit(at, work_area());
    if (!off_screen(w) && w->state == WM_STATE_NORMAL)   // placed or dragged to an odd client x
        at = even_x(w, at);
    if (at.x != outer.x || at.y != outer.y) {
        outer = at;
        wm_cmd c = { 0 };
        WM_CMD(c, fc_configure_window, id, outer.x, outer.y, outer.w, outer.h);
        wm_cmd_flush(&c);
    }
    set_outer(w, outer);
    if (win_hidden(w) && outer.x < wm_screen_now.width) {   // placed on screen: off it again
        wm_cmd c = { 0 };
        card_configure(&c, w, outer);
        wm_cmd_flush(&c);
    }
    if (w->pending >= 0) {   // a WINDOW_STATE that came before the placement
        uint8_t state = (uint8_t)w->pending;
        w->pending = -1;
        win_set_state(w, state);
    }
}

void win_resize_requested(uint16_t id, wm_rect outer)
{
    win_t *w = win_find(id);
    if (w == NULL || w->state != WM_STATE_NORMAL)
        return;
    if (outer.y < wm_bar_h()) {   // the top edge dragged into the bar: stop at it
        int cut = wm_bar_h() - outer.y;
        int least = w->insets.top + w->insets.bottom + 1;
        outer.h = (uint16_t)(outer.h - cut > least ? outer.h - cut : least);
        outer.y = below_bar(outer.y);
    }
    outer = even_x(w, outer);
    wm_cmd c = { 0 };
    WM_CMD(c, fc_configure_window, id, outer.x, outer.y, outer.w, outer.h);
    wm_cmd_flush(&c);
    set_outer(w, outer);
}

// The close box, or the bar's close button: the program is asked to close
// the window; a blocked window activates its dialog instead. A second
// request a second later, with nothing opened since, kills the program (18.5.1).
void win_close_asked(win_t *w)
{
    if (win_blocked(w)) {   // ignored: its dialog asks first
        win_activate(w);
        return;
    }
    uint32_t now = (uint32_t)wm_now_ms();
    if (win_force_close(now, w->close_asked_ms, w->owner->last_window_ms)) {
        wm_log("force close: %s (pid %d)", w->title, w->owner->pid);
        w->close_asked_ms = 0;
        kill(w->owner->pid, SIGKILL);   // the disconnect path removes its windows
        return;
    }
    if (w->close_asked_ms == 0 || now - w->close_asked_ms >= WM_FORCE_CLOSE_MS)
        w->close_asked_ms = now != 0 ? now : 1;
    wm_msg m = { .type = WM_CLOSE_REQUESTED, .id = w->id };
    cli_send(w->owner, &m);
}

void win_frame_button(const FcEvent *ev)
{
    win_t *w = win_find(ev->window);
    if (w == NULL || ev->pressed || !ev->frame_button.inside)
        return;
    switch (ev->frame_button.button) {
    case BOX_CLOSE:
        win_close_asked(w);
        break;
    case BOX_MAXIMIZE:
        if (!w->fixed)
            win_set_state(w, w->state == WM_STATE_MAXIMIZED ? WM_STATE_NORMAL
                                                            : WM_STATE_MAXIMIZED);
        break;
    case BOX_MINIMIZE:
        win_set_state(w, WM_STATE_MINIMIZED);
        break;
    }
}

bool win_title_double_click(uint16_t id, int x, int y)
{
    win_t *w = win_find(id);
    if (w == NULL || w->popup)
        return false;
    int kind = frame_kind(w);
    if (kind == WM_FRAME_MAXIMIZED)   // no title bar: the menu bar restores it
        return false;
    if (!wm_on_title(w->outer.w, x, y, EDGE, wm_bar_h(), shadow_w(), boxes_w(box_count(kind))))
        return false;
    if (win_blocked(w))   // its dialog comes first
        win_activate(w);
    else if (kind == WM_FRAME_NORMAL)   // has the maximize box
        win_set_state(w, WM_STATE_MAXIMIZED);
    return true;
}

// FOCUS to id's program, when what it was last told changes. A minimized
// window is never told it has the focus.
static void send_focus(uint16_t id, bool in)
{
    win_t *w = win_find(id);
    if (w == NULL || w->told_focus == in || (in && off_screen(w)))
        return;
    w->told_focus = in;
    wm_msg m = { .type = WM_FOCUS, .id = id, .on = in };
    cli_send(w->owner, &m);
    draw_frame(w);
}

void win_focus_changed(uint16_t now, uint16_t previous)
{
    wm_focus = now;
    win_t *w = win_find(now);
    if (w != NULL && off_screen(w)) {
        // The card's pick (the focused window or the dialog went): not a
        // minimized window.
        wm_cmd c = { 0 };
        focus_elsewhere(&c);
        wm_cmd_flush(&c);
    } else if (w != NULL && !w->popup && win_blocked(w)) {
        // A click or drag on a blocked window, or focus_elsewhere's pick:
        // the focus goes on to its top. The owner is never told; nor is the
        // top, when it had the focus, that it lost it meanwhile.
        uint16_t top = win_top(w)->id;
        wm_cmd c = { 0 };
        WM_CMD(c, fc_set_focus, top);
        wm_cmd_flush(&c);
        win_raised(now);
        if (previous != top)
            send_focus(previous, false);
        return;
    } else if (w != NULL) {
        win_raised(now);
        if (!w->popup)
            wm_mru_front(&mru, win_root(w)->id);
    }
    send_focus(previous, false);
    send_focus(now, true);
    bar_focus_changed();
}

// ---- States ---------------------------------------------------------------

static wm_rect work_area(void)
{
    return wm_work_area(wm_screen_now.width, wm_screen_now.height, wm_bar_h());
}

// A press outside the owner's popups, as far as they know: they close.
static void popups_outside(const client_t *owner)
{
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {
        win_t *p = &wm_windows[i];
        if (p->used && p->popup && p->owner == owner) {
            wm_msg m = { .type = WM_POPUP_OUTSIDE, .id = p->id };
            cli_send(p->owner, &m);
        }
    }
}

void win_set_state(win_t *w, uint8_t state)
{
    uint8_t old = w->state;
    if (w->popup || state == old)
        return;
    wm_rect before = win_client(w);
    switch (state) {
    case WM_STATE_MINIMIZED:
        w->unminimize = old;   // the rectangle stays: it's where it comes back
        break;
    case WM_STATE_MAXIMIZED:
        if (old == WM_STATE_NORMAL || w->unminimize == WM_STATE_NORMAL)
            w->normal = w->outer;
        w->outer = work_area();
        break;
    case WM_STATE_NORMAL:
        if (old == WM_STATE_MAXIMIZED || w->unminimize == WM_STATE_MAXIMIZED)
            w->outer = w->normal;
        break;
    }
    w->state = state;
    wm_cmd c = { 0 };
    FcInsets want = insets_for(w);   // before the configure: it sizes the client part
    if (memcmp(&want, &w->insets, sizeof want) != 0) {
        w->insets = want;
        WM_CMD(c, fc_set_insets, w->id, want);
    }
    WM_CMD(c, fc_window_zone_set, w->id, zone_set_of(w));
    card_configure(&c, w, w->outer);
    if (state == WM_STATE_MINIMIZED) {
        if (w->owner_id == 0)
            wm_mru_back(&mru, w->id);
        if (w->id == wm_focus)
            focus_elsewhere(&c);
    } else if (old == WM_STATE_MINIMIZED && !win_hidden(w)) {
        WM_CMD(c, fc_set_focus, w->id);   // raised and focused; its Exposes follow
    }
    wm_cmd_flush(&c);
    wm_debug("window %u: state %u -> %u", w->id, old, state);
    if (state == WM_STATE_MINIMIZED) {
        pmenu_window_going(w, false);
        popups_outside(w->owner);
        wm_window_gone(w->id);   // a pointer grab on it ends
    }
    wm_rect after = win_client(w);
    if (memcmp(&before, &after, sizeof before) != 0)
        send_geometry(w);
    draw_frame(w);   // a frame again, or none
    bar_state_changed();   // the bar's buttons come and go
    send_state(w);
    // Its chain follows a minimize and the restore from it (not maximize
    // and restore between normal and maximized: dialogs stay where they are).
    bool follow = state == WM_STATE_MINIMIZED || old == WM_STATE_MINIMIZED;
    for (int i = 0; follow && i < WM_WINDOWS_MAX; i++) {
        win_t *d = &wm_windows[i];
        if (d->used && d->owner_id == w->id && (d->state == WM_STATE_MINIMIZED) != (state == WM_STATE_MINIMIZED))
            win_set_state(d, state == WM_STATE_MINIMIZED ? WM_STATE_MINIMIZED : d->unminimize);
    }
}

void win_request_state(win_t *w, uint8_t state)
{
    if (w->outer.w == 0)   // not placed yet: when the card says where
        w->pending = (int8_t)state;
    else
        win_set_state(w, state);
}

void win_activate(win_t *w)
{
    if (win_hidden(w))
        desk_switch(w->desk);
    if (w->state == WM_STATE_MINIMIZED)
        win_set_state(w, w->unminimize);   // focuses it, and restores its chain
    wm_cmd c = { 0 };
    WM_CMD(c, fc_set_focus, win_top(w)->id);
    wm_cmd_flush(&c);
}

void win_frame_exposed(uint16_t id)
{
    win_t *w = win_find(id);
    if (w != NULL)
        draw_frame(w);
}

void win_raised(uint16_t id)
{
    win_t *w = win_find(id);
    if (w != NULL)
        w->stamp = ++stamps;
}

void wins_theme_changed(void)
{
    wm_cmd c = { 0 };
    define_zones(&c);
    wm_cmd_flush(&c);
    desktop_setup();
    FcInsets in = wm_frame_insets();
    FcInsets was = frame_before.top != 0 ? frame_before : in;
    frame_before = in;
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {
        win_t *w = &wm_windows[i];
        if (!w->used)
            continue;
        if (w->outer.w == 0)   // not placed yet: the card's "configured" comes later
            continue;
        // Same client part, a new frame around it (and below the bar);
        // maximized windows fill the new work area. The frame's Exposes
        // redraw it.
        FcInsets old = w->insets;
        wm_rect client = win_client(w), outer = w->outer;
        if (!w->popup)
            w->insets = insets_for(w);
        if (!w->popup && wm_state_frameless(w->state, w->unminimize)) {
            w->normal = wm_reframe(w->normal, was, in, wm_bar_h());   // the restore rectangle is framed
            w->outer = work_area();
        } else {
            w->outer = wm_reframe(w->outer, old, w->insets, wm_bar_h());
        }
        bool reinset = memcmp(&old, &w->insets, sizeof old) != 0;
        if (!reinset && memcmp(&outer, &w->outer, sizeof outer) == 0) {
            draw_frame(w);
            continue;
        }
        if (reinset)
            WM_CMD(c, fc_set_insets, w->id, w->insets);
        card_configure(&c, w, w->outer);
        wm_cmd_flush(&c);
        wm_rect after = win_client(w);
        if (memcmp(&client, &after, sizeof client) != 0)
            send_geometry(w);
    }
}

void wins_motion_all(bool on)
{
    wm_cmd c = { 0 };
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {
        win_t *w = &wm_windows[i];
        if (w->used) {
            WM_CMD(c, fc_motion_events, w->id, on || w->motion);
            if (c.n > sizeof c.b - 16)
                wm_cmd_flush(&c);
        }
    }
    wm_cmd_flush(&c);
}

// Stacking order to recreate in: normal windows under popups, each layer
// bottom first.
static bool below(const win_t *a, const win_t *b)
{
    if (a->popup != b->popup)
        return !a->popup;
    return a->stamp < b->stamp;
}

// The screen changed size (wm_screen_now is the new one): maximized windows
// fill the new work area, the others move in when they stick out (a bigger
// screen leaves them where they are). Before wins_recreate, which creates
// the windows from these rectangles; the programs hear of what changed.
void wins_screen_changed(void)
{
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {
        win_t *w = &wm_windows[i];
        if (!w->used || w->outer.w == 0)
            continue;
        wm_rect before = win_client(w);
        int sw = wm_screen_now.width, sh = wm_screen_now.height;
        if (!w->popup && wm_state_frameless(w->state, w->unminimize)) {
            w->normal = wm_aspect_refit(w->normal, sw, sh);
            w->outer = work_area();
        } else {
            w->outer = wm_aspect_refit(w->outer, sw, sh);
        }
        wm_rect after = win_client(w);
        if (memcmp(&before, &after, sizeof before) != 0)
            send_geometry(w);
    }
}

void wins_recreate(void)
{
    wm_cmd c = { 0 };
    wins_setup(&c);
    wm_cmd_flush(&c);

    win_t *order[WM_WINDOWS_MAX];
    int n = 0;
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {
        if (wm_windows[i].used)
            order[n++] = &wm_windows[i];
    }
    for (int i = 1; i < n; i++) {   // insertion sort: a few dozen at most
        win_t *w = order[i];
        int j = i;
        for (; j > 0 && below(w, order[j - 1]); j--)
            order[j] = order[j - 1];
        order[j] = w;
    }
    for (int i = 0; i < n; i++) {
        win_t *w = order[i];
        bool known = w->outer.w != 0;
        bool off = off_screen(w);   // stays off screen
        FcWindow fw = { .id = w->id,
                        .x = !known ? FC_PLACE_AUTO
                           : off ? (int16_t)wm_screen_now.width
                           : w->outer.x,
                        .y = known ? w->outer.y : FC_PLACE_AUTO,
                        .w = w->outer.w, .h = w->outer.h,
                        .background = w->background,
                        .flags = (uint8_t)((w->popup ? FC_WINDOW_POPUP : 0)
                                           | (w->motion ? FC_WINDOW_MOTION : 0)),
                        .insets = w->insets };
        WM_CMD(c, fc_create_window, &fw);
        if (!w->popup && frame_kind(w) != WM_FRAME_NORMAL)   // fixed, maximized
            WM_CMD(c, fc_window_zone_set, w->id, zone_set_of(w));
        if (w->frames)
            WM_CMD(c, fc_frame_events, w->id, true);
        if (w->double_wanted) {
            ask_double(w, &c);
        }
        wm_cmd_flush(&c);
    }
    if (visible(NULL, wm_focus)) {
        WM_CMD(c, fc_set_focus, wm_focus);
        wm_cmd_flush(&c);
    }
}

// ---- Virtual desktops (task 9.14a) ------------------------------------------

// Put every placed window where it belongs after a desktop change: on
// screen or off it. Only the windows in the set are touched.
static void desks_place(wm_cmd *c, const win_t *only_chain_of)
{
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {
        const win_t *w = &wm_windows[i];
        if (!w->used || w->outer.w == 0)
            continue;
        if (only_chain_of != NULL && win_root((win_t *)w) != only_chain_of)
            continue;
        card_configure(c, w, w->outer);
        if (c->n > sizeof c->b - 64)
            wm_cmd_flush(c);
    }
}

void desk_switch(int n)
{
    if (n < 0 || n >= WM_DESKS || n == desk_cur)
        return;
    switcher_close();
    pmenu_close();
    bar_close();
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {   // a client's popups close with their desktop
        win_t *p = &wm_windows[i];
        if (p->used && p->popup && p->desk == desk_cur) {
            wm_msg m = { .type = WM_POPUP_OUTSIDE, .id = p->id };
            cli_send(p->owner, &m);
        }
    }
    wm_debug("desktop %d", n + 1);
    desk_cur = (uint8_t)n;
    wm_cmd c = { 0 };
    desks_place(&c, NULL);
    focus_elsewhere(&c);
    wm_cmd_flush(&c);
    bar_desks_changed();
}

void desk_move(win_t *w, int n)
{
    if (w == NULL || n < 0 || n >= WM_DESKS || n == w->desk)
        return;
    win_t *root = win_root(w);
    bool had_focus = wm_focus != 0 && win_find(wm_focus) != NULL
                     && win_root(win_find(wm_focus)) == root;
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {
        win_t *d = &wm_windows[i];
        if (d->used && win_root(d) == root)
            d->desk = (uint8_t)n;
    }
    wm_debug("window %u moved to desktop %d", root->id, n + 1);
    wm_cmd c = { 0 };
    desks_place(&c, root);
    if (had_focus)
        focus_elsewhere(&c);
    wm_cmd_flush(&c);
}
