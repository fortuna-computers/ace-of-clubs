// Virtual desktops' keys (task 9.14a): Alt+1..4 switches, Alt+Shift+1..4
// moves the focused window. Plain C, host-tested (test/test_wm_desks.c).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "fortuna_client.h"
#include "wm_alloc.h"
#include "wm_proto.h"

#define WM_DESKS 4   // the fixed number of desktops; 0-3 in the code, 1-4 on screen

// A desktop key press: Alt+1..4 (switch) or Alt+Shift+1..4 (move the focused
// window). Returns the desktop 0-3 and sets *move; -1: not a desktop key.
// The modifiers are exactly Alt or Alt+Shift (either Alt key; Ctrl and the
// GUI key: no). It goes by the digit keys' HID codes, so the layout's
// shifted characters don't matter. Releases: -1.
int wm_desk_key(const FcEvent *ev, bool *move);

// Whether a menu shortcut (modifiers, key as in WM_MENU_SET) is one of the
// desktop keys, which no program may take: Alt or Alt+Shift with HID
// 0x1E-0x21 or the characters '1'-'4'.
bool wm_desk_reserved(uint8_t mods, uint32_t key);

// The Windows menu's items below its title (task 9.14b): the n windows,
// already in MRU order, grouped by desktop. Each desktop that has windows
// gets a disabled heading "Desktop N", and the groups are set apart by
// separators; inside a group the order is kept. Then a separator and
// "Move to desktop" with a submenu of 1-4 (ids WM_DESK_MOVE_ID + desktop),
// disabled when no window has the focus (focus_desk < 0), the item of the
// focused window's own desktop disabled. With no windows: "No windows".
// out holds at least WM_DESK_MENU_MAX(n) items; returns how many it wrote.
#define WM_DESK_MOVE_ID 0xFF01   // above every window id
_Static_assert(WM_DESK_MOVE_ID > WM_ID_MAX, "desktop menu ids collide with window ids");
#define WM_DESK_MENU_MAX(n) ((n) + 2 * WM_DESKS + 6)

int wm_desk_menu_items(const uint8_t *desk, const uint16_t *id, const char *const *label,
                       const bool *checked, int n, int focus_desk, wm_menu_item *out);
