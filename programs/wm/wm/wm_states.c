// Window states' rules (wm_states.h).
#include "wm_states.h"

#include <string.h>

#include "wm_menu.h"

// ---- Most recently used -------------------------------------------------

void wm_mru_remove(wm_mru *m, uint16_t id)
{
    for (int i = 0; i < m->n; i++) {
        if (m->ids[i] == id) {
            memmove(&m->ids[i], &m->ids[i + 1], (size_t)(m->n - i - 1) * sizeof m->ids[0]);
            m->n--;
            return;
        }
    }
}

void wm_mru_front(wm_mru *m, uint16_t id)
{
    wm_mru_remove(m, id);
    if (m->n == WM_MRU_MAX)
        m->n--;   // can't happen: the table is as big
    memmove(&m->ids[1], &m->ids[0], (size_t)m->n * sizeof m->ids[0]);
    m->ids[0] = id;
    m->n++;
}

void wm_mru_back(wm_mru *m, uint16_t id)
{
    wm_mru_remove(m, id);
    if (m->n < WM_MRU_MAX)
        m->ids[m->n++] = id;
}

uint16_t wm_mru_first(const wm_mru *m, bool (*ok)(void *ctx, uint16_t id), void *ctx)
{
    for (int i = 0; i < m->n; i++) {
        if (ok(ctx, m->ids[i]))
            return m->ids[i];
    }
    return 0;
}

// ---- The Alt+Tab switcher -------------------------------------------------

#define MOD_SHIFT 0x01
#define MOD_ALT 0x04

static void move(wm_switch *s, int by)
{
    s->choice = (s->choice + by + s->n) % s->n;
    if (s->choice < s->top)
        s->top = s->choice;
    else if (s->choice >= s->top + WM_SWITCH_ROWS)
        s->top = s->choice - WM_SWITCH_ROWS + 1;
}

void wm_switch_cancel(wm_switch *s)
{
    s->open = false;
}

wm_switch_action wm_switch_key(wm_switch *s, const FcEvent *ev, const uint16_t *mru, int n,
                               uint16_t focused)
{
    uint8_t hid = ev->key.hid;
    bool shift = (ev->modifiers & MOD_SHIFT) != 0;
    if (!s->open) {
        // Alt+Tab and Alt+Shift+Tab only: not with Ctrl or Super.
        if (!ev->pressed || hid != WM_HID_TAB || (ev->modifiers & ~MOD_SHIFT) != MOD_ALT)
            return WM_SWITCH_PASS;
        if (n < 2)
            return WM_SWITCH_TAKEN;
        s->n = n < WM_SWITCH_MAX ? n : WM_SWITCH_MAX;
        memcpy(s->ids, mru, (size_t)s->n * sizeof s->ids[0]);
        s->open = true;
        s->choice = s->top = 0;
        if (shift)
            move(s, -1);
        else if (s->ids[0] == focused)
            move(s, 1);
        return WM_SWITCH_OPENED;
    }
    if (!ev->pressed) {
        if (hid != WM_HID_LEFT_ALT && hid != WM_HID_RIGHT_ALT)
            return WM_SWITCH_PASS;
        s->open = false;
        return WM_SWITCH_CHOSEN;
    }
    switch (hid) {
    case WM_HID_TAB:
        move(s, shift ? -1 : 1);
        return WM_SWITCH_MOVED;
    case WM_HID_DOWN:
        move(s, 1);
        return WM_SWITCH_MOVED;
    case WM_HID_UP:
        move(s, -1);
        return WM_SWITCH_MOVED;
    case WM_HID_ESC:
        s->open = false;
        return WM_SWITCH_CANCELLED;
    default:
        return WM_SWITCH_TAKEN;
    }
}

// ---- Maximize and restore -------------------------------------------------

wm_rect wm_work_area(int screen_w, int screen_h, int bar_h)
{
    int h = screen_h - bar_h;
    return (wm_rect){ 0, (int16_t)bar_h, (uint16_t)screen_w, (uint16_t)(h > 0 ? h : 0) };
}

bool wm_state_frameless(uint8_t state, uint8_t unminimize)
{
    return state == WM_STATE_MAXIMIZED
           || (state == WM_STATE_MINIMIZED && unminimize == WM_STATE_MAXIMIZED);
}

wm_rect wm_reframe(wm_rect outer, FcInsets old, FcInsets now, int bar_h)
{
    int cx = outer.x + old.left, cy = outer.y + old.top;
    int cw = outer.w - old.left - old.right, ch = outer.h - old.top - old.bottom;
    if (cw < 0)
        cw = 0;
    if (ch < 0)
        ch = 0;
    int y = cy - now.top;
    return (wm_rect){ (int16_t)(cx - now.left), (int16_t)(y < bar_h ? bar_h : y),
                      (uint16_t)(cw + now.left + now.right),
                      (uint16_t)(ch + now.top + now.bottom) };
}

bool wm_on_title(int outer_w, int x, int y, int edge, int title_h, int shadow_w, int boxes_w)
{
    return x >= edge && x < outer_w - boxes_w - edge - shadow_w
        && y >= edge && y < edge + title_h;
}

wm_rect wm_fit(wm_rect outer, wm_rect work)
{
    int x = outer.x, y = outer.y;
    if (x + outer.w > work.x + work.w)
        x = work.x + work.w - outer.w;
    if (y + outer.h > work.y + work.h)
        y = work.y + work.h - outer.h;
    if (x < work.x)
        x = work.x;
    if (y < work.y)
        y = work.y;
    return (wm_rect){ (int16_t)x, (int16_t)y, outer.w, outer.h };
}

// ---- Modal dialogs ----------------------------------------------------------

wm_rect wm_center_over(wm_rect over, int w, int h, wm_rect work)
{
    int x = over.x + (over.w - w) / 2, y = over.y + (over.h - h) / 2;
    if (x + w > work.x + work.w)
        x = work.x + work.w - w;
    if (y + h > work.y + work.h)
        y = work.y + work.h - h;
    if (x < work.x)
        x = work.x;
    if (y < work.y)
        y = work.y;
    return (wm_rect){ (int16_t)x, (int16_t)y, (uint16_t)w, (uint16_t)h };
}

uint16_t wm_modal_top(uint16_t id, uint16_t (*dialog_of)(void *ctx, uint16_t id), void *ctx)
{
    for (int steps = 0; steps < WM_MRU_MAX; steps++) {
        uint16_t next = dialog_of(ctx, id);
        if (next == 0)
            break;
        id = next;
    }
    return id;
}

bool win_force_close(uint32_t now, uint32_t asked, uint32_t last_window)
{
    return asked != 0 && now - asked >= WM_FORCE_CLOSE_MS && last_window < asked;
}
