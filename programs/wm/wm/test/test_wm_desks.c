// Host unit tests for the desktop keys (wm_desks.c). Run with `make test`
// in kernel/.
#include <assert.h>
#include <stdio.h>
#include <string.h>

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

static int count_flag(const wm_menu_item *it, int n, uint8_t flag)
{
    int c = 0;
    for (int i = 0; i < n; i++)
        c += (it[i].flags & flag) != 0;
    return c;
}

static void test_menu(void)
{
    wm_menu_item it[WM_DESK_MENU_MAX(5)];
    // MRU order: ids 10 (desk 2), 11 (desk 0), 12 (desk 2), 13 (desk 0).
    uint8_t desk[] = { 2, 0, 2, 0 };
    uint16_t id[] = { 10, 11, 12, 13 };
    const char *label[] = { "a", "b", "c", "d" };
    bool checked[] = { false, true, false, false };
    int n = wm_desk_menu_items(desk, id, label, checked, 4, 0, it);
    // Desktop 1: b d; sep; Desktop 3: a c; sep; Move + 4 numbers.
    assert(n == 1 + 2 + 1 + 1 + 2 + 1 + 1 + 4);
    assert(strcmp(it[0].label, "Desktop 1") == 0 && (it[0].flags & WM_MENU_DISABLED));
    assert(it[1].id == 11 && (it[1].flags & WM_MENU_CHECKED) && it[2].id == 13);
    assert(it[3].flags == WM_MENU_SEPARATOR);
    assert(strcmp(it[4].label, "Desktop 3") == 0);
    assert(it[5].id == 10 && it[6].id == 12);   // MRU order kept
    assert(it[7].flags == WM_MENU_SEPARATOR);
    assert(strcmp(it[8].label, "Move to desktop") == 0 && it[8].flags == 0);
    assert(it[9].depth == 2 && it[9].id == WM_DESK_MOVE_ID && (it[9].flags & WM_MENU_DISABLED));
    assert(it[10].id == WM_DESK_MOVE_ID + 1 && it[10].flags == 0);
    assert(count_flag(it + 9, 4, WM_MENU_DISABLED) == 1);
    // No focus: the submenu itself is disabled.
    n = wm_desk_menu_items(desk, id, label, checked, 4, -1, it);
    assert(it[n - 5].flags == WM_MENU_DISABLED && count_flag(it + n - 4, 4, WM_MENU_DISABLED) == 0);
    // One desktop in use: one heading, no inner separator.
    uint8_t one[] = { 3, 3 };
    n = wm_desk_menu_items(one, id, label, checked, 2, 3, it);
    assert(n == 1 + 2 + 1 + 1 + 4 && strcmp(it[0].label, "Desktop 4") == 0);
    assert(it[3].flags == WM_MENU_SEPARATOR && it[n - 1].flags == WM_MENU_DISABLED);
    // No windows.
    n = wm_desk_menu_items(one, id, label, checked, 0, -1, it);
    assert(n == 1 && (it[0].flags & WM_MENU_DISABLED) && strcmp(it[0].label, "No windows") == 0);
}

int main(void)
{
    test_keys();
    test_reserved();
    test_menu();
    puts("test_wm_desks: ok");
    return 0;
}
