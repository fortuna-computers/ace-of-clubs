// weather_icons_art: the weather icons and the big digits drawn in code as FVB images (pure,
// host-tested; weather_icons.c uploads them). Placeholders: 9.15 moves them into the art sheet.
// Color 0 is transparent and at most 14 other indices are used, so the sheet's importer takes them.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "weather_api.h"

#define WX_ART_MAX (9 + 16 * 32)     // bytes of the largest image (32x32 icon)
#define WX_DIGIT_W 16
#define WX_DIGIT_H 24

// Night images exist only for WX_CLEAR (moon) and WX_PARTLY (moon and cloud).
bool wx_art_has_night(wx_kind k);
// The FVB image of kind k (size 16 or 32; day false: the night variant when there is one, else the
// day one) into out. Returns its length, or -1 (bad kind or size, or n too small).
int wx_art_icon(wx_kind k, bool day, int size, uint8_t *out, size_t n);
// The 16x24 FVB image of '0'-'9', '-' or '°' (as the character 0xB0). -1 for any other char.
int wx_art_digit(int c, uint8_t *out, size_t n);
