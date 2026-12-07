// The window table, frames and the card's window commands (wm.h).
//
// A normal window gets a frame: a 1-pixel border and a title bar one font
// line high, with a close box (button zone 0) on its right. Zone set 0,
// which the card gives every new normal window, moves the window by its
// title bar and resizes it by its edges and corners. Popups have no frame.
// Clients see only client parts: GEOMETRY and their requests are in client
// coordinates on screen; the table keeps the card's outer rectangles.
#include "wm.h"

#include <errno.h>
#include <string.h>

#define BORDER 1
#define TITLE_H 16
#define CLOSE_W 16                 // the close box's zone, at the title bar's right
#define DESKTOP_COLOR 3
#define BORDER_COLOR 0
#define TITLE_BG_FOCUSED 1
#define TITLE_FG_FOCUSED 15
#define TITLE_BG 8
#define TITLE_FG 7
#define FONT_W 7                   // FC_FONT_FORTUNA, 7x14

win_t wm_windows[WM_WINDOWS_MAX];
uint16_t wm_focus;

static wm_ids ids;
static uint32_t stamps;

static const FcInsets frame_insets = { .top = BORDER + TITLE_H, .left = BORDER,
                                       .bottom = BORDER, .right = BORDER };

// Zone set 0: first match wins, so the close box and the corners come
// before the title bar and the edges.
static const FcZone frame_zones[] = {
    { -CLOSE_W - BORDER, BORDER, -BORDER, BORDER + TITLE_H, FC_ZONE_BUTTON(0) },
    { 0, 0, 6, 6, FC_ZONE_RESIZE_TOP_LEFT },
    { -6, 0, 0, 6, FC_ZONE_RESIZE_TOP_RIGHT },
    { 0, -6, 6, 0, FC_ZONE_RESIZE_BOTTOM_LEFT },
    { -6, -6, 0, 0, FC_ZONE_RESIZE_BOTTOM_RIGHT },
    { 0, 0, 0, BORDER, FC_ZONE_RESIZE_TOP },
    { 0, -BORDER, 0, 0, FC_ZONE_RESIZE_BOTTOM },
    { 0, 0, BORDER, 0, FC_ZONE_RESIZE_LEFT },
    { -BORDER, 0, 0, 0, FC_ZONE_RESIZE_RIGHT },
    { BORDER, BORDER, -CLOSE_W - BORDER, BORDER + TITLE_H, FC_ZONE_MOVE },
};

void wins_setup(wm_cmd *c)
{
    WM_CMD(*c, fc_mode_switch, FC_MODE_GUI, FC_RESOLUTION_640X480);
    WM_CMD(*c, fc_set_background, 0, DESKTOP_COLOR);
    WM_CMD(*c, fc_set_target, 0, FC_PART_CLIENT);
    WM_CMD(*c, fc_clear, DESKTOP_COLOR);
    WM_CMD(*c, fc_define_zone_set, 0, frame_zones, sizeof frame_zones / sizeof frame_zones[0]);
}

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
    return win_find(id) != NULL;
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

static void draw_frame(win_t *w)
{
    if (w->popup || w->outer.w == 0)
        return;
    bool focused = w->id == wm_focus;
    uint8_t bg = focused ? TITLE_BG_FOCUSED : TITLE_BG;
    uint8_t fg = focused ? TITLE_FG_FOCUSED : TITLE_FG;
    int width = w->outer.w;
    wm_cmd c = { 0 };
    WM_CMD(c, fc_set_target, w->id, FC_PART_FRAME);
    WM_CMD(c, fc_rect, 0, 0, w->outer.w, w->outer.h, BORDER_COLOR, true);
    WM_CMD(c, fc_rect, BORDER, BORDER, (uint16_t)(width - 2 * BORDER), TITLE_H, bg, true);
    // The title, cut to the room left of the close box (at a character's start).
    int room = (width - CLOSE_W - 3 * BORDER - 3) / FONT_W;
    size_t len = 0;
    for (int chars = 0; w->title[len] != '\0' && chars < room; chars++) {
        len++;
        while ((w->title[len] & 0xC0) == 0x80)
            len++;
    }
    if (len > 0)
        WM_CMD(c, fc_text, BORDER + 3, BORDER + 1, FC_FONT_FORTUNA, fg, FC_TRANSPARENT,
               w->title, (uint16_t)len);
    WM_CMD(c, fc_rect, (int16_t)(width - BORDER - CLOSE_W + 3), BORDER + 3, CLOSE_W - 6,
           TITLE_H - 6, fg, false);
    wm_cmd_flush(&c);
}

int win_create(client_t *owner, const wm_msg *m)
{
    wm_rect r = m->create.r;
    bool popup = (m->create.flags & WM_WINDOW_POPUP) != 0;
    bool place = r.x == WM_PLACE_AUTO && r.y == WM_PLACE_AUTO;
    if ((r.w == 0) != (r.h == 0) || (m->create.flags & ~(WM_WINDOW_MOTION | WM_WINDOW_POPUP)))
        return -EINVAL;
    if (win_count(NULL) + 1 >= wm_screen_now.max_windows)
        return -ENOSPC;
    win_t *w = NULL;
    for (int i = 0; i < WM_WINDOWS_MAX && w == NULL; i++) {
        if (!wm_windows[i].used)
            w = &wm_windows[i];
    }
    if (w == NULL)
        return -ENOSPC;

    FcInsets in = popup ? (FcInsets){ 0 } : frame_insets;
    long ow = r.w == 0 ? 0 : (long)r.w + in.left + in.right;
    long oh = r.h == 0 ? 0 : (long)r.h + in.top + in.bottom;
    if (ow > 65535 || oh > 65535)
        return -EINVAL;
    uint16_t id = wm_ids_next(&ids, id_used, NULL);
    if (id == 0)
        return -ENOSPC;
    *w = (win_t){ .used = true, .id = id, .owner = owner, .insets = in, .popup = popup,
                  .motion = (m->create.flags & WM_WINDOW_MOTION) != 0,
                  .background = m->create.background, .stamp = ++stamps };
    strcpy(w->title, m->create.title);
    // Until the card says where (FC_EV_CONFIGURED), the geometry is unknown: w 0.
    if (!place && r.w != 0)
        w->outer = (wm_rect){ (int16_t)(r.x - in.left), (int16_t)(r.y - in.top),
                              (uint16_t)ow, (uint16_t)oh };

    FcWindow fw = { .id = id,
                    .x = place ? FC_PLACE_AUTO : (int16_t)(r.x - in.left),
                    .y = place ? FC_PLACE_AUTO : (int16_t)(r.y - in.top),
                    .w = (uint16_t)ow, .h = (uint16_t)oh, .background = m->create.background,
                    .flags = (uint8_t)((popup ? FC_WINDOW_POPUP : 0)
                                       | (w->motion ? FC_WINDOW_MOTION : 0)),
                    .insets = in };
    wm_cmd c = { 0 };
    WM_CMD(c, fc_create_window, &fw);
    if (!popup)
        WM_CMD(c, fc_set_focus, id);
    wm_cmd_flush(&c);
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
    wm_rect outer = { (int16_t)(client.x - in->left), (int16_t)(client.y - in->top),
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
    if (w != NULL)
        set_outer(w, outer);
}

void win_resize_requested(uint16_t id, wm_rect outer)
{
    win_t *w = win_find(id);
    if (w == NULL)
        return;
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
