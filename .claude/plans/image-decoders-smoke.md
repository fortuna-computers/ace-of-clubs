# 16.50a Scaled image decoders: smoke test (JPEGDEC, libspng)

Watched item: it ends with a report to Andre, not with a feature. Don't put
it in an unattended queue.

## Goal

Vendor JPEGDEC and libspng in `sdk/`, build them for the board, and measure
on the board what they decode and how much memory they peak at, before
16.50b-d build on them. Stop and report.

## Decisions

modules/apps/image.md "2026-12-18, Scaled decode (16.50)". What the code
needs:

- `sdk/jpegdec/`: upstream https://github.com/bitbank2/JPEGDEC (Apache-2.0),
  newest commit on master. The C core is in `src/` (`jpeg.inl`, `JPEGDEC.h`;
  `JPEGDEC.cpp` is the Arduino C++ wrapper: not used). Our one compiled unit
  `sdk/jpegdec/jpegdec.c` includes the core, as `sdk/stb/stb_image.c` does
  for stb. If the core can't build as C without editing upstream files,
  stop and report (a patch of upstream is Andre's call).
- `sdk/spng/`: upstream https://github.com/randy408/libspng (BSD-2), newest
  release: `spng.c`, `spng.h`, built against our `sdk/zlib` (not miniz).
- Each gets a `README.ace` like `sdk/stb/README.ace`: version, commit, date,
  license, "upstream files unchanged", how to update. Recipes `ACE_JPEGDEC`
  and `ACE_SPNG` in `sdk/ace.mk` and `sdk/ace-program.cmake`, as `ACE_STB`.
  Adding them is approved (Andre, 2026-12-18).

## Steps

1. Start from the stash "queue: 16.50 skipped" (`git stash list`, `git stash
   pop` it): `imgsmoke -m` / `-m3` measure the peak PSRAM of an stb decode.
   Its report (`.claude/QUEUE_REPORT.md` "16.50", or the 16.50 commit's
   absence: read the stash) explains the fixtures: made with Pillow on the
   PC, fetched to `/sd/tmp` with `fetch` from `python3 -m http.server`.
2. Vendor both libraries (Decisions). Build `imgsmoke` with them
   (`rom.cmake`: `program_sources_imgsmoke`). Check the program still links
   against the ABI unchanged (`symbols.txt`; a missing libc symbol is a
   finding to report, not to add silently).
3. Add to `imgsmoke`:
   - `-j SCALE FILE` (1, 2, 4, 8): JPEGDEC decode at that scale into an RGB
     buffer; prints the result size, the time and the peak (same method as
     `-m`). For a progressive file, what JPEGDEC does (DC-only at 1/8?
     refused at other scales?).
   - `-p N FILE`: libspng row-by-row decode (`spng_decode_row` /
     progressive read), averaging N rows and N columns into one; prints the
     result size, time, peak. Also try an interlaced PNG: does row reading
     work, in which order do rows come?
4. Measure on the board, fixtures as in step 1: baseline JPEG and
   progressive JPEG at 1280x853, 1920x1080, 3264x2448; PNG (not interlaced)
   at 1280x853 and 1920x1080; one interlaced PNG. For each: stb (`-m`) vs
   the new decoder at the scale that fits 640x480.
5. Report (commit nothing but the vendoring and imgsmoke if they build and
   pass `images.t`; otherwise stash): a table per file (decoder, scale,
   result size, peak KB, ms), the answers of step 3, and a proposal for the
   progressive threshold (Decisions item: stb full size up to about 0.5 MP;
   set from what fits in half of the free PSRAM with the WM running).
   Write the numbers into the module file's 16.50 decision entry ("As
   measured") in the same commit.

## Tests

- Host `make test` and firmware `make` pass.
- Board: `BOARD_TEST_ARGS="images" make board-test` still passes.
- The measurements of step 4 are the result; no new test file.

## Open

- Whether JPEGDEC's progressive support is DC-only at 1/8 (its README says
  "thumbnail (DC-only) decoding of progressive JPEG images").
- Whether libspng reads interlaced PNGs row by row.
