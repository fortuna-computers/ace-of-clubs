# 17.6b: the image library (`sdk/image/`)

## Goal
`<image.h>`: any supported image file in memory becomes an FVB picture that fits a box, in the card's 16 colors. Pure, host-tested; no UI, no card.

Needs 17.6a (`sdk/stb/`, its smoke figures approved by Andre).

## Decisions
- `.claude/modules/apps/image.md`, entry "Images in documents (17.6)": library, limits, conversion.
- Files: `sdk/image/image.h`, `image.c` (decode, info, convert), `image_scale.c` (area-average down-scaling), `image_quant.c` (palette, nearest color, dithering), `image_fvb.c` (FVB encode/decode); tests in `sdk/image/test/`. Recipe `ACE_IMAGE` = these sources + `ACE_STB`, in `sdk/ace.mk` and `sdk/ace-program.cmake`; `-I $(ACE_SDK)/image` in both include lists.
- API (exact):
  ```c
  #define IMG_MAX_PIXELS (1024 * 1024)   // larger sources: EFBIG

  typedef enum { IMG_DITHER_FS, IMG_DITHER_ORDERED, IMG_DITHER_NONE } img_dither;

  // An RGB picture, 3 bytes per pixel, rows top to bottom, no padding.
  typedef struct { int w, h; unsigned char *rgb; } img_rgb;

  // The card's 16 colors (sdk/ace.pal, index order).
  extern const unsigned char img_palette[16][3];

  // Size from the header only (PNG, JPEG, GIF, BMP, FVB). 0, or -1 and
  // errno: EINVAL (not an image we read, or a broken header).
  int img_info(const void *data, size_t n, int *w, int *h);

  // Decode to RGB; pixels with alpha < 128 take img_palette[bg] (alpha >= 128
  // is opaque). FVB input is decoded through the palette (its transparent
  // color also becomes bg). 0, or -1 and errno: EINVAL, EFBIG (over
  // IMG_MAX_PIXELS, refused from the header before decoding), ENOMEM.
  int img_decode(const void *data, size_t n, int bg, img_rgb *out);
  void img_rgb_free(img_rgb *im);

  // Scaled down by area averaging to fit max_w x max_h, keeping the aspect
  // ratio (each side at least 1 px); a picture that fits is copied as is.
  int img_fit(const img_rgb *in, int max_w, int max_h, img_rgb *out);

  // To an FVB file in memory (malloc'd), no transparent color; RLE when that
  // is smaller than raw. 0, or -1 and errno (ENOMEM).
  int img_to_fvb(const img_rgb *im, img_dither d, void **fvb, size_t *n);

  // All of the above: data -> FVB fitting max_w x max_h. An FVB source that
  // already fits is copied unchanged (no requantizing). *w, *h: the result's
  // size (may be NULL).
  int img_convert(const void *data, size_t n, int max_w, int max_h, int bg, img_dither d,
                  void **fvb, size_t *fvb_n, int *w, int *h);
  ```
- Nearest color: weighted squared RGB distance (red 2, green 4, blue 3). Floyd–Steinberg with serpentine rows, error in `int16_t` per channel, clamped. Ordered: Bayer 4x4 threshold added before the nearest-color pick.
- `img_palette` values: `sdk/ace.pal` lines 4-19 (the card's `fb_palette`); a comment says to change both together.
- FVB layout: `doc/developer/formats.md` "FVB images" (header 9 bytes, version 1, format 0 raw / 1 RLE, runs never cross rows, odd widths padded with a zero half byte). The FVB decoder in `image_fvb.c` (for FVB input and the tests) is the reverse.

## Steps
1. `image.h` and the four sources; recipes.
2. Host tests (`sdk/image/test/test_image.c`, entry in `test/host.mk`, built with `sdk/stb/stb_image.c`). They read the fixtures from 17.6a in `programs/tests/` (no copies).
3. `imgsmoke` (17.6a) gains `-c W H`: run `img_convert` to fit W x H and print `FILE: -> W' x H', FVB N bytes (raw|rle), N ms`. Board test `test/board/images.t` (no card needed): every fixture converts to the expected size; `big.jpg` into 320x240 keeps 4:3; a text file gives `error: ...` and exit 1.
4. Docs: new `doc/developer/image.md` (the header: each function, errors, limits, dithering, a short example converting a file and uploading it with `wm_upload`); link it from `doc/README.md`, `doc/developer/README.md` and `libs.md`; `formats.md`'s FVB section mentions that `<image.h>` makes FVB from PNG/JPEG/GIF/BMP on the board.
5. Code map in `.claude/modules/apps/image.md`; COVERAGE: `images.t`.

## Tests (host)
- Each fixture: `img_info` and `img_decode` give 64x48; `img.png` decoded pixels equal known values at three points (note them when making the fixture).
- A 1025 x 1024 BMP header (built in memory) gives EFBIG without allocating the pixels; a truncated PNG and a text file give EINVAL.
- Alpha: a committed fixture `sdk/image/test/alpha.png` (2x1 RGBA, red opaque, one pixel alpha 0; made like 17.6a's fixtures, command in `sdk/image/test/README`): the transparent pixel takes `img_palette[bg]`, the other stays red.
- Palette: an image of each exact palette color maps to that index with every dither mode.
- Dither: a 16x16 mid-gray (128,128,128) with NONE is one index; with FS and ORDERED it mixes indices and the mean luminance is within 10% of the source; the result is the same on every run.
- Fit: 64x48 into 32x32 is 32x24; into 100x100 unchanged; 1000x1 into 10x10 is 10x1; a 1x1000 column keeps 1 px width; area average of a 2x2 black/white checker into 1x1 is mid-gray.
- FVB: a solid 64x48 is RLE and smaller than raw; noise is raw; odd width (63) pads; encode then decode gives the same indices; runs never cross rows; FVB input that fits comes back byte for byte; a too-big FVB is scaled.

## Open
- The 1 MP cap and the color weights are provisional (OPEN_QUESTIONS "Images (17.6)").
