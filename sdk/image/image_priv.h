// Private to sdk/image/: the parts that image.c puts together.
#ifndef ACE_IMAGE_PRIV_H
#define ACE_IMAGE_PRIV_H

#include "image.h"

#include <stddef.h>

// image_quant.c: one palette index per pixel (w*h bytes, malloc'd); NULL and errno ENOMEM.
unsigned char *img__quantize(const img_rgb *im, img_dither d);

// image_fvb.c
// Header only: size, transparent color (255 = none), format. 0, or -1 and EINVAL.
int img__fvb_header(const void *data, size_t n, int *w, int *h, int *transparent, int *format);
// Encode w*h palette indices; RLE when smaller than raw. 0, or -1 and ENOMEM.
int img__fvb_encode(const unsigned char *idx, int w, int h, void **fvb, size_t *n);
// Decode to w*h palette indices (malloc'd). 0, or -1 and errno (EINVAL, EFBIG, ENOMEM).
int img__fvb_decode(const void *data, size_t n, int *w, int *h, int *transparent, unsigned char **idx);

// image_jpeg.c (JPEGDEC)
// Is the frame header a progressive one (SOF2 and kin)? Header scan only.
int img__jpeg_progressive(const void *data, size_t n);
// Decode at 1/scale (1, 2, 4 or 8): ceil(w/scale) x ceil(h/scale). 0, or -1 and EINVAL/ENOMEM.
int img__jpeg_decode(const void *data, size_t n, int scale, img_rgb *out);

// image_png.c (libspng)
// The shrink factor img_decode_fit picks: the largest N with ceil(w/N) >= min_w and ceil(h/N) >= min_h.
int img__png_factor(int w, int h, int min_w, int min_h);
// Decode a non-interlaced PNG shrunk by that factor (N x N pixels averaged, alpha under 128
// takes img_palette[bg]). 0; 1 for an interlaced one (the caller uses stb); -1 and EINVAL/ENOMEM.
int img__png_decode_fit(const void *data, size_t n, int min_w, int min_h, int bg, img_rgb *out);

// A progressive JPEG up to this many pixels goes through stb at full size (8.7 bytes
// per pixel at peak); larger ones show as a 1/8 preview (measured in 16.50a).
#define IMG_PROGRESSIVE_FULL_MAX 400000

#endif
