// JPEG through JPEGDEC: decoded straight to 1/1, 1/2, 1/4 or 1/8 of the size, so a
// photo never needs its full-size RGB buffer (task 16.50b; numbers in
// modules/apps/image.md "As measured (16.50a)").
#include "image_priv.h"
#include "jpegdec.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>

int img__jpeg_progressive(const void *data, size_t n)
{
    const unsigned char *p = data;
    size_t i = 2; // past SOI
    while (i + 4 <= n) {
        if (p[i] != 0xFF) {
            i++;
            continue;
        }
        int m = p[i + 1];
        if (m == 0xFF) { // fill byte
            i++;
            continue;
        }
        if (m == 0xDA) // start of scan: no frame header after it
            return 0;
        if (m == 0xC2 || m == 0xC6 || m == 0xCA || m == 0xCE) // progressive SOFs
            return 1;
        if (m == 0xC0 || m == 0xC1 || m == 0xC5 || m == 0xC9 || m == 0xCD || m == 0xC3 || m == 0xC7 ||
            m == 0xCB || m == 0xCF)
            return 0;
        if (m == 0x01 || (m >= 0xD0 && m <= 0xD8)) { // markers without a length
            i += 2;
            continue;
        }
        i += 2 + (((size_t)p[i + 2] << 8) | p[i + 3]);
    }
    return 0;
}

typedef struct {
    unsigned char *rgb;
    int w, h;
} sink_t;

// JPEGDEC hands blocks of RGB565 pixels at (x, y) of the scaled picture.
static int draw(JPEGDRAW *d)
{
    sink_t *s = d->pUser;
    for (int yy = 0; yy < d->iHeight; yy++) {
        int y = d->y + yy;
        if (y >= s->h)
            break;
        for (int xx = 0; xx < d->iWidthUsed; xx++) {
            int x = d->x + xx;
            if (x >= s->w)
                break;
            unsigned p = d->pPixels[yy * d->iWidth + xx];
            unsigned r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
            unsigned char *o = s->rgb + ((size_t)y * s->w + x) * 3;
            o[0] = (unsigned char)((r << 3) | (r >> 2));
            o[1] = (unsigned char)((g << 2) | (g >> 4));
            o[2] = (unsigned char)((b << 3) | (b >> 2));
        }
    }
    return 1;
}

int img__jpeg_decode(const void *data, size_t n, int scale, img_rgb *out)
{
    int opt = scale == 2 ? JPEG_SCALE_HALF : scale == 4 ? JPEG_SCALE_QUARTER : scale == 8 ? JPEG_SCALE_EIGHTH : 0;
    JPEGIMAGE *jp = malloc(sizeof(JPEGIMAGE));
    if (!jp) {
        errno = ENOMEM;
        return -1;
    }
    if (!JPEG_openRAM(jp, (uint8_t *)data, (int)n, draw)) {
        free(jp);
        errno = EINVAL;
        return -1;
    }
    sink_t s;
    s.w = (JPEG_getWidth(jp) + scale - 1) / scale;
    s.h = (JPEG_getHeight(jp) + scale - 1) / scale;
    s.rgb = calloc((size_t)s.w * s.h, 3);
    if (!s.rgb) {
        JPEG_close(jp);
        free(jp);
        errno = ENOMEM;
        return -1;
    }
    JPEG_setPixelType(jp, RGB565_LITTLE_ENDIAN);
    jp->pUser = &s;
    int ok = JPEG_decode(jp, 0, 0, opt);
    JPEG_close(jp);
    free(jp);
    if (!ok) {
        free(s.rgb);
        errno = EINVAL;
        return -1;
    }
    out->w = s.w;
    out->h = s.h;
    out->rgb = s.rgb;
    return 0;
}
