// PNG through libspng, read row by row and shrunk while it is read: one accumulator
// row of sums, so the full-size picture never exists (task 16.50c; numbers in
// modules/apps/image.md "As measured (16.50a)").
#include "image_priv.h"
#include "spng.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define MAX_FACTOR 2048 // N*N*255 stays inside 32 bits

// The largest whole N with ceil(w/N) >= min_w and ceil(h/N) >= min_h (at least 1).
int img__png_factor(int w, int h, int min_w, int min_h)
{
    int nw = min_w > 1 ? (w - 1) / (min_w - 1) : w;
    int nh = min_h > 1 ? (h - 1) / (min_h - 1) : h;
    int n = nw < nh ? nw : nh;
    if (n > MAX_FACTOR)
        n = MAX_FACTOR;
    return n < 1 ? 1 : n;
}

static int fail(spng_ctx *ctx, unsigned char *row, unsigned *acc, unsigned char *rgb, int e)
{
    spng_ctx_free(ctx);
    free(row);
    free(acc);
    free(rgb);
    errno = e;
    return -1;
}

int img__png_decode_fit(const void *data, size_t n, int min_w, int min_h, int bg, img_rgb *out)
{
    spng_ctx *ctx = spng_ctx_new(0);
    if (!ctx) {
        errno = ENOMEM;
        return -1;
    }
    struct spng_ihdr ih;
    size_t size = 0;
    int r = spng_set_image_limits(ctx, 60000, 60000);
    if (r == 0)
        r = spng_set_chunk_limits(ctx, 1 << 20, 4 << 20); // ancillary chunks: no memory bombs
    if (r == 0)
        r = spng_set_png_buffer(ctx, data, n);
    if (r == 0)
        r = spng_get_ihdr(ctx, &ih);
    if (r)
        return fail(ctx, NULL, NULL, NULL, r == SPNG_EMEM ? ENOMEM : EINVAL);
    if (ih.interlace_method) { // Adam7 comes pass by pass: stb takes it, at 1 MP
        spng_ctx_free(ctx);
        return 1;
    }
    int w = (int)ih.width, h = (int)ih.height;
    int f = img__png_factor(w, h, min_w, min_h);
    int ow = (w + f - 1) / f, oh = (h + f - 1) / f;
    size_t rowlen = (size_t)w * 4;
    r = spng_decoded_image_size(ctx, SPNG_FMT_RGBA8, &size);
    if (r == 0 && size != rowlen * (size_t)h)
        r = SPNG_EOVERFLOW;
    if (r == 0)
        r = spng_decode_image(ctx, NULL, 0, SPNG_FMT_RGBA8, SPNG_DECODE_TRNS | SPNG_DECODE_PROGRESSIVE);
    if (r)
        return fail(ctx, NULL, NULL, NULL, r == SPNG_EMEM ? ENOMEM : EINVAL);

    unsigned char *row = malloc(rowlen);
    unsigned *acc = calloc((size_t)ow * 3, sizeof(unsigned));
    unsigned char *rgb = malloc((size_t)ow * oh * 3);
    if (!row || !acc || !rgb)
        return fail(ctx, row, acc, rgb, ENOMEM);

    for (int y = 0; y < h; y++) {
        r = spng_decode_row(ctx, row, rowlen);
        if (r && !(r == SPNG_EOI && y == h - 1))
            return fail(ctx, row, acc, rgb, r == SPNG_EMEM ? ENOMEM : EINVAL);
        for (int x = 0; x < w; x++) {
            const unsigned char *s = row + (size_t)x * 4;
            const unsigned char *c = s[3] < 128 ? img_palette[bg] : s;
            unsigned *a = acc + (size_t)(x / f) * 3;
            a[0] += c[0];
            a[1] += c[1];
            a[2] += c[2];
        }
        int oy = y / f;
        if (y % f == f - 1 || y == h - 1) { // the last block of the side may be shorter
            unsigned rows = (unsigned)(y - oy * f + 1);
            for (int ox = 0; ox < ow; ox++) {
                unsigned cols = (unsigned)(ox == ow - 1 ? w - ox * f : f);
                unsigned d = rows * cols;
                for (int k = 0; k < 3; k++)
                    rgb[((size_t)oy * ow + ox) * 3 + k] = (unsigned char)((acc[ox * 3 + k] + d / 2) / d);
            }
            memset(acc, 0, (size_t)ow * 3 * sizeof(unsigned));
        }
    }
    spng_ctx_free(ctx);
    free(row);
    free(acc);
    out->w = ow;
    out->h = oh;
    out->rgb = rgb;
    return 0;
}
