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

#endif
