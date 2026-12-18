// The card's palette, nearest color and dithering.
#include "image_priv.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// Keep in step with sdk/ace.pal (lines 4-19) and the card's fb_palette.
const unsigned char img_palette[16][3] = {
    {0, 0, 0},     {0, 0, 194},   {0, 61, 0},    {0, 61, 194},   {0, 157, 0},   {0, 157, 194},
    {0, 218, 0},   {0, 218, 194}, {255, 0, 0},   {255, 0, 194},  {255, 61, 0},  {255, 61, 194},
    {255, 157, 0}, {255, 157, 194}, {255, 234, 64}, {250, 250, 250},
};

// Weighted squared RGB distance: green counts most, blue next, red least.
static int nearest(int r, int g, int b)
{
    int best = 0, best_d = 0x7fffffff;
    for (int i = 0; i < 16; i++) {
        int dr = r - img_palette[i][0], dg = g - img_palette[i][1], db = b - img_palette[i][2];
        int d = 2 * dr * dr + 4 * dg * dg + 3 * db * db;
        if (d < best_d) {
            best_d = d;
            best = i;
        }
    }
    return best;
}

static int clamp8(int v)
{
    return v < 0 ? 0 : v > 255 ? 255 : v;
}

// Bayer 4x4 thresholds, scaled to +-ORDERED_AMP, added to all three channels
// before the nearest-color pick. A pixel within EXACT of a palette color keeps
// it (flat areas of a palette color must not speckle: the neighbors are only
// ~60 apart, so the full amplitude would flip them).
enum { ORDERED_AMP = 60, EXACT = 3 };
static const unsigned char bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};

static int near_palette(const unsigned char *s, int k)
{
    for (int c = 0; c < 3; c++) {
        int d = s[c] - img_palette[k][c];
        if (d > EXACT || d < -EXACT)
            return 0;
    }
    return 1;
}

static void quant_ordered(const img_rgb *im, unsigned char *idx)
{
    for (int y = 0; y < im->h; y++)
        for (int x = 0; x < im->w; x++) {
            const unsigned char *s = im->rgb + ((size_t)y * im->w + x) * 3;
            int k = nearest(s[0], s[1], s[2]);
            if (!near_palette(s, k)) {
                int t = (bayer[y & 3][x & 3] * 2 - 15) * ORDERED_AMP / 15;
                k = nearest(clamp8(s[0] + t), clamp8(s[1] + t), clamp8(s[2] + t));
            }
            idx[(size_t)y * im->w + x] = (unsigned char)k;
        }
}

// Floyd-Steinberg, serpentine rows. cur/nxt hold the error per channel for the
// row being done and the next one, with a one-pixel margin on each side.
static int quant_fs(const img_rgb *im, unsigned char *idx)
{
    int w = im->w;
    size_t len = (size_t)(w + 2) * 3;
    int16_t *cur = calloc(len, sizeof *cur), *nxt = calloc(len, sizeof *nxt);
    if (!cur || !nxt) {
        free(cur);
        free(nxt);
        return -1;
    }
    for (int y = 0; y < im->h; y++) {
        int dir = y & 1 ? -1 : 1;
        for (int i = 0, x = dir > 0 ? 0 : w - 1; i < w; i++, x += dir) {
            const unsigned char *s = im->rgb + ((size_t)y * w + x) * 3;
            int16_t *e = cur + (size_t)(x + 1) * 3;
            int v[3];
            for (int c = 0; c < 3; c++)
                v[c] = clamp8(s[c] + e[c]);
            int k = nearest(v[0], v[1], v[2]);
            idx[(size_t)y * w + x] = (unsigned char)k;
            for (int c = 0; c < 3; c++) {
                int err = v[c] - img_palette[k][c];
                cur[(size_t)(x + 1 + dir) * 3 + c] += (int16_t)(err * 7 / 16);
                nxt[(size_t)(x + 1 - dir) * 3 + c] += (int16_t)(err * 3 / 16);
                nxt[(size_t)(x + 1) * 3 + c] += (int16_t)(err * 5 / 16);
                nxt[(size_t)(x + 1 + dir) * 3 + c] += (int16_t)(err / 16);
            }
        }
        int16_t *t = cur;
        cur = nxt;
        nxt = t;
        memset(nxt, 0, len * sizeof *nxt);
    }
    free(cur);
    free(nxt);
    return 0;
}

unsigned char *img__quantize(const img_rgb *im, img_dither d)
{
    unsigned char *idx = malloc((size_t)im->w * im->h);
    if (!idx) {
        errno = ENOMEM;
        return NULL;
    }
    if (d == IMG_DITHER_FS) {
        if (quant_fs(im, idx) < 0) {
            free(idx);
            errno = ENOMEM;
            return NULL;
        }
    } else if (d == IMG_DITHER_ORDERED) {
        quant_ordered(im, idx);
    } else {
        for (size_t i = 0, n = (size_t)im->w * im->h; i < n; i++)
            idx[i] = (unsigned char)nearest(im->rgb[i * 3], im->rgb[i * 3 + 1], im->rgb[i * 3 + 2]);
    }
    return idx;
}
