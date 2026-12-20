// art.h: the images of the UI art sheet (task 9.15; art/ui/sheet.png, made into C by
// kernel/tools/art.py). One byte per pixel: a card color 0-15, ART_TRANSPARENT or ART_INK.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ART_TRANSPARENT 16
#define ART_INK 17

typedef struct {
    uint8_t w, h;
    const uint8_t *px;   // w*h bytes, 0-17
} art_image;

// An FVB (format 0, doc/developer/formats.md) of img, with the ink pixels in color ink (0-15), into
// buf. Its transparent color is the lowest index 0-15 the result does not use (255, none, when img
// has no transparent pixel). Returns the byte count, or -1 with errno: ENOSPC (buf too small),
// EINVAL (ink above 15, or no free index for the transparent color).
int art_fvb(const art_image *img, uint8_t ink, uint8_t *buf, size_t size);

// The size art_fvb needs for img.
size_t art_fvb_size(const art_image *img);

// Calls run(ctx, x, y, len, color) for each horizontal run of one drawn color (ink replaced by
// ink), row by row; transparent pixels are skipped.
void art_runs(const art_image *img, uint8_t ink,
              void (*run)(void *ctx, int x, int y, int len, uint8_t color), void *ctx);
