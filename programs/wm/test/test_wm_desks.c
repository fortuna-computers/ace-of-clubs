// Host unit tests for the desktop keys (wm_desks.c). Run with `make test`
// in kernel/.
#include <assert.h>
#include <stdio.h>

#include "wm_desks.h"

#define SHIFT WM_MOD_SHIFT
#define CTRL WM_MOD_CTRL
#define ALT WM_MOD_ALT
#define SUPER WM_MOD_SUPER

static int desk(uint8_t hid, bool pressed, uint8_t mods, bool *move)
{
    FcEvent ev = { .type = FC_EV_KEYBOARD, .pressed = pressed, .modifiers = mods,
                   .key = { .hid = hid } };
    *move = false;
    return wm_desk_key(&ev, move);
}

static void test_keys(void)
{
    bool move;
    for (int i = 0; i < WM_DESKS; i++) {
        assert(desk((uint8_t)(0x1E + i), true, ALT, &move) == i && !move);
        assert(desk((uint8_t)(0x1E + i), true, ALT | SHIFT, &move) == i && move);
    }
    assert(desk(0x1E, true, ALT, &move) == 0);
    assert(desk(0x1E, true, CTRL | ALT, &move) == -1);
    assert(desk(0x1E, true, SUPER | ALT, &move) == -1);
    assert(desk(0x1E, true, 0, &move) == -1);
    assert(desk(0x1E, true, SHIFT, &move) == -1);
    assert(desk(0x22, true, ALT, &move) == -1);   // 5
    assert(desk(0x27, true, ALT, &move) == -1);   // 0
    assert(desk(0x1D, true, ALT, &move) == -1);   // Z
    assert(desk(0x1E, false, ALT, &move) == -1);  // a release
    FcEvent mouse = { .type = FC_EV_MOUSE_BUTTON, .pressed = true, .modifiers = ALT };
    assert(wm_desk_key(&mouse, &move) == -1);
}

static void test_reserved(void)
{
    assert(wm_desk_reserved(ALT, WM_KEY_HID(0x1E)));
    assert(wm_desk_reserved(ALT | SHIFT, WM_KEY_HID(0x21)));
    assert(wm_desk_reserved(ALT, '1') && wm_desk_reserved(ALT | SHIFT, '4'));
    assert(!wm_desk_reserved(ALT, WM_KEY_HID(0x22)) && !wm_desk_reserved(ALT, '5'));
    assert(!wm_desk_reserved(ALT, '0') && !wm_desk_reserved(ALT, WM_KEY_HID(0x1D)));
    assert(!wm_desk_reserved(CTRL, '1') && !wm_desk_reserved(CTRL | ALT, '1'));
    assert(!wm_desk_reserved(0, WM_KEY_HID(0x1E)) && !wm_desk_reserved(SHIFT, '2'));
}

int main(void)
{
    test_keys();
    test_reserved();
    puts("test_wm_desks: ok");
    return 0;
}
