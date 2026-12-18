# Plan: raise the image size limit (16.50)

Andre's report (2026-12-18): a normal web photo, 1280x853 (1.09 MP), is refused with "larger than 1 megapixel".

## Decision (Andre, 2026-12-18)

**Measure, then raise `IMG_MAX_PIXELS`.** No new decoder and no patch of `stb_image.h` (rejected: a second JPEG decoder such as TJpgDec/picojpeg, which is a new dependency and cannot do progressive JPEG; a scaled IDCT inside our stb copy, which breaks "upstream unchanged"). A scaled decode stays a possible later task if the new limit proves too low (12 MP camera photos still fail).

## Why the limit exists

`stb_image` decodes the whole picture before we can scale it. `img_decode` (`sdk/image/image.c`) asks for 4 channels (`stbi_load_from_memory(..., 4)`), so the peak is the RGBA buffer (4 B/px) plus the decoder's own buffers (JPEG: about 3 B/px of components, more for progressive) plus the RGB copy kept after the in-place conversion. That is roughly 7-8 B/px at the peak; **never measured** (image.md decisions: "the peak while decoding was not measured"). 1 MP was chosen as a safe guess.

## Steps

1. **Measure** (on the board, with `imgsmoke`): add a way to see the peak PSRAM use while decoding, e.g. `imgsmoke -m FILE` printing the free heap (`heap_caps` through whatever the SDK exposes; if nothing does, use `/proc` or the `free` program's source) before, and the smallest seen during, `img_decode`. Fixtures to test: a baseline JPEG, a progressive JPEG and a PNG, each at about 1, 2, 4 and 8 MP (generate in `make_fixtures.py`; keep them out of the ROM, put them on the SD card or generate at test time). Record the bytes per pixel for each format in `modules/apps/image.md`.
2. **Set the limit** from the result. Rule: the worst format's peak at the limit must leave at least half of the free PSRAM while the WM and a Gopher/Image Viewer window are running. Expect 3-4 MP (2048x1536 = 3.1 MP). Change `IMG_MAX_PIXELS` in `sdk/image/image.h`; take the value from one place everywhere else.
3. **Reduce the peak if it is cheap** (optional, only if step 1 shows a clear waste): ask stb for 3 channels instead of 4 for opaque formats (JPEG is always opaque, so `stbi_load_from_memory(..., 3)` skips the RGBA buffer and the in-place conversion). PNG/GIF keep 4 for alpha. Do it only if it keeps `img_decode` simple.
4. **Messages**: `imgview.c:250` and `gopherwin.c:716` say "larger than 1 megapixel"; make them say the real limit (build the text from `IMG_MAX_PIXELS`, or say "too large to open (limit N megapixels)").
5. **Tests**: `sdk/image/test/test_image.c:96` (the EFBIG case builds a BMP just over the limit: follow the constant, don't hardcode); board `images.t` (`COVERAGE.md` "imgsmoke"): add a case just under and one just over the new limit if a fixture is cheap; the 1280x853 JPEG from the report is a good regression (generate it, don't vendor a download).
6. **Docs**, same commit: `doc/developer/image.md` (lines 16, 20, 63), `doc/user/apps/gui/imgview.md:53`, `doc/user/apps/gui/mdview.md:30`, `doc/user/apps/gui/gopher.md` (picture limits); `.claude/modules/apps/image.md` (Limits decision: add a dated decision with the measured numbers; the 2026-12-17 one stays as history), `.claude/OPEN_QUESTIONS.md:226` (limits line), `.claude/COVERAGE.md`.

## PNG (Andre, 2026-12-18: same refusal)

The check is format-independent (`img_decode` refuses from the header), so PNGs fail at the same 1 MP. Their peak is likely worse than JPEG's: stb inflates the whole image (w*h*channels plus one filter byte per row), un-filters, then expands to RGBA, so measure PNG separately in step 1. Target: the limit must at least admit **1920x1080 (2.07 MP)**, since screenshots and wallpapers are the common PNGs; if PNG cannot reach that, say so and consider a per-format limit (PNG lower than JPEG) rather than one number.

## Out of scope

Scaled JPEG decode (1/2, 1/4, 1/8), streaming decode, a lower-memory path for PNG, animated GIFs.

## Risks

- A photo at the limit can fail with `ENOMEM` when the heap is fragmented (PSRAM is shared); `img_decode` already reports it as `ENOMEM`, and the viewers show it. Check that each shows a readable message, not "larger than...".
- The Markdown view keeps up to 192 KB of FVB data per view (OPEN_QUESTIONS:226), after scaling: unaffected by the source limit.
