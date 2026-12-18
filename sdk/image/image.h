// <image.h>: image files in memory (PNG, JPEG, GIF, BMP, FVB) become FVB
// pictures that fit a box, in the graphics card's 16 colors (task 17.6b).
// Pure C: no UI, no card, no files. A program adds ACE_IMAGE to its sources.
// Behavior and limits: doc/developer/image.md.
#ifndef ACE_IMAGE_H
#define ACE_IMAGE_H

#include <stddef.h>

// img_decode, GIF, BMP, FVB and the progressive or interlaced files that stb_image
// decodes refuse larger sources with EFBIG (stb decodes the whole picture to RGB first).
#define IMG_MAX_PIXELS (1024 * 1024)
// JPEG and PNG through img_decode_fit: refused with EFBIG only past this many pixels.
#define IMG_MAX_SOURCE_PIXELS (50 * 1024 * 1024)

typedef enum { IMG_DITHER_FS, IMG_DITHER_ORDERED, IMG_DITHER_NONE } img_dither;

// An RGB picture: 3 bytes per pixel, rows top to bottom, no padding.
typedef struct {
    int w, h;
    unsigned char *rgb;
} img_rgb;

// The card's 16 colors (sdk/ace.pal lines 4-19 = the card's fb_palette: change both together).
extern const unsigned char img_palette[16][3];

// The size, from the header only (PNG, JPEG, GIF, BMP, FVB). 0, or -1 and
// errno: EINVAL (not an image we read, or a broken header).
int img_info(const void *data, size_t n, int *w, int *h);

// Decode to RGB. Pixels with alpha < 128 take img_palette[bg] (alpha >= 128 is
// opaque); an FVB source goes through the palette and its transparent color
// also becomes bg. 0, or -1 and errno: EINVAL (also a bg outside 0-15), EFBIG
// (over IMG_MAX_PIXELS, refused from the header before decoding), ENOMEM.
int img_decode(const void *data, size_t n, int bg, img_rgb *out);
void img_rgb_free(img_rgb *im);

// Decode at the smallest scale that still covers min_w x min_h (never smaller in
// either direction, never enlarged): a JPEG at 1/1, 1/2, 1/4 or 1/8, a PNG shrunk
// by any whole factor while it is read; GIF, BMP and FVB at full size. A
// progressive JPEG over ~0.4 megapixels comes at 1/8 whatever the minimum is (a
// preview: compare out->w with img_info). Alpha as img_decode. 0, or -1 and
// errno: EINVAL (as img_decode, also min_w or min_h under 1), EFBIG (over
// IMG_MAX_SOURCE_PIXELS for JPEG/PNG, over IMG_MAX_PIXELS for the rest), ENOMEM.
int img_decode_fit(const void *data, size_t n, int min_w, int min_h, int bg, img_rgb *out);

// Scale down by area averaging to fit max_w x max_h, keeping the aspect ratio
// (each side at least 1 px). A picture that fits is copied as is.
// 0, or -1 and errno: EINVAL (a box under 1x1 or an empty picture), ENOMEM.
int img_fit(const img_rgb *in, int max_w, int max_h, img_rgb *out);

// To an FVB file in memory (malloc'd; free it with free()), no transparent
// color; RLE when that is smaller than raw. 0, or -1 and errno (ENOMEM).
int img_to_fvb(const img_rgb *im, img_dither d, void **fvb, size_t *n);

// All of the above: data -> FVB fitting max_w x max_h. An FVB source that
// already fits is copied unchanged (no requantizing). *w, *h: the result's
// size (may be NULL). Errors as img_decode.
int img_convert(const void *data, size_t n, int max_w, int max_h, int bg, img_dither d,
                void **fvb, size_t *fvb_n, int *w, int *h);

#endif
