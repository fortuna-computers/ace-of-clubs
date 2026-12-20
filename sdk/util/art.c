// art.c: turns the art sheet's images (art.h) into FVB files and runs of pixels.
#include "art.h"

#include <errno.h>
#include <string.h>

#define HEADER 9

size_t art_fvb_size(const art_image *img)
{
    return HEADER + (size_t)((img->w + 1) / 2) * img->h;
}

// The color the pixel is drawn in, or -1 when it is transparent.
static int drawn(uint8_t px, uint8_t ink)
{
    return px == ART_TRANSPARENT ? -1 : px == ART_INK ? ink : px;
}

int art_fvb(const art_image *img, uint8_t ink, uint8_t *buf, size_t size)
{
    if (ink > 15) {
        errno = EINVAL;
        return -1;
    }
    size_t need = art_fvb_size(img);
    if (size < need) {
        errno = ENOSPC;
        return -1;
    }
    unsigned used = 0;   // bit c: color c appears in the picture
    bool any_transparent = false;
    for (size_t i = 0; i < (size_t)img->w * img->h; i++) {
        int c = drawn(img->px[i], ink);
        if (c < 0)
            any_transparent = true;
        else
            used |= 1u << c;
    }
    int transparent = 255;
    if (any_transparent) {
        for (int c = 0; c < 16 && transparent == 255; c++)
            if (!(used & (1u << c)))
                transparent = c;
        if (transparent == 255) {
            errno = EINVAL;
            return -1;
        }
    }
    memset(buf, 0, need);
    buf[0] = 'F';
    buf[1] = 'B';
    buf[2] = 1;
    buf[3] = img->w & 0xFF;   // the image sizes are 8-bit; the header's are 16
    buf[5] = img->h & 0xFF;
    buf[7] = (uint8_t)transparent;
    buf[8] = 0;
    size_t row = (size_t)(img->w + 1) / 2;
    for (int y = 0; y < img->h; y++) {
        for (int x = 0; x < img->w; x++) {
            int c = drawn(img->px[y * img->w + x], ink);
            if (c < 0)
                c = transparent;
            buf[HEADER + y * row + x / 2] |= (uint8_t)(x % 2 == 0 ? c << 4 : c);
        }
    }
    return (int)need;
}

void art_runs(const art_image *img, uint8_t ink,
              void (*run)(void *ctx, int x, int y, int len, uint8_t color), void *ctx)
{
    for (int y = 0; y < img->h; y++) {
        int x = 0;
        while (x < img->w) {
            int c = drawn(img->px[y * img->w + x], ink);
            int e = x + 1;
            if (c >= 0)
                while (e < img->w && drawn(img->px[y * img->w + e], ink) == c)
                    e++;
            if (c >= 0)
                run(ctx, x, y, e - x, (uint8_t)c);
            x = e;
        }
    }
}
