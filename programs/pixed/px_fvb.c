#include "px_fvb.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HEADER 9
#define MAX_RUN 16

static void fail(char *err, size_t size, const char *fmt, int a, int b)
{
    if (err && size)
        snprintf(err, size, fmt, a, b);
}

static size_t raw_size(int w, int h)
{
    return (size_t)(w + 1) / 2 * h;
}

int px_fvb_decode(const uint8_t *buf, size_t n, px_image *im, char *err, size_t errsize)
{
    if (n < HEADER || buf[0] != 'F' || buf[1] != 'B') {
        fail(err, errsize, "not an FVB file", 0, 0);
        return -1;
    }
    int version = buf[2];
    int w = buf[3] | buf[4] << 8;
    int h = buf[5] | buf[6] << 8;
    int transparent = buf[7];
    int format = buf[8];
    if (version != 1) {
        fail(err, errsize, "FVB version %d is not supported", version, 0);
        return -1;
    }
    if (format > 1) {
        fail(err, errsize, "format %d is not supported", format, 0);
        return -1;
    }
    if (transparent > 15 && transparent != PX_NO_TRANSPARENT) {
        fail(err, errsize, "transparent color %d is not valid", transparent, 0);
        return -1;
    }
    if (w == 0 || h == 0) {
        fail(err, errsize, "empty image", 0, 0);
        return -1;
    }
    if (w > PX_MAX_W || h > PX_MAX_H) {
        fail(err, errsize, "%dx%d is over 640x480", w, h);
        return -1;
    }

    const uint8_t *data = buf + HEADER;
    size_t size = n - HEADER;
    uint8_t *pix = malloc((size_t)w * h);
    if (!pix) {
        fail(err, errsize, "out of memory", 0, 0);
        return -1;
    }
    uint8_t *p = pix;
    const char *bad = NULL;

    if (format == 0) {
        size_t want = raw_size(w, h);
        if (size < want)
            bad = "data too short";
        else if (size > want)
            bad = "extra data after the image";
        else
            for (int y = 0; y < h; y++) {
                const uint8_t *row = data + (size_t)y * ((w + 1) / 2);
                for (int x = 0; x < w; x++)
                    *p++ = x % 2 == 0 ? row[x / 2] >> 4 : row[x / 2] & 0x0F;
            }
    } else {
        size_t at = 0;
        for (int y = 0; y < h && !bad; y++) {
            int x = 0;
            while (x < w) {
                if (at == size) {
                    bad = "data too short";
                    break;
                }
                int run = (data[at] >> 4) + 1;
                if (x + run > w) {
                    bad = "an RLE run crosses a row";
                    break;
                }
                memset(p, data[at] & 0x0F, run);
                p += run;
                x += run;
                at++;
            }
        }
        if (!bad && at != size)
            bad = "extra data after the image";
    }
    if (bad) {
        free(pix);
        if (err && errsize)
            snprintf(err, errsize, "%s", bad);
        return -1;
    }
    im->w = w;
    im->h = h;
    im->transparent = (uint8_t)transparent;
    im->pix = pix;
    return 0;
}

int px_fvb_encode(const px_image *im, uint8_t **out, size_t *n)
{
    int w = im->w, h = im->h;
    size_t raw = raw_size(w, h);
    uint8_t *rle = malloc((size_t)w * h);   // a run is at least one pixel
    if (!rle) {
        errno = ENOMEM;
        return -1;
    }
    size_t rn = 0;
    for (int y = 0; y < h; y++) {
        const uint8_t *row = im->pix + (size_t)y * w;
        int x = 0;
        while (x < w) {
            int color = row[x] & 0x0F;
            int run = 1;
            while (run < MAX_RUN && x + run < w && (row[x + run] & 0x0F) == color)
                run++;
            rle[rn++] = (uint8_t)((run - 1) << 4 | color);
            x += run;
        }
    }
    bool use_rle = rn < raw;
    uint8_t *file = malloc(HEADER + (use_rle ? rn : raw));
    if (!file) {
        free(rle);
        errno = ENOMEM;
        return -1;
    }
    file[0] = 'F';
    file[1] = 'B';
    file[2] = 1;
    file[3] = (uint8_t)w;
    file[4] = (uint8_t)(w >> 8);
    file[5] = (uint8_t)h;
    file[6] = (uint8_t)(h >> 8);
    file[7] = im->transparent;
    file[8] = use_rle ? 1 : 0;
    if (use_rle) {
        memcpy(file + HEADER, rle, rn);
        *n = HEADER + rn;
    } else {
        uint8_t *o = file + HEADER;
        for (int y = 0; y < h; y++) {
            const uint8_t *row = im->pix + (size_t)y * w;
            for (int x = 0; x < w; x += 2) {
                int low = x + 1 < w ? row[x + 1] & 0x0F : 0;
                *o++ = (uint8_t)((row[x] & 0x0F) << 4 | low);
            }
        }
        *n = HEADER + raw;
    }
    free(rle);
    *out = file;
    return 0;
}
