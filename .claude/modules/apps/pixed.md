# Pixel editor (`/sys/wm/pixed`, task 9.10)

A GUI pixel art editor for the card's image format, FVB (4 bpp, the card's 16 fixed colors, one optional transparent index; spec in `../fortuna-graphics-card/doc/modules/images.md`), so a picture made here shows on the card unchanged. C on `sdk/ui`. In the Start menu; the file manager opens `.fvb` files with it. Built in two tasks: 9.10a the pure core (done), 9.10b the program (`plans/pixed-app.md`). What it does for users: `doc/user/apps/gui/pixed.md` (written by 9.10b).

## Code map

`programs/wm/pixed/` (9.10a, the core; 9.10b adds the program files). No UI includes; host test `test/test_pixed.c` (`make test`).

- `px_image.[ch]`: the pixel buffer (`px_image`, one byte a pixel), `px_rect`, `px_get`/`px_set`.
- `px_fvb.[ch]`: FVB v1 decode (error texts) and encode (raw or RLE, the smaller).
- `px_file.c`: `px_load`/`px_save`, whole files, gzipped for a `.gz` name (zlib; 9.10c; declared in `px_fvb.h`).
- `px_tools.[ch]`: line, rectangle, scanline flood fill, flip, canvas size; each returns the changed bounds.
- `px_undo.[ch]`: inverse-step undo/redo (pixels packed 4 bpp, flip, transparency, canvas). Note `px_undo_canvas(u, before, new_w, new_h, color)` and `px_undo_pixels(u, old_image, rect)`.
- `px_text.[ch]`: size parser, fit zoom, status line, window title.
- `px_runs.[ch]`: splits a row into same-color runs (transparent = -1) for the canvas; host-tested.

The program (9.10b), UI code, not host-tested:
- `pixed.h`: `px_doc` (image, undo, path, modified, tool, colors, zoom, grid), shared by the widgets and `pixed.c`.
- `pixed.c`: main, window layout, menus (resent only when a state flips), file commands, image commands, preview upload, zoom and scroll.
- `px_canvas.[ch]`: the canvas widget (paint, strokes, hooks `edited/pointer/picked/scrolled`).
- `px_palette.[ch]`: the 16 swatches and the primary/secondary pair.

## Decisions

- **2026-12-13, Pixel editor (9.10).** (Andre.)
  - **Everything in the program** (`programs/wm/pixed/`): a pure, host-tested core (image buffer, FVB read/write, tools, undo, text helpers) and a private custom widget proc for the zoomed grid. No `ui_pixels` library widget and no shared `sdk/` FVB module: only one user today; move them into the library when a second one appears (an icon editor, a Lua binding). The games' `common/pixmap.c` only writes FVB from text maps and stays as it is.
  - **Palette = the card's 16 fixed colors** (a hardware DAC, card DECISIONS 2026-11-27): no palette editing. A strip of 16 swatches; left click = primary color, right click = secondary; two overlapping squares show the pair; the transparent index carries a small "T".
  - **Transparency as FVB has it**: at most one index is transparent (header byte 0-15, or 255 none). Its pixels show as a checkerboard. Image > "Transparent: Primary Color" / "No Transparency". No eraser: paint with the transparent color.
  - **Size** 1x1 to 640x480 (the card's screen). New asks `WxH` in an input box (default `32x32`); `pixed [file]`, a missing file = a new image with that name at the default size.
  - **Tools**: Pencil, Line, Rectangle, Filled Rectangle, Fill (4-connected flood), Pick (eyedropper); left button paints the primary color, right the secondary. Chosen by a column of tool buttons and a Tools menu (radio items).
  - **Zoom** 1, 2, 4, 8, 16, 32x (Ctrl+= / Ctrl+-); a new or opened image starts at the largest zoom that fits the view, at most 16x; scroll bars when it doesn't fit. View > Grid (default on) draws pixel lines at 4x and above.
  - **Drawing the grid**: rectangles, same-color runs of a row merged, only the visible part; during a stroke only the changed cells are invalidated. (The card can't scale images.) Repaint speed on noisy images: OPEN_QUESTIONS "Pixel editor (9.10)".
  - **Preview**: 1:1 in the side panel, the image encoded to FVB and uploaded into an owned card slot (`wm_upload`) when a stroke or command ends (again on `UI_LOST`), shown by a `ui_image` widget; larger than the panel: its centered part.
  - **Undo by inverse steps**, not whole-image snapshots (Andre): a step keeps only what reverses it: pixel edits (strokes, fill, clear) the bounding rectangle of the change with its old pixels (packed 4 bpp; undo swaps them in and the swapped-out pixels become the redo step); flips nothing (self-inverse); transparency the old index; canvas size the old size and, when it shrinks, the old image. At most 100 steps and 1 MB of saved pixels (oldest go; the newest is always kept); a new edit drops redo. Why: a pencil stroke costs bytes, not 150 KB.
  - **Image menu**: Canvas Size... (input box `WxH`; crops or extends from the top-left, new area in the secondary color), Flip Horizontal, Flip Vertical, Clear (to the secondary color), the two transparency items. No rotate.
  - **Menus**: File (New, Open, Save, Save As, Exit), Edit (Undo, Redo), View (Zoom In, Zoom Out, Grid, Status Bar), Tools, Image, Help (About). The unsaved-changes prompt as Notepad (modules/apps/notepad.md).
  - **Files**: file dialog (9.2.21), filter `FVB images|*.fvb|All files|*`. Save writes version 1, raw or RLE whichever is smaller (raw on a tie), as `fvb-convert`; saved in place (truncate and write). Open accepts version 1, format 0 or 1; anything else, or over 640x480, an error box naming the file and the reason.
  - **Status bar**: `12, 7 | color 9 | 32x32 | 8x` (position blank outside the image; color = the pixel under the pointer).
  - **Left out**: Lua binding, selection and clipboard, text tool, rotate, PNG import/export (`fvb-convert` on the PC), several windows, remembered settings.
  - Why: Andre's picks (2026-12-13); the program shell on Notepad's model.

- **2026-12-13, Gzipped images (9.10c).** pixed reads and writes `.fvb.gz` through zlib (`sdk/zlib/`, coreutils.md "gzip, gunzip and tar (3.15)"), in the core's `px_load`/`px_save`. The name decides: a path ending in `.gz` is saved gzipped, any other plain; loading always goes through `gzopen`, which reads gzip and plain alike. No "Compress" option. Why: the suffix is what `gzip`/`gunzip` use (least surprise); the core stays host-testable. Andre's choice (mdview's `.md.gz` dropped with the plain docs: DECISIONS "Documentation on the device (9.12a)").

## Open questions

OPEN_QUESTIONS "Pixel editor (9.10)".
