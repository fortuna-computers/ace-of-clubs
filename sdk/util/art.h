// art.h: the images of the UI art sheet (task 9.15; art/ui/sheet.png, made into C by
// kernel/tools/art.py). One byte per pixel: a card color 0-15, ART_TRANSPARENT or ART_INK.
#pragma once
#include <stddef.h>
#include <stdint.h>

#define ART_TRANSPARENT 16
#define ART_INK 17

typedef struct {
    uint8_t w, h;
    const uint8_t *px;   // w*h bytes, 0-17
} art_image;
