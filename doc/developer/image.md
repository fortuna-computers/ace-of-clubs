# Image library

`<image.h>` turns an image file in memory (PNG, JPEG, GIF, BMP or FVB) into an
[FVB](formats.md#fvb-images) picture that fits a box, in the graphics card's 16
colors. It decodes, scales down, reduces the colors and encodes. It has no window
and no card calls: showing the result is the caller's (for example `wm_upload`,
see [wm_client.h](gui/wm-client.md)).

## Using it

Use it as a [shared library](shared-libraries.md), `image`
(`/sys/lib/libimage.so.1`, which needs `z`): `USES image` in CMake,
`ACE_USES = image` in make. Or, static, add `ACE_IMAGE` (the library's sources,
with the decoders and zlib) to the program's sources: `SOURCES` in CMake, a
prerequisite in make, as for [zlib](zlib.md). The header path is already in the
SDK's flags. Either way it is not the kernel's ABI. With the decoders it makes a program of about 160 KB.
`img_decode` keeps the whole picture in memory (3 bytes a pixel, in PSRAM) while it
works, so a 1-megapixel source needs about 3 MB; `img_decode_fit` (and so
`img_convert`) decodes a JPEG or PNG straight to the size needed. A 16 KB stack is
enough (`imgsmoke` runs with it).

```c
#define IMG_MAX_PIXELS (1024 * 1024)               // img_decode, GIF, BMP, progressive JPEG decoded by stb
#define IMG_MAX_SOURCE_PIXELS (50 * 1024 * 1024)   // JPEG and PNG through img_decode_fit

typedef enum { IMG_DITHER_FS, IMG_DITHER_ORDERED, IMG_DITHER_NONE } img_dither;

typedef struct {
    int w, h;
    unsigned char *rgb;   // 3 bytes per pixel, rows top to bottom, no padding
} img_rgb;

extern const unsigned char img_palette[16][3];   // the card's 16 colors
```

## Functions

- `int img_info(const void *data, size_t n, int *w, int *h)`: the size, read from
  the header only. Returns 0, or -1 with `errno` `EINVAL` (not an image it reads,
  or a broken header).
- `int img_decode(const void *data, size_t n, int bg, img_rgb *out)`: decodes to
  RGB. A pixel with alpha under 128 takes the color `img_palette[bg]` (alpha of
  128 or more is opaque, there is no blending). An FVB source goes through the
  palette and its transparent color also becomes `bg`. Free the result with
  `img_rgb_free`.
- `int img_decode_fit(const void *data, size_t n, int min_w, int min_h, int bg,
  img_rgb *out)`: decodes at the smallest scale that still covers `min_w` x `min_h`
  (the result is never smaller than that in either direction, and never larger than
  the source). A JPEG is decoded at 1/1, 1/2, 1/4 or 1/8 of its size straight into
  the result, so a 3264 x 2448 photo needs 1.5 MB at 1/4 instead of 24 MB (about
  0.6 microseconds per source pixel: 1.7 s for that photo). A **progressive** JPEG
  over 400,000 pixels is a preview: only its first scan is read, giving 1/8 of the
  size whatever the minimum is (compare `out->w` with `img_info`'s width to tell).
  A PNG is read row by row and every N x N pixels are averaged into one while it
  is read (N the largest whole number that keeps the minimum, so the picture
  never exists at full size: 1920 x 1080 shrunk by 2 needs 0.8 MB, at about 1.6
  microseconds per source pixel). An **interlaced** PNG, a GIF, a BMP, an FVB and
  a progressive JPEG up to 400,000 pixels are decoded at full size as `img_decode`
  does, with its limit (1 megapixel). `min_w` or `min_h` under 1 is `EINVAL`. Alpha
  and `bg` as in `img_decode`.
- `void img_rgb_free(img_rgb *im)`: frees the pixels; safe to call twice.
- `int img_fit(const img_rgb *in, int max_w, int max_h, img_rgb *out)`: scales
  down by area averaging so the picture fits `max_w` x `max_h`, keeping the aspect
  ratio (each side stays at least 1 pixel). A picture that already fits is copied
  as is: it is never enlarged.
- `int img_to_fvb(const img_rgb *im, img_dither d, void **fvb, size_t *n)`:
  reduces to the 16 colors and encodes an FVB file in a `malloc`'d buffer (free it
  with `free`). There is no transparent color, so all 16 colors can appear. The
  file is RLE when that is smaller than raw.
- `int img_convert(const void *data, size_t n, int max_w, int max_h, int bg,
  img_dither d, void **fvb, size_t *fvb_n, int *w, int *h)`: all of the above in
  one call, decoding with `img_decode_fit`. `w` and `h` (either may be NULL) get the result's size. An FVB source
  that already fits comes back unchanged, without requantizing.

## Errors

Every function returns 0, or -1 with `errno`:

| `errno` | Meaning |
|---|---|
| `EINVAL` | not an image the library reads, a broken or truncated file, `bg` outside 0 to 15, or a box under 1 x 1 |
| `EFBIG` | the source has more than `IMG_MAX_PIXELS` (1 megapixel), or for a JPEG or PNG through `img_decode_fit`, more than `IMG_MAX_SOURCE_PIXELS` (50 megapixels); refused from the header, before decoding |
| `ENOMEM` | out of memory |

## What it reads

PNG, JPEG (baseline and progressive), GIF (the first frame only), BMP and FVB
(through the palette). Decoding is [JPEGDEC](https://github.com/bitbank2/JPEGDEC)
(`sdk/jpegdec/`) for JPEG and [libspng](https://libspng.org) (`sdk/spng/`, on
[zlib](zlib.md)) for non-interlaced PNG in `img_decode_fit`, and
[stb_image](https://github.com/nothings/stb) (`sdk/stb/`) for the rest, and for
everything in `img_decode`. Animated GIFs, 16-bit PNG detail and color profiles are not kept.

## Colors and dithering

The 16 colors are the card's palette (`img_palette`, the same as `sdk/ace.pal`).
The nearest color is the one with the smallest weighted squared distance
(red 2, green 4, blue 3). `img_dither` says what to do with the rest:

| Value | Result |
|---|---|
| `IMG_DITHER_FS` | Floyd-Steinberg error diffusion, rows alternating direction. Best for photos; the usual choice |
| `IMG_DITHER_ORDERED` | a fixed 4 x 4 pattern: stable between frames, coarser. A pixel that is already a palette color stays it |
| `IMG_DITHER_NONE` | the nearest color only: flat bands, right for logos and drawings |

The result is the same on every run.

## Example

Convert a file to fit 320 x 240 and upload it as an image of the card. See
[wm_client.h](gui/wm-client.md) for the slot.

```c fragment
#include <image.h>
#include <wm_client.h>
#include <stdlib.h>

// `file` holds the bytes of a PNG, JPEG, GIF, BMP or FVB file.
int upload_picture(int slot, const void *file, size_t n)
{
    void *fvb;
    size_t fvb_n;
    int w, h;
    if (img_convert(file, n, 320, 240, 0, IMG_DITHER_FS, &fvb, &fvb_n, &w, &h) < 0)
        return -1;                        // errno says why
    int r = wm_upload(slot, fvb, fvb_n);  // then draw it w x h
    free(fvb);
    return r;
}
```

On the board, `imgsmoke -c W H FILE...` (in `/sys/tests`) runs `img_convert` and
prints the size, the FVB's bytes and the time. On the board an 800 x 600 JPEG converted to 320 x 240 takes well under a second, a 64 x 48 picture under 10 ms, a 3264 x 2448 photo to 640 x 480 about 2 s: convert once, not per frame.
