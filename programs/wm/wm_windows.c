// The window table, frames, the desktop and the card's window commands
// (wm.h).
//
// A normal window gets a frame drawn from the theme (wm_theme.h): an edge
// line around it, a title bar as tall as the bar with the title and a close
// box (button zone 0) on its right, a line under it, and a drop shadow on
// the right and bottom inside the window's rectangle. Zone set 0, which the
// card gives every new normal window, moves the window by its title bar and
// resizes it by its edges and corners. Popups have no frame. Clients see
// only client parts: GEOMETRY and their requests are in client coordinates
// on screen; the table keeps the card's outer rectangles. No window goes
// above the bar's bottom (the strip is the bar's).
#include "wm.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#define EDGE 1
#define TILE 64                    // the desktop tile's side (a multiple of the patterns')

win_t wm_windows[WM_WINDOWS_MAX];
uint16_t wm_focus;

static wm_ids ids;
static uint32_t stamps;
static int tile_slot = -1;         // the desktop tile's image slot

int wm_bar_h(void)
{
    return wm_theme_bar_h(&wm_theme_now);
}

static int title_h(void)
{
    return wm_theme_bar_h(&wm_theme_now);
}

static int shadow_w(void)
{
    return wm_theme_shadow_w(&wm_theme_now);
}

FcInsets wm_frame_insets(void)
{
    int s = shadow_w();
    return (FcInsets){ .top = (uint16_t)(EDGE + title_h() + 1), .left = EDGE,
                       .bottom = (uint16_t)(EDGE + s), .right = (uint16_t)(EDGE + s) };
}

// Zone set 0, from the theme: first match wins, so the close box and the
// corners come before the title bar and the edges. The shadow (s) is no
// zone.
static void define_zones(wm_cmd *c)
{
    int16_t s = (int16_t)shadow_w(), t = (int16_t)title_h(), close = t;
    const FcZone zones[] = {
        { -close - EDGE - s, EDGE, -EDGE - s, EDGE + t, FC_ZONE_BUTTON(0) },
        { 0, 0, 6, 6, FC_ZONE_RESIZE_TOP_LEFT },
        { -6 - s, 0, -s, 6, FC_ZONE_RESIZE_TOP_RIGHT },
        { 0, -6 - s, 6, -s, FC_ZONE_RESIZE_BOTTOM_LEFT },
        { -6 - s, -6 - s, -s, -s, FC_ZONE_RESIZE_BOTTOM_RIGHT },
        { 0, 0, -s, EDGE, FC_ZONE_RESIZE_TOP },
        { 0, -EDGE - s, -s, -s, FC_ZONE_RESIZE_BOTTOM },
        { 0, 0, EDGE, -s, FC_ZONE_RESIZE_LEFT },
        { -EDGE - s, 0, -s, -s, FC_ZONE_RESIZE_RIGHT },
        { EDGE, EDGE, -close - EDGE - s, EDGE + t, FC_ZONE_MOVE },
    };
    WM_CMD(*c, fc_define_zone_set, 0, zones, sizeof zones / sizeof zones[0]);
}

void wins_setup(wm_cmd *c)
{
    WM_CMD(*c, fc_mode_switch, FC_MODE_GUI, FC_RESOLUTION_640X480);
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
static void paint_desktop(int x, int y, int w, int h)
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

void desktop_setup(void)
{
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
    return win_find(id) != NULL || bar_owns(id) || dialog_owns(id);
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

void wm_frame_draw(uint16_t id, wm_rect outer, const char *title, bool focused)
{
    const wm_theme *t = &wm_theme_now;
    uint8_t bg = focused ? t->title_focused : t->title;
    uint8_t fg = focused ? t->title_focused_text : t->title_text;
    int sh = shadow_w(), th = title_h();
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
    // The title, cut to the room left of the close box (at a character's start).
    int font_w = wm_font_w(t->font);
    int room = (fw - th - 2 * EDGE - 8) / font_w;
    size_t len = 0;
    for (int chars = 0; title[len] != '\0' && chars < room; chars++) {
        len++;
        while ((title[len] & 0xC0) == 0x80)
            len++;
    }
    if (len > 0)
        WM_CMD(c, fc_text, EDGE + 4, EDGE + 2, t->font, fg, FC_TRANSPARENT, title,
               (uint16_t)len);
    WM_CMD(c, fc_rect, (int16_t)(fw - EDGE - th + 4), EDGE + 4, (uint16_t)(th - 8),
           (uint16_t)(th - 8), fg, false);
    wm_cmd_flush(&c);
}

static void draw_frame(win_t *w)
{
    if (!w->popup && w->outer.w != 0)
        wm_frame_draw(w->id, w->outer, w->title, w->id == wm_focus);
}

// Keep the outer rectangle's top at or below the bar's bottom.
static int16_t below_bar(int y)
{
    return (int16_t)(y < wm_bar_h() ? wm_bar_h() : y);
}

int win_create(client_t *owner, const wm_msg *m)
{
    wm_rect r = m->create.r;
    bool popup = (m->create.flags & WM_WINDOW_POPUP) != 0;
    bool place = r.x == WM_PLACE_AUTO && r.y == WM_PLACE_AUTO;
    if ((r.w == 0) != (r.h == 0) || (m->create.flags & ~(WM_WINDOW_MOTION | WM_WINDOW_POPUP)))
        return -EINVAL;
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
    int16_t top = place ? FC_PLACE_AUTO : below_bar(r.y - in.top);
    *w = (win_t){ .used = true, .id = id, .owner = owner, .insets = in, .popup = popup,
                  .motion = (m->create.flags & WM_WINDOW_MOTION) != 0,
                  .background = m->create.background, .stamp = ++stamps };
    strcpy(w->title, m->create.title);
    // Until the card says where (FC_EV_CONFIGURED), the geometry is unknown: w 0.
    if (!place && r.w != 0)
        w->outer = (wm_rect){ (int16_t)(r.x - in.left), top, (uint16_t)ow, (uint16_t)oh };

    FcWindow fw = { .id = id,
                    .x = place ? FC_PLACE_AUTO : (int16_t)(r.x - in.left),
                    .y = top,
                    .w = (uint16_t)ow, .h = (uint16_t)oh, .background = m->create.background,
                    .flags = (uint8_t)((popup ? FC_WINDOW_POPUP : 0)
                                       | (w->motion ? FC_WINDOW_MOTION : 0)),
                    .insets = in };
    wm_cmd c = { 0 };
    WM_CMD(c, fc_create_window, &fw);
    if (!popup)
        WM_CMD(c, fc_set_focus, id);
    wm_cmd_flush(&c);
    if (popup)
        bar_raise();
    return id;
}

void win_announce(win_t *w)
{
    if (w->outer.w != 0)
        send_geometry(w);
}

void win_destroy(win_t *w)
{
    wm_cmd c = { 0 };
    WM_CMD(c, fc_destroy_window, w->id);
    wm_cmd_flush(&c);
    uint16_t id = w->id;
    bar_menus_changing(w);
    wm_menu_free(w->menu);
    *w = (win_t){ 0 };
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

void win_configure(win_t *w, wm_rect client)
{
    const FcInsets *in = &w->insets;
    wm_rect outer = { (int16_t)(client.x - in->left), below_bar(client.y - in->top),
                      (uint16_t)(client.w + in->left + in->right),
                      (uint16_t)(client.h + in->top + in->bottom) };
    wm_cmd c = { 0 };
    WM_CMD(c, fc_configure_window, w->id, outer.x, outer.y, outer.w, outer.h);
    wm_cmd_flush(&c);
    set_outer(w, outer);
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
    if (outer.y < wm_bar_h()) {   // placed or dragged into the bar's strip: back below it
        outer.y = below_bar(outer.y);
        wm_cmd c = { 0 };
        WM_CMD(c, fc_configure_window, id, outer.x, outer.y, outer.w, outer.h);
        wm_cmd_flush(&c);
    }
    set_outer(w, outer);
}

void win_resize_requested(uint16_t id, wm_rect outer)
{
    win_t *w = win_find(id);
    if (w == NULL)
        return;
    if (outer.y < wm_bar_h()) {   // the top edge dragged into the bar: stop at it
        int cut = wm_bar_h() - outer.y;
        int least = w->insets.top + w->insets.bottom + 1;
        outer.h = (uint16_t)(outer.h - cut > least ? outer.h - cut : least);
        outer.y = below_bar(outer.y);
    }
    wm_cmd c = { 0 };
    WM_CMD(c, fc_configure_window, id, outer.x, outer.y, outer.w, outer.h);
    wm_cmd_flush(&c);
    set_outer(w, outer);
}

void win_frame_button(const FcEvent *ev)
{
    win_t *w = win_find(ev->window);
    if (w == NULL || ev->frame_button.button != 0 || ev->pressed || !ev->frame_button.inside)
        return;
    wm_msg m = { .type = WM_CLOSE_REQUESTED, .id = w->id };
    cli_send(w->owner, &m);
}

static void send_focus(uint16_t id, bool in)
{
    win_t *w = win_find(id);
    if (w == NULL)
        return;
    wm_msg m = { .type = WM_FOCUS, .id = id, .on = in };
    cli_send(w->owner, &m);
    draw_frame(w);
}

void win_focus_changed(uint16_t now, uint16_t previous)
{
    wm_focus = now;
    win_raised(now);
    send_focus(previous, false);
    send_focus(now, true);
    bar_focus_changed();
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
    for (int i = 0; i < WM_WINDOWS_MAX; i++) {
        win_t *w = &wm_windows[i];
        if (!w->used)
            continue;
        if (w->outer.w == 0)   // not placed yet: the card's "configured" comes later
            continue;
        bool same = w->popup || memcmp(&in, &w->insets, sizeof in) == 0;
        if (same && w->outer.y >= wm_bar_h()) {
            draw_frame(w);
            continue;
        }
        // Same client part, a new frame around it (and below the bar). The
        // frame's Exposes redraw it.
        wm_rect client = win_client(w);
        if (!w->popup)
            w->insets = in;
        wm_rect outer = { (int16_t)(client.x - w->insets.left),
                          below_bar(client.y - w->insets.top),
                          (uint16_t)(client.w + w->insets.left + w->insets.right),
                          (uint16_t)(client.h + w->insets.top + w->insets.bottom) };
        if (!w->popup)
            WM_CMD(c, fc_set_insets, w->id, in);
        WM_CMD(c, fc_configure_window, w->id, outer.x, outer.y, outer.w, outer.h);
        wm_cmd_flush(&c);
        w->outer = outer;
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
        FcWindow fw = { .id = w->id,
                        .x = known ? w->outer.x : FC_PLACE_AUTO,
                        .y = known ? w->outer.y : FC_PLACE_AUTO,
                        .w = w->outer.w, .h = w->outer.h,
                        .background = w->background,
                        .flags = (uint8_t)((w->popup ? FC_WINDOW_POPUP : 0)
                                           | (w->motion ? FC_WINDOW_MOTION : 0)),
                        .insets = w->insets };
        WM_CMD(c, fc_create_window, &fw);
        wm_cmd_flush(&c);
    }
    if (win_find(wm_focus) != NULL) {
        WM_CMD(c, fc_set_focus, wm_focus);
        wm_cmd_flush(&c);
    }
}
