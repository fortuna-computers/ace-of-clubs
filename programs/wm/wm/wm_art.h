// wm_art.h: drawing the art sheet's images (<art.h>) into a command batch.
#pragma once
#include "art.h"
#include "wm.h"

// The image drawn as runs of pixels (fc_line) with its top left at (x0, y0), its ink pixels in
// color (wm_barparts.c).
void wm_art_draw(wm_cmd *c, const art_image *img, int x0, int y0, uint8_t color);
