// Virtual desktops' keys (task 9.14a): Alt+1..4 switches, Alt+Shift+1..4
// moves the focused window. Plain C, host-tested (test/test_wm_desks.c).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "fortuna_client.h"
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
