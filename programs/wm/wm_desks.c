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
