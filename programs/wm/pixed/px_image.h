// px_image: the pixel buffer of the pixel editor (one byte a pixel, 0-15).
#ifndef PX_IMAGE_H
#define PX_IMAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PX_MAX_W 640
#define PX_MAX_H 480
#define PX_NO_TRANSPARENT 255

typedef struct {
    int w, h;
    uint8_t transparent;   // 0-15 or PX_NO_TRANSPARENT
    uint8_t *pix;          // w * h bytes, 0-15, row-major
} px_image;

// A changed area, for invalidation and undo. Empty: w == 0.
typedef struct { int x, y, w, h; } px_rect;

// Fill a new image with `color`. 0, or -1 with errno EINVAL (size, color) or ENOMEM.
int  px_image_init(px_image *im, int w, int h, int color);
void px_image_free(px_image *im);
int  px_get(const px_image *im, int x, int y);              // -1 outside
void px_set(px_image *im, int x, int y, int color);         // outside: nothing

#endif
