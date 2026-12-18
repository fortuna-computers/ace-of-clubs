# Images (`sdk/stb/`, `sdk/image/`, task 17.6)

Turns image files (PNG, JPEG, GIF, BMP, FVB) into FVB pictures for the graphics card: decode, scale down, reduce to the 16 colors, encode. Pure C, no UI and no card calls; the Markdown view (`sdk/ui/md/`, `markdown.md`) shows the results, and Gopher (17.1g), the HTML widget (17.3) and an image viewer (9.26) will use it. Behavior: `doc/developer/image.md` (written by 17.6b).

## Code map

(Written by 17.6a and extended by each 17.6 subtask.)

- `sdk/stb/stb_image.h`: upstream v2.34, unchanged. `sdk/stb/stb_image.c`: the one compiled unit (only PNG/JPEG/GIF/BMP, memory only, no HDR/SIMD/asserts/thread-locals). `sdk/stb/README.ace`: version, commit, how to update.
- Recipe `ACE_STB` in `sdk/ace.mk` and `sdk/ace-program.cmake` (`-I sdk/stb` in both); `ACE_IMAGE` (17.6b) includes it.
- `sdk/image/`: `image.h` (the API), `image_priv.h`, `image.c` (stb decode, alpha to the background color, `img_convert`), `image_scale.c` (`img_fit`, area average with integer overlaps), `image_quant.c` (palette, nearest color, FS / ordered / none), `image_fvb.c` (FVB encode/decode); `test/test_image.c` (host, `test_image` in `test/host.mk`), `test/alpha.png` with its README. Recipe `ACE_IMAGE` in `sdk/ace.mk` and `sdk/ace-program.cmake` (`-I sdk/image` in both). Behavior: `doc/developer/image.md`.
- `programs/tests/imgsmoke/` (`imgsmoke FILE...` and `imgsmoke -c W H FILE...` (`test/board/images.t`), `make_fixtures.py`, `README`): the smoke program, in `/sys/tests`, with the fixtures `programs/tests/img.{png,jpg,gif,bmp}`, `imgp.jpg` (progressive), `big.jpg` (800x600). `rom.cmake`: stack 16 KB, `program_sources_imgsmoke`.

## Decisions

- **2026-12-17, Images in documents (17.6).** Andre's choices:
  - **Decoder: `stb_image`** (public domain, one vendored header in `sdk/stb/`), built with only PNG, JPEG, GIF and BMP and decoding from memory only (no stdio). Why: one file for every format the web and Gopher use, progressive JPEG included; it allocates freely, which PSRAM allows. Rejected: lodepng + TJpgDec + gifdec (three APIs, no progressive JPEG).
  - **Its own library, `sdk/image/`** (`<image.h>`, recipe `ACE_IMAGE`), not part of `sdk/ui`: programs without a window (a future `img2fvb`, the game library) can convert too. The UI only takes FVB.
  - **Limits:** a source over 1 megapixel is refused (`EFBIG`): `stb_image` decodes the whole picture to RGB first (1 MP is 3 MB). GIF: the first frame only.
  - **Conversion:** scale down only, keeping the aspect ratio, by area averaging; the 16 colors of `sdk/ace.pal` (the card's `fb_palette`); Floyd–Steinberg dithering by default, ordered (Bayer 4x4) or none by a flag; alpha under 128 blends onto a background index the caller gives (FVB's transparent index is not used: all 16 colors may be needed); the FVB is RLE when that is smaller.
  - **Images in the Markdown view** (the widget's side): `markdown.md`, "Images in the Markdown view (17.6c)".
  - **As measured (17.6a, 2026-12-17, on the board):** the program links against the ABI unchanged (no symbol added). The 64x48 fixtures decode in 0-5 ms (PNG 0, BMP 1, GIF 2, JPEG 3, progressive JPEG 5); `big.jpg` (800x600, 87 KB) in 408 ms. The pixels kept are w*h*3 (the decoder's own buffers are freed); the peak while decoding was not measured. `imgsmoke` used 9.4 KB of its 16 KB stack (with `big.jpg`) and is 36 KB (`mp3smoke`: 24 KB). **Gotcha:** stb_image v2.34 keeps its error text in a `_Thread_local`, which makes a TLS segment the loader refuses (`Exec format error`, no log line): `STBI_NO_THREAD_LOCALS` is set, so `stbi_failure_reason()` is a plain global (fine while one thread decodes at a time). GIF reports 4 channels in `info` (it carries alpha); we ask for 3. No warning had to be silenced.
  - **Out of scope:** a Lua binding, animated GIFs, the image viewer (9.26), an `img2fvb` tool.
- **2026-12-18, Scaled decode (16.50).** (Andre.) Raising the 1 MP limit was measured (16.50, queue 2026-12-18) and can't work: a 1280x853 baseline JPEG peaks at ~6 MB of the 6.7 MB free PSRAM, progressive JPEG and PNG fail at that size. So JPEG and PNG are decoded straight to about the size shown:
  - **Decoders:** JPEGDEC (bitbank2, Apache-2.0; scaled 1/2, 1/4, 1/8; progressive DC-only at 1/8) in `sdk/jpegdec/`, libspng (BSD-2, row-by-row read) in `sdk/spng/` on our zlib; upstream files unchanged, as stb. Rejected: TJpgDec (no progressive), a scaled IDCT in our stb copy (breaks "upstream unchanged"), our own PNG row decoder.
  - **API:** one new function, `img_decode_fit` (decode to the smallest scale that still covers a minimum size); `img_convert` uses it; the Image Viewer calls it with the screen size (it has no zoom). `img_decode` unchanged.
  - **Limits:** JPEG/PNG sources up to 50 MP (refused from the header past that); progressive JPEG up to ~0.5 MP through stb at full size, larger at 1/8; GIF, BMP and interlaced PNG stay on stb with 1 MP.
  - **PNG shrink:** by the largest whole factor N keeping the minimum, N rows and columns averaged while reading (one accumulator row).
