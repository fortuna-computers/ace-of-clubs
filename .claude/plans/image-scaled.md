# 16.50b-d Scaled image decode (`img_decode_fit`)

Shared plan of 16.50b, 16.50c and 16.50d (`/dev 16.50b+16.50c+16.50d`, one
commit each; the last deletes this file). Needs 16.50a (the decoders
vendored and measured): read its numbers in modules/apps/image.md
"2026-12-18, Scaled decode (16.50)" first. If 16.50a reported a surprise
(JPEGDEC not building as C, libspng unable to read rows), stop: this plan
assumed otherwise.

## Goal

Photos larger than 1 MP open in the Image Viewer, the Markdown view and
Gopher: JPEG and PNG are decoded straight to about the size shown, never at
full size.

## Decisions

modules/apps/image.md "2026-12-18, Scaled decode (16.50)". What the code
needs:

```c
// <image.h>
// Decode at the smallest scale that still covers min_w x min_h (never smaller):
// JPEG at 1/1, 1/2, 1/4 or 1/8, a progressive JPEG at 1/8,
// PNG shrunk while it is read; GIF and BMP at full size.
// Errors as img_decode; EFBIG now only past the new source limit.
int img_decode_fit(const void *data, size_t n, int min_w, int min_h, int bg, img_rgb *out);

#define IMG_MAX_SOURCE_PIXELS (50 * 1024 * 1024)  // JPEG/PNG through img_decode_fit
```

- `IMG_MAX_PIXELS` (1 MP) stays: `img_decode`, GIF, BMP, interlaced PNG,
  and the progressive JPEGs decoded by stb.
- Progressive JPEG: up to `IMG_PROGRESSIVE_FULL_MAX` pixels (from 16.50a's
  measurement, about 0.5 MP; private constant in `image_priv.h`) through stb
  at full size; larger through JPEGDEC at 1/8.
- Scale choice: the largest factor s in {1, 2, 4, 8} (JPEG) or any integer
  N >= 1 (PNG) with `ceil(w/s) >= min_w` and `ceil(h/s) >= min_h`. A
  min_w/min_h of 0 or less: EINVAL.
- Alpha: as `img_decode` (alpha < 128 takes `img_palette[bg]`).

## 16.50b: `img_decode_fit` with JPEG, `img_convert` on it

1. New file `sdk/image/image_jpeg.c`: JPEGDEC from memory at a scale, its
   draw callback writing RGB into `img_rgb` (convert JPEGDEC's pixel type
   to 3 bytes per pixel). Progressive detection from the header (SOF2).
2. `image.c`: `img_decode_fit` dispatches on the format (`img_info` already
   reads headers): JPEG to `image_jpeg.c` (or stb for small progressive),
   PNG to stb for now (16.50c replaces it), GIF/BMP/FVB as `img_decode`.
   Source limit check from the header first.
3. `img_convert` calls `img_decode_fit(max_w, max_h)` then `img_fit` as now.
4. `ACE_IMAGE` recipe includes `ACE_JPEGDEC`.
5. Tests (host, `sdk/image/test/test_image.c`; fixtures made with Pillow at
   build time or small files in `sdk/image/test/`):
   - 800x600 baseline JPEG: min 200x150 gives 200x150 (1/4); min 201x150
     gives 400x300 (1/2); min 800x600 gives 800x600; min 900x900 gives
     800x600 (never enlarged).
   - The result is never below the minimum in either direction (a 4:3 image
     with a 3:4 box).
   - Progressive JPEG over the threshold: 1/8; under it: full size.
   - Past `IMG_MAX_SOURCE_PIXELS` (header only, a crafted header): EFBIG.
   - `img_convert` results unchanged for the existing fixtures (existing
     tests pass).
6. Docs: `doc/developer/image.md` (the new function, limits per format).

## 16.50c: PNG read row by row

1. New file `sdk/image/image_png.c`: libspng progressive read from memory,
   rows to RGB (alpha to bg), every N rows and N columns averaged into one
   output row (one accumulator row of `ceil(w/N)` sums; the last block of a
   side may be shorter: average what it has). Interlaced PNG (Adam7): stb at
   full size with `IMG_MAX_PIXELS`.
2. `img_decode_fit` sends non-interlaced PNG there. `ACE_IMAGE` includes
   `ACE_SPNG` (and zlib).
3. Tests (host): a 640x480 gradient PNG at N = 1, 2, 3 against stb +
   `img_fit` of the same file: each pixel within 8 per channel; odd sizes
   (641x481 at N = 2: 321x241); RGBA with transparent pixels takes bg;
   grayscale and palette PNGs; an interlaced PNG still decodes (stb).
4. Docs: `doc/developer/image.md`.

## 16.50d: Image Viewer, messages, board test

1. `programs/wm/imgview/imgview.c:277`: `img_decode_fit` with the card's
   screen size as the minimum (the size the WM reports; 640x480 today)
   instead of `img_decode`. Keep the status line's source size from
   `img_info`.
2. Refusal messages (`imgview.c`, `gopherwin.c`, `ui_md_files.c`; grep
   "megapixel"): EFBIG says the limit for that format (e.g. "too large:
   over 50 megapixels" for JPEG/PNG, "over 1 megapixel" for GIF/BMP).
3. Board fixtures (`programs/tests/imgsmoke/make_fixtures.py`): smooth
   gradients, so the files stay small enough for the ROM:
   `photo.jpg` (3264x2448 baseline), `photop.jpg` (1280x853 progressive),
   `wide.png` (1920x1080). Add them to the ROM where the other fixtures are.
4. `test/board/images.t`: each opens with `imgsmoke -c 640 480` and keeps
   its aspect ratio.
5. Docs: `doc/user/apps/gui/imgview.md`, `mdview.md`, `gopher.md` (picture
   limits), `doc/developer/image.md`; COVERAGE "images.t"; module Code map
   (`image_jpeg.c`, `image_png.c`, `sdk/jpegdec/`, `sdk/spng/`). Delete this
   plan; TASKS annotation.

## Open

- Wide characters of the format zoo (CMYK JPEG, 16-bit PNG): whatever the
  decoders do; record what 16.50a/b saw.
