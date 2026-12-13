# Plan: 9.10a Pixel editor, the pure core (`programs/pixed/`)

## Goal
The host-tested core of the pixel editor: an image buffer, FVB read and
write, the drawing tools, flips and canvas size, inverse-step undo, and the
text helpers (size parsing, status line, title, fit zoom). No UI, no WM.
One layer, one tested commit. Effort M. The program (9.10b,
`pixed-app.md`) builds on it.

## Decisions
See `modules/apps/pixed.md`, Decisions, "Pixel editor (9.10)". What the code
needs beyond it:

- FVB format: `../fortuna-graphics-card/doc/modules/images.md` ("Image
  format"). Header 9 bytes little endian: `"FB"`, version (1), width u16,
  height u16, transparent (0-15 or 255), format (0 raw, 1 RLE). Raw: two
  pixels a byte, first in the high nibble, each row padded to a whole byte.
  RLE: byte = (count-1) << 4 | color, runs never cross a row. The card's
  own code (`../fortuna-graphics-card/src/images/fvb.[ch]`) is the
  reference for edge cases; read it, don't copy it in (separate project).
- All in plain C99, no `sdk/ui` includes; `stdint`, `stdlib`, `string`,
  `stdio` (file part only).

```c
// px_image.h
#define PX_MAX_W 640
#define PX_MAX_H 480
#define PX_NO_TRANSPARENT 255
typedef struct {
    int w, h;
    uint8_t transparent;   // 0-15 or PX_NO_TRANSPARENT
    uint8_t *pix;          // w * h bytes, 0-15, row-major
} px_image;
int  px_image_init(px_image *im, int w, int h, int color);  // -1: EINVAL (size, color), ENOMEM
void px_image_free(px_image *im);
int  px_get(const px_image *im, int x, int y);              // -1 outside
void px_set(px_image *im, int x, int y, int color);         // outside: nothing

// A changed area, for invalidation and undo. Empty: w == 0.
typedef struct { int x, y, w, h; } px_rect;

// px_fvb.h
// Decode a whole FVB file. err gets a short reason: "not an FVB file",
// "FVB version N is not supported", "format N is not supported",
// "transparent color N is not valid", "WxH is over 640x480",
// "empty image", "data too short", "an RLE run crosses a row",
// "extra data after the image". 0, or -1 (im untouched).
int px_fvb_decode(const uint8_t *buf, size_t n, px_image *im, char *err, size_t errsize);
// Encode: version 1, raw or RLE whichever is smaller (raw on a tie);
// *out malloc'd. 0, or -1 and errno (ENOMEM).
int px_fvb_encode(const px_image *im, uint8_t **out, size_t *n);
// px_file.c: whole-file load/save around the two above; err names the
// reason (strerror, or decode's text). Load refuses files over
// 9 + 320 * 480 bytes (the raw maximum) before reading. Save: open
// O_WRONLY|O_CREAT|O_TRUNC, write all, close (its error counts).
int px_load(const char *path, px_image *im, char *err, size_t errsize);
int px_save(const char *path, const px_image *im, char *err, size_t errsize);

// px_tools.h: all clip to the image and return the changed area's bounds
// (px_rect; the bounds of what was drawn, even if colors didn't change).
px_rect px_line(px_image *im, int x0, int y0, int x1, int y1, int color);   // Bresenham, both ends
px_rect px_rectangle(px_image *im, int x0, int y0, int x1, int y1, int color, bool fill); // corners any order
px_rect px_fill(px_image *im, int x, int y, int color);  // 4-connected, explicit stack (no recursion); same color or outside: empty
void    px_flip(px_image *im, bool horizontal);
int     px_canvas_size(px_image *im, int w, int h, int color); // top-left anchor; -1 EINVAL/ENOMEM, im untouched

// px_undo.h
typedef struct px_undo px_undo;
px_undo *px_undo_new(void);           // PX_UNDO_STEPS 100, PX_UNDO_BYTES (1 << 20)
void px_undo_free(px_undo *u);
void px_undo_clear(px_undo *u);
// Before a pixel edit: save the old pixels of r (call px_undo_pixels with
// the area the tool *will* touch; for strokes, see below). Drops redo.
int  px_undo_pixels(px_undo *u, const px_image *im, px_rect r);
int  px_undo_flip(px_undo *u, bool horizontal);
int  px_undo_transparent(px_undo *u, uint8_t old);
int  px_undo_canvas(px_undo *u, const px_image *before);  // keeps the old image only when it shrinks (w or h smaller)
// Apply the newest step's inverse; it moves to the redo list (as its own
// inverse). Returns the changed area (whole image for canvas/flip), or
// w == 0 and nothing done when there is none.
px_rect px_undo_undo(px_undo *u, px_image *im);
px_rect px_undo_redo(px_undo *u, px_image *im);
bool px_undo_can_undo(const px_undo *u);
bool px_undo_can_redo(const px_undo *u);

// px_text.h
int  px_parse_size(const char *s, int *w, int *h);   // "32x32", " 32 X 32 "; 1..640 x 1..480; -1 else
int  px_fit_zoom(int img_w, int img_h, int view_w, int view_h); // largest of 1,2,4,8,16 that fits, else 1
void px_status(char *out, size_t size, int x, int y, int color, int w, int h, int zoom);
     // "12, 7 | color 9 | 32x32 | 8x"; x < 0: "  | 32x32 | 8x" form without position and color
void px_title(char *out, size_t size, const char *path, bool modified);  // "*name - Pixel Editor", "Untitled"
```

- Strokes and undo: the program grows one undo step through a whole drag.
  Simplest form, used by 9.10b: at mouse down keep a copy of the image
  (`stroke_base`); at mouse up compute the stroke's bounding rect and call
  `px_undo_pixels(u, &stroke_base, r)` (the *old* pixels come from the base
  copy). So `px_undo_pixels` takes the image to read old pixels from, as
  above. Line and rectangle redraw from `stroke_base` on every move
  (rubber band).
- Packed storage: steps keep pixels 4 bpp (two a byte); a canvas step that
  shrinks keeps the whole old image the same way.
- Eviction: when a push takes the history over either limit, drop the
  oldest steps until under (the newest stays even if alone over 1 MB).
- Redo steps are built by the undo itself (swap): undoing a pixel step
  swaps the saved pixels with the image's and the step, now holding the
  newer pixels, goes on the redo list; redo swaps back.

## Steps
1. `programs/pixed/`: `px_image.[ch]`, `px_fvb.[ch]`, `px_file.c` (decl in
   `px_fvb.h`), `px_tools.[ch]`, `px_undo.[ch]`, `px_text.[ch]`. No
   `pixed.c` yet and nothing in `rom.cmake` (9.10b adds the program).
2. Host tests `programs/pixed/test/test_pixed.c`, a target in
   `kernel/Makefile` like `test_settings` (`kernel/Makefile:278-281`), run by
   `make test`.
3. Create the Code map in `modules/apps/pixed.md` (file -> one line each).
4. `make test`; commit; delete this plan; update the 9.10 row in `TASKS.md`
   (a ✅ done note for a, b still planned).

No `doc/` page in this task (the user page comes with the program, 9.10b).
No board test (nothing runs on the board yet).

## Tests (host)
- `px_image_init`: 1x1, 640x480 ok; 0x5, 641x1, 1x481, color 16 -> EINVAL.
- FVB round trips: random 13x7 (odd width) image -> encode -> decode equal,
  both raw and RLE chosen (a flat image picks RLE, noise picks raw; check the
  format byte); transparent 255 and 5 kept; 1x1; 640x480 flat.
- Decode the exact bytes of a hand-written small file in each format (a 3x2
  raw with the padding nibble, a 3x2 RLE with a 16-pixel run split rule: a
  20-wide row of one color = runs 16 + 4).
- Decode errors, each with its message: bad magic, version 2, format 2,
  transparent 16, 0 width, 641 width, short raw data, RLE run past the row
  end, RLE data ending mid-image, trailing bytes, n < 9.
- Encode: a 17-pixel run splits 16 + 1; runs stop at row ends; tie picks raw.
- `px_load`/`px_save` on a temp file (`mkstemp`): round trip; a missing
  file's err names ENOENT's text; a too-big file refused before reading.
- `px_line`: horizontal, vertical, diagonal, steep, single point, both ends
  set, partly outside (clipped, bounds clipped), fully outside (empty rect).
- `px_rectangle`: outline vs fill, reversed corners, 1-wide, clipped.
- `px_fill`: enclosed area only (a ring), same color (empty, no change),
  whole 640x480 image (no stack overflow; time it once by eye), diagonal
  gaps not crossed (4-connected).
- `px_flip` H and V twice = identity; odd sizes.
- `px_canvas_size`: grow fills with color, shrink keeps top-left, EINVAL
  for 0 or over max (image untouched).
- Undo: pixel step undo/redo restores exactly; three steps undone in order
  then redone; a new step after undo drops redo; flip and transparency
  steps; canvas grow then undo (size back), canvas shrink then undo
  (cut pixels back); 101 steps -> oldest gone, 100 undos possible; one step
  over 1 MB (a 640x480 clear twice...: check the newest always stays and
  older ones go); undo with an empty history returns w == 0.
- `px_parse_size`: `32x32`, `1X1`, ` 640 x 480 `; `0x5`, `641x1`, `32`,
  `x32`, `32x`, `a x b`, `32x32x`, "" -> -1.
- `px_fit_zoom`: 32x32 in 400x300 -> 8; 640x480 in 400x300 -> 1; 1x1 -> 16.
- `px_status`, `px_title`: the forms above.

## Open
- Repaint speed is 9.10b's (OPEN_QUESTIONS "Pixel editor (9.10)").
