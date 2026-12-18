// The desktop follows the monitor's aspect (task 16.46c): which resolution
// the WM asks for, and how a window is fitted to a new screen size. Plain C,
// apart from the window code so the host tests can check it
// (test/test_wm_aspect.c).
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "fortuna_client.h"
#include "wm_proto.h"

// 848x480 when the card's info says the monitor is 16:9 (bit 3 of
// resolutions_single) and the card has not refused it, else 640x480.
// refused: the card answered an 848x480 request with another resolution once.
uint8_t wm_want_resolution(const FcInfo *info, bool refused);

// A window's rectangle after the screen shrank to screen_w x screen_h: moved
// left and up until it ends inside, narrowed or shortened when larger than
// the screen. Windows already inside, and any window on a bigger screen,
// stay as they are.
wm_rect wm_aspect_refit(wm_rect outer, int screen_w, int screen_h);
