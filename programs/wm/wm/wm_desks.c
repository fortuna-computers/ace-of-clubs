// Virtual desktops' keys (task 9.14a). See wm_desks.h.
#include "wm_desks.h"

#define HID_1 0x1E   // the digit keys 1-4 are consecutive

static bool alt_mods(uint8_t mods)
{
    return mods == WM_MOD_ALT || mods == (WM_MOD_ALT | WM_MOD_SHIFT);
}

int wm_desk_key(const FcEvent *ev, bool *move)
{
    if (ev->type != FC_EV_KEYBOARD || !ev->pressed || !alt_mods(ev->modifiers))
        return -1;
    int n = (int)ev->key.hid - HID_1;
    if (n < 0 || n >= WM_DESKS)
        return -1;
    *move = (ev->modifiers & WM_MOD_SHIFT) != 0;
    return n;
}

bool wm_desk_reserved(uint8_t mods, uint32_t key)
{
    if (!alt_mods(mods))
        return false;
    if ((key & WM_KEY_HID_FLAG) != 0) {
        uint32_t hid = key & 0xFF;
        return hid >= HID_1 && hid < HID_1 + WM_DESKS;
    }
    return key >= '1' && key < '1' + WM_DESKS;
}

int wm_desk_menu_items(const uint8_t *desk, const uint16_t *id, const char *const *label,
                       const bool *checked, int n, int focus_desk, wm_menu_item *out)
{
    static const char *const heading[WM_DESKS] = { "Desktop 1", "Desktop 2", "Desktop 3",
                                                   "Desktop 4" };
    static const char *const number[WM_DESKS] = { "1", "2", "3", "4" };
    int k = 0;
    if (n == 0) {
        out[k++] = (wm_menu_item){ .depth = 1, .flags = WM_MENU_DISABLED, .label = "No windows" };
        return k;
    }
    bool first = true;
    for (int d = 0; d < WM_DESKS; d++) {
        bool heading_done = false;
        for (int i = 0; i < n; i++) {
            if (desk[i] != d)
                continue;
            if (!heading_done) {
                if (!first)
                    out[k++] = (wm_menu_item){ .depth = 1, .flags = WM_MENU_SEPARATOR };
                out[k++] = (wm_menu_item){ .depth = 1, .flags = WM_MENU_DISABLED,
                                           .label = heading[d] };
                heading_done = true;
                first = false;
            }
            out[k++] = (wm_menu_item){ .depth = 1, .id = id[i], .label = label[i],
                                       .flags = checked[i] ? WM_MENU_CHECKED : 0 };
        }
    }
    out[k++] = (wm_menu_item){ .depth = 1, .flags = WM_MENU_SEPARATOR };
    out[k++] = (wm_menu_item){ .depth = 1, .label = "Move to desktop",
                               .flags = focus_desk < 0 ? WM_MENU_DISABLED : 0 };
    for (int d = 0; d < WM_DESKS; d++)
        out[k++] = (wm_menu_item){ .depth = 2, .id = (uint16_t)(WM_DESK_MOVE_ID + d),
                                   .label = number[d],
                                   .flags = d == focus_desk ? WM_MENU_DISABLED : 0 };
    return k;
}
