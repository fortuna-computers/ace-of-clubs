// The WM's input rules (wm_route.h).
#include "wm_route.h"

#include <string.h>

// ---- Motion merging ---------------------------------------------------

bool wm_motion_offer(wm_motion_hold *h, const FcEvent *ev, int fill)
{
    if (!h->held && fill < WM_MERGE_AT)
        return true;
    FcEvent merged = *ev;   // the newest window, part, position and buttons
    if (h->held) {
        merged.mouse_motion.dx = (int16_t)(merged.mouse_motion.dx + h->ev.mouse_motion.dx);
        merged.mouse_motion.dy = (int16_t)(merged.mouse_motion.dy + h->ev.mouse_motion.dy);
        h->merged++;
    }
    h->ev = merged;
    h->held = true;
    return false;
}

bool wm_motion_take(wm_motion_hold *h, FcEvent *out)
{
    if (!h->held)
        return false;
    *out = h->ev;
    h->held = false;
    return true;
}

// ---- Pointer grab -----------------------------------------------------

static bool is_button(uint8_t b)
{
    return b <= FC_BUTTON_MIDDLE;   // the wheel has no release
}

// ev's position moved into the grab window's client coordinates. false:
// either window is unknown.
static bool convert(const wm_grab *g, FcEvent *ev, wm_origin_fn origin, void *ctx)
{
    int px, py, gx, gy;
    if (!origin(ctx, ev->window, ev->part, &px, &py)
        || !origin(ctx, g->window, FC_PART_CLIENT, &gx, &gy))
        return false;
    int16_t *x = ev->type == FC_EV_MOUSE_BUTTON ? &ev->mouse_button.x : &ev->mouse_motion.x;
    int16_t *y = ev->type == FC_EV_MOUSE_BUTTON ? &ev->mouse_button.y : &ev->mouse_motion.y;
    *x = (int16_t)(*x + px - gx);
    *y = (int16_t)(*y + py - gy);
    ev->window = g->window;
    ev->part = FC_PART_CLIENT;
    return true;
}

int wm_grab_route(wm_grab *g, const FcEvent *ev, wm_origin_fn origin, void *ctx, FcEvent *out)
{
    *out = *ev;
    bool button = ev->type == FC_EV_MOUSE_BUTTON;
    if (!g->active) {
        if (ev->part != FC_PART_CLIENT || ev->window == 0)
            return 0;
        if (button && ev->pressed && is_button(ev->mouse_button.button)) {
            *g = (wm_grab){ .active = true, .window = ev->window,
                            .buttons = (uint8_t)(1 << ev->mouse_button.button) };
            return WM_ROUTE_DELIVER | WM_ROUTE_STARTED;
        }
        return WM_ROUTE_DELIVER;
    }

    int r = convert(g, out, origin, ctx) ? WM_ROUTE_DELIVER : 0;
    if (button && is_button(ev->mouse_button.button)) {
        uint8_t bit = (uint8_t)(1 << ev->mouse_button.button);
        g->buttons = ev->pressed ? g->buttons | bit : g->buttons & ~bit;
    } else if (!button) {
        g->buttons = ev->mouse_motion.buttons & 0x07;
    }
    if (g->buttons == 0) {
        g->active = false;
        r |= WM_ROUTE_ENDED;
    }
    return r;
}

bool wm_grab_window_gone(wm_grab *g, uint16_t window)
{
    if (!g->active || g->window != window)
        return false;
    *g = (wm_grab){ 0 };
    return true;
}

// ---- Escape keys ------------------------------------------------------

#define MOD_CTRL 0x02
#define MOD_ALT 0x04

wm_key_action wm_keys_filter(wm_keys *k, const FcEvent *ev)
{
    uint8_t hid = ev->key.hid;
    if (!ev->pressed) {
        for (int i = 0; i < k->n; i++) {
            if (k->kept[i] == hid) {
                k->kept[i] = k->kept[--k->n];
                return WM_KEY_SWALLOW;
            }
        }
        return WM_KEY_FORWARD;
    }
    if ((ev->modifiers & (MOD_CTRL | MOD_ALT)) != (MOD_CTRL | MOD_ALT))
        return WM_KEY_FORWARD;
    wm_key_action a = hid == WM_HID_BACKSPACE ? WM_KEY_QUIT
                    : hid == WM_HID_W ? WM_KEY_DISCONNECT
                    : WM_KEY_FORWARD;
    if (a != WM_KEY_FORWARD)
        wm_keys_keep(k, hid);
    return a;
}

void wm_keys_keep(wm_keys *k, uint8_t hid)
{
    bool known = false;
    for (int i = 0; i < k->n; i++)
        known |= k->kept[i] == hid;   // a repeat
    if (!known && k->n < (int)sizeof k->kept)
        k->kept[k->n++] = hid;
}

// ---- Key repeat -------------------------------------------------------------

#define HID_CAPS_LOCK 0x39
#define HID_SCROLL_LOCK 0x47
#define HID_NUM_LOCK 0x53

static bool no_repeat(uint8_t hid)
{
    return (hid >= 0xE0 && hid <= 0xE7) || hid == HID_CAPS_LOCK
        || hid == HID_SCROLL_LOCK || hid == HID_NUM_LOCK;
}

void wm_repeat_event(wm_repeat *r, const FcEvent *ev, long now)
{
    uint8_t hid = ev->key.hid;
    if (!ev->pressed) {
        if (r->active && (hid == r->ev.key.hid || no_repeat(hid)))
            r->active = false;
        return;
    }
    if (r->active && hid == r->ev.key.hid)
        return;   // our own repeat
    r->active = !no_repeat(hid);
    if (r->active) {
        r->ev = *ev;
        r->next = now + WM_REPEAT_DELAY_MS;
    }
}

void wm_repeat_stop(wm_repeat *r)
{
    r->active = false;
}

int wm_repeat_timeout(const wm_repeat *r, long now)
{
    if (!r->active)
        return -1;
    return r->next > now ? (int)(r->next - now) : 0;
}

bool wm_repeat_due(wm_repeat *r, long now, FcEvent *out)
{
    if (!r->active || now < r->next)
        return false;
    r->next = now + WM_REPEAT_PERIOD_MS;   // late: one repeat, no burst
    *out = r->ev;
    return true;
}
