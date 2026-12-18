// Scaling down by area averaging.
#include "image_priv.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// The length of the overlap of [a0, a1) and [b0, b1).
static int overlap(int a0, int a1, int b0, int b1)
{
    int lo = a0 > b0 ? a0 : b0, hi = a1 < b1 ? a1 : b1;
    return hi > lo ? hi - lo : 0;
}

int img_fit(const img_rgb *in, int max_w, int max_h, img_rgb *out)
{
    if (max_w < 1 || max_h < 1 || in->w < 1 || in->h < 1) {
        errno = EINVAL;
        return -1;
    }
    int w = in->w, h = in->h, nw, nh;
    if (w <= max_w && h <= max_h) {
        nw = w;
        nh = h;
    } else if ((long long)w * max_h > (long long)h * max_w) { // limited by the width
        nw = max_w;
        nh = (int)(((long long)h * max_w + w / 2) / w);
    } else {
        nh = max_h;
        nw = (int)(((long long)w * max_h + h / 2) / h);
    }
    if (nw < 1)
        nw = 1;
    if (nh < 1)
        nh = 1;
    unsigned char *px = malloc((size_t)nw * nh * 3);
    if (!px) {
        errno = ENOMEM;
        return -1;
    }
    if (nw == w && nh == h) {
        memcpy(px, in->rgb, (size_t)w * h * 3);
    } else {
        // Source pixel i covers [i*nw, (i+1)*nw) and destination pixel x covers
        // [x*w, (x+1)*w) on the same axis, so overlaps are integers and the
        // weights of a destination pixel add up to w*h.
        for (int y = 0; y < nh; y++) {
            int y0 = y * h, y1 = y0 + h;
            for (int x = 0; x < nw; x++) {
                int x0 = x * w, x1 = x0 + w;
                uint64_t sum[3] = {0, 0, 0};
                for (int sy = y0 / nh; sy * nh < y1 && sy < h; sy++) {
                    int wy = overlap(y0, y1, sy * nh, (sy + 1) * nh);
                    for (int sx = x0 / nw; sx * nw < x1 && sx < w; sx++) {
                        uint64_t wt = (uint64_t)wy * overlap(x0, x1, sx * nw, (sx + 1) * nw);
                        const unsigned char *s = in->rgb + ((size_t)sy * w + sx) * 3;
                        sum[0] += wt * s[0];
                        sum[1] += wt * s[1];
                        sum[2] += wt * s[2];
                    }
                }
                uint64_t total = (uint64_t)w * h;
                unsigned char *d = px + ((size_t)y * nw + x) * 3;
                for (int c = 0; c < 3; c++)
                    d[c] = (unsigned char)((sum[c] + total / 2) / total);
            }
        }
    }
    out->w = nw;
    out->h = nh;
    out->rgb = px;
    return 0;
}
