// FVB encoding and decoding (doc/developer/formats.md, "FVB images").
#include "image_priv.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { HDR = 9, FMT_RAW = 0, FMT_RLE = 1 };

int img__fvb_header(const void *data, size_t n, int *w, int *h, int *transparent, int *format)
{
    const unsigned char *p = data;
    if (n < HDR || p[0] != 'F' || p[1] != 'B' || p[2] != 1)
        goto bad;
    int ww = p[3] | p[4] << 8, hh = p[5] | p[6] << 8;
    if (ww < 1 || hh < 1 || (p[7] > 15 && p[7] != 255) || p[8] > FMT_RLE)
        goto bad;
    *w = ww;
    *h = hh;
    *transparent = p[7];
    *format = p[8];
    return 0;
bad:
    errno = EINVAL;
    return -1;
}

// Bytes of one row in the raw format.
static size_t raw_row(int w)
{
    return (size_t)(w + 1) / 2;
}

// The RLE bytes of one row, written to out (NULL: only counted).
static size_t rle_row(const unsigned char *row, int w, unsigned char *out)
{
    size_t k = 0;
    for (int x = 0; x < w;) {
        int run = 1;
        while (x + run < w && run < 16 && row[x + run] == row[x])
            run++;
        if (out)
            out[k] = (unsigned char)((run - 1) << 4 | row[x]);
        k++;
        x += run;
    }
    return k;
}

int img__fvb_encode(const unsigned char *idx, int w, int h, void **fvb, size_t *n)
{
    size_t rle = 0;
    for (int y = 0; y < h; y++)
        rle += rle_row(idx + (size_t)y * w, w, NULL);
    size_t raw = raw_row(w) * h;
    int use_rle = rle < raw;
    size_t size = HDR + (use_rle ? rle : raw);
    unsigned char *out = malloc(size);
    if (!out) {
        errno = ENOMEM;
        return -1;
    }
    out[0] = 'F';
    out[1] = 'B';
    out[2] = 1;
    out[3] = w & 255;
    out[4] = w >> 8;
    out[5] = h & 255;
    out[6] = h >> 8;
    out[7] = 255;
    out[8] = use_rle ? FMT_RLE : FMT_RAW;
    unsigned char *o = out + HDR;
    for (int y = 0; y < h; y++) {
        const unsigned char *row = idx + (size_t)y * w;
        if (use_rle) {
            o += rle_row(row, w, o);
        } else {
            for (int x = 0; x < w; x += 2)
                *o++ = (unsigned char)(row[x] << 4 | (x + 1 < w ? row[x + 1] : 0));
        }
    }
    *fvb = out;
    *n = size;
    return 0;
}

int img__fvb_decode(const void *data, size_t n, int *w, int *h, int *transparent, unsigned char **idx)
{
    int fmt;
    if (img__fvb_header(data, n, w, h, transparent, &fmt) < 0)
        return -1;
    if ((long long)*w * *h > IMG_MAX_PIXELS) {
        errno = EFBIG;
        return -1;
    }
    const unsigned char *p = (const unsigned char *)data + HDR, *end = (const unsigned char *)data + n;
    unsigned char *out = malloc((size_t)*w * *h);
    if (!out) {
        errno = ENOMEM;
        return -1;
    }
    for (int y = 0; y < *h; y++) {
        unsigned char *row = out + (size_t)y * *w;
        if (fmt == FMT_RAW) {
            if ((size_t)(end - p) < raw_row(*w))
                goto bad;
            for (int x = 0; x < *w; x++)
                row[x] = x & 1 ? p[x / 2] & 15 : p[x / 2] >> 4;
            p += raw_row(*w);
        } else {
            for (int x = 0; x < *w;) {
                int run;
                if (p >= end || x + (run = (*p >> 4) + 1) > *w)
                    goto bad; // truncated, or a run crossing the row
                memset(row + x, *p & 15, run);
                x += run;
                p++;
            }
        }
    }
    *idx = out;
    return 0;
bad:
    free(out);
    errno = EINVAL;
    return -1;
}
