// Decoding (stb_image) and the entry points that put the parts together.
#include "image.h"
#include "image_priv.h"
#include "stb_image.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static int is_fvb(const void *data, size_t n)
{
    const unsigned char *p = data;
    return n >= 2 && p[0] == 'F' && p[1] == 'B';
}

int img_info(const void *data, size_t n, int *w, int *h)
{
    if (n == 0 || n > INT_MAX) {
        errno = EINVAL;
        return -1;
    }
    if (is_fvb(data, n)) {
        int t, f;
        return img__fvb_header(data, n, w, h, &t, &f);
    }
    int c;
    if (!stbi_info_from_memory(data, (int)n, w, h, &c) || *w < 1 || *h < 1) {
        errno = EINVAL;
        return -1;
    }
    return 0;
}

void img_rgb_free(img_rgb *im)
{
    free(im->rgb);
    im->rgb = NULL;
    im->w = im->h = 0;
}

static int decode_fvb(const void *data, size_t n, int bg, img_rgb *out)
{
    int w, h, tr;
    unsigned char *idx;
    if (img__fvb_decode(data, n, &w, &h, &tr, &idx) < 0)
        return -1;
    unsigned char *rgb = malloc((size_t)w * h * 3);
    if (!rgb) {
        free(idx);
        errno = ENOMEM;
        return -1;
    }
    for (size_t i = 0, cnt = (size_t)w * h; i < cnt; i++)
        memcpy(rgb + i * 3, img_palette[idx[i] == tr ? bg : idx[i]], 3);
    free(idx);
    out->w = w;
    out->h = h;
    out->rgb = rgb;
    return 0;
}

int img_decode(const void *data, size_t n, int bg, img_rgb *out)
{
    out->w = out->h = 0;
    out->rgb = NULL;
    int w, h;
    if (bg < 0 || bg > 15 || img_info(data, n, &w, &h) < 0) {
        errno = EINVAL;
        return -1;
    }
    if ((long long)w * h > IMG_MAX_PIXELS) {
        errno = EFBIG;
        return -1;
    }
    if (is_fvb(data, n))
        return decode_fvb(data, n, bg, out);
    int c;
    unsigned char *px = stbi_load_from_memory(data, (int)n, &w, &h, &c, 4);
    if (!px) {
        errno = strcmp(stbi_failure_reason(), "outofmem") == 0 ? ENOMEM : EINVAL;
        return -1;
    }
    // RGBA to RGB in place (the write index never passes the read index).
    size_t cnt = (size_t)w * h;
    for (size_t i = 0; i < cnt; i++) {
        const unsigned char *s = px + i * 4;
        unsigned char r = s[0], g = s[1], b = s[2];
        if (s[3] < 128) {
            r = img_palette[bg][0];
            g = img_palette[bg][1];
            b = img_palette[bg][2];
        }
        unsigned char *d = px + i * 3;
        d[0] = r;
        d[1] = g;
        d[2] = b;
    }
    unsigned char *small = realloc(px, cnt * 3);
    out->w = w;
    out->h = h;
    out->rgb = small ? small : px;
    return 0;
}

int img_to_fvb(const img_rgb *im, img_dither d, void **fvb, size_t *n)
{
    unsigned char *idx = img__quantize(im, d);
    if (!idx)
        return -1;
    int r = img__fvb_encode(idx, im->w, im->h, fvb, n);
    free(idx);
    return r;
}

int img_convert(const void *data, size_t n, int max_w, int max_h, int bg, img_dither d,
                void **fvb, size_t *fvb_n, int *w, int *h)
{
    img_rgb src = {0}, fit = {0};
    int r = -1, sw, sh;
    if (max_w < 1 || max_h < 1) {
        errno = EINVAL;
        return -1;
    }
    if (img_decode(data, n, bg, &src) < 0)
        return -1;
    sw = src.w;
    sh = src.h;
    if (is_fvb(data, n) && sw <= max_w && sh <= max_h) {
        // Already ours and small enough: keep it byte for byte (decoding checked it).
        void *copy = malloc(n);
        if (!copy) {
            errno = ENOMEM;
            goto done;
        }
        memcpy(copy, data, n);
        *fvb = copy;
        *fvb_n = n;
        if (w)
            *w = sw;
        if (h)
            *h = sh;
        r = 0;
        goto done;
    }
    if (img_fit(&src, max_w, max_h, &fit) < 0 || img_to_fvb(&fit, d, fvb, fvb_n) < 0)
        goto done;
    if (w)
        *w = fit.w;
    if (h)
        *h = fit.h;
    r = 0;
done:;
    int e = errno;
    img_rgb_free(&src);
    img_rgb_free(&fit);
    errno = e;
    return r;
}
