# Images (`sdk/stb/`, `sdk/image/`, task 17.6)

Turns image files (PNG, JPEG, GIF, BMP, FVB) into FVB pictures for the graphics card: decode, scale down, reduce to the 16 colors, encode. Pure C, no UI and no card calls; the Markdown view (`sdk/ui/md/`, `markdown.md`) shows the results, and Gopher (17.1g), the HTML widget (17.3) and an image viewer (9.26) will use it. Behavior: `doc/developer/image.md` (written by 17.6b).

## Code map

(Written by 17.6a and extended by each 17.6 subtask.)

## Decisions

- **2026-12-17, Images in documents (17.6).** Andre's choices:
  - **Decoder: `stb_image`** (public domain, one vendored header in `sdk/stb/`), built with only PNG, JPEG, GIF and BMP and decoding from memory only (no stdio). Why: one file for every format the web and Gopher use, progressive JPEG included; it allocates freely, which PSRAM allows. Rejected: lodepng + TJpgDec + gifdec (three APIs, no progressive JPEG).
  - **Its own library, `sdk/image/`** (`<image.h>`, recipe `ACE_IMAGE`), not part of `sdk/ui`: programs without a window (a future `img2fvb`, the game library) can convert too. The UI only takes FVB.
  - **Limits:** a source over 1 megapixel is refused (`EFBIG`): `stb_image` decodes the whole picture to RGB first (1 MP is 3 MB). GIF: the first frame only.
  - **Conversion:** scale down only, keeping the aspect ratio, by area averaging; the 16 colors of `sdk/ace.pal` (the card's `fb_palette`); Floyd–Steinberg dithering by default, ordered (Bayer 4x4) or none by a flag; alpha under 128 blends onto a background index the caller gives (FVB's transparent index is not used: all 16 colors may be needed); the FVB is RLE when that is smaller.
  - **Images in the Markdown view** (the widget's side): `markdown.md`, "Images in the Markdown view (17.6c)".
  - **Out of scope:** a Lua binding, animated GIFs, the image viewer (9.26), an `img2fvb` tool.
