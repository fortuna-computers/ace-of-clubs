# Image Viewer (`programs/wm/imgview/`, task 9.26)

A window program that shows one picture (PNG, JPEG, GIF, BMP, FVB, `.fvb.gz`) fitted to its window in the card's 16 colors, on the image library ([image.md](image.md), `<image.h>`). C on `sdk/ui`. What it does for users: `doc/user/apps/gui/imgview.md` (written by 9.26).

## Code map

(Written by 9.26.)

## Decisions

- **2026-12-17, Image viewer (9.26).** Andre's choices:
  - **Fit to window only:** no zoom or pan. Zooming would mean re-converting a region each time, since a 1-MP picture is 512 KB at 4 bpp and the card has 520 KB in all. The source is decoded once and kept as RGB in PSRAM. A resize re-runs only fit + dither, debounced. Pictures smaller than the window show at 1:1, centered.
  - **Files sends every image to the viewer, FVB included** (`.png .jpg .jpeg .gif .bmp .fvb .fvb.gz`), and the viewer has **File → Edit in Pixel Editor** (FVB files only), which starts `pixed PATH`. Why: one place to look at pictures, with editing one step away, and Files has no "Open with".
  - Details (defaults sheet, accepted): name `imgview`, Start menu "Image Viewer"; transparency blends onto the theme's `UI_COLOR_FACE` index; a View menu with the dithering mode (Floyd–Steinberg default, Ordered, None); Previous/Next picture in the same folder (Left/Right, PgUp/PgDn; name order ignoring case, wraps around, folder read again on each step); a status line with the sizes and the dithering; open errors in a message box that keep the previous picture; on `ENOMEM` from `wm_upload`, one retry at half the size, then a "Not enough graphics memory" text in the window.
