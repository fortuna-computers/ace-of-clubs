# Plan: About dialog with an Ace of Clubs card (9.19)

## Goal
The Start menu's **About Ace of Clubs** shows fixed text and a picture of the
Ace of Clubs card on its left. The live lines (ABI version, uptime, IP,
process count) go.

## Decisions
See `modules/apps/gui.md` DECISIONS "About dialog (9.19)". What the code needs
beyond it:
- Text lines, in this order:
  1. `Ace of Clubs`
  2. `by Andre Wagner`
  3. `https://github.com/fortuna-computers/ace-of-clubs`
  4. `Card art: David Bellot (LGPL)`

  All four use the theme font (the dialog has one font). "Smaller" was the
  plan's first wish for line 4; skip it, because the dialog has no second font.
- Card source: `https://upload.wikimedia.org/wikipedia/commons/thumb/3/34/01_of_clubs_A.svg/72px-01_of_clubs_A.svg.png`
  (Wikimedia's renderer; if 72px is refused, take the 120px one and scale it
  down to 72 px wide with `fvb-convert` or by hand). Page:
  `https://commons.wikimedia.org/wiki/File:01_of_clubs_A.svg`, author David
  Bellot, LGPL 2.1 or later.
- Conversion: `~/prj/fortuna-graphics-card/tools/fvb-convert` (read its
  `--help`; DECISIONS 2026-11-27 "Image converter" in that repository). It
  uses no dithering by default and fails on any pixel that isn't a card
  color, so first snap the PNG to black (0), white (15) and transparent.
  Antialiased gray edges go to the nearer of black and white. The
  transparent part is outside the rounded corners: alpha under 128,
  `--transparent` with an index the card doesn't use (e.g. 1). If the
  snapping needs a few lines of Python, use Pillow, which is already
  installed on the PC; it's a one-time step, not a build step, so no script
  is committed. Check the result by eye
  (`fvb-convert --to-png` and look at it); the "A" must stay readable at
  72 px.
- The size comes from the image header; the code reads width and height
  from the FVB bytes rather than hardcoding 72x104.

## Steps
1. **Art files.** In a new folder `programs/wm/wm/art/`:
   - `about-card.png`: the downloaded source PNG, unchanged.
   - `about-card.fvb`: the converted image.
   - `about_card.h`: generated with `xxd -i about-card.fvb` and renamed to
     `static const unsigned char about_card_fvb[]` plus
     `about_card_fvb_len`, with a one-line comment saying how it was made.
   - `README.md` (a few lines): source URL, author, license (LGPL 2.1+), and
     the commands that made the `.fvb` and `.h`.
2. **Dialog size, testable.** Move the math in `client_size()`
   (`programs/wm/wm/wm_dialog.c:58`) into a plain C function in a new
   `wm_dialog_size.c` / `.h`. It takes the font cell, the longest line in
   characters, the title width, the line count, the button room and an image
   size (0×0: none), and returns the client w/h plus the text's left x and
   top y. With an image, the image goes at (PAD, PAD), the text starts at
   PAD + image width + PAD, and the client height is the larger of the
   image's and the text's, with the text block centered vertically against
   the image. Without an image, the result is exactly today's.
3. **Dialog image.** `dialog_open` (`wm.h:511`, `wm_dialog.c:122`) gets
   `uint16_t image_w, uint16_t image_h, int slot` (slot < 0: none). Update the
   other callers (Restart/Turn off confirmations in `wm_start.c`) to pass
   `0, 0, -1`. `draw()` draws `fc_image(PAD, PAD, slot)` first, then the text
   at the computed offset.
4. **About.** In `wm_start.c:178`, `about()` keeps a static slot from
   `wm_slot_alloc(&wm_images, WM_SELF)`. On **every** open it deletes and
   re-uploads `about_card_fvb` into that slot, with its own buffer and
   `wm_card_write`, as `upload_icon()` does (`wm_barparts.c:294-320`).
   The upload has to repeat because kshell or a full-screen game can clear
   the card's memory, and `recover()` (`wm.c:300`) doesn't know about this
   slot; the image is ~3.8 KB, so that's cheap. If no slot is free, log
   "no image slot for the About card" and open the dialog without the
   image. Then open it with the four lines. Drop the uptime/IP/process code
   and any includes only it used. `wm_uptime_text` and `wm_ip_text` stay
   (the monitor and bar use them), and so does their test.
5. **Docs.**
   - `doc/user/apps/gui/wm.md`: where the Start menu is described (line ~38),
     say what About shows, and credit the card art (author, license, link to
     the Commons page).
   - `.claude/modules/apps/gui.md` Code map: add `wm_dialog_size.c` and
     `art/` (the About card and how it was made).
   - `.claude/COVERAGE.md`, "Checks by hand": About's look (card drawn with
     transparent corners, text beside it, the URL line fits on the screen).
6. **TASKS.md:** move 9.19 to Part 2, delete this plan file in the same
   commit.

## Tests
- Host test `test_wm_dialog` (new; add it to `test/host.mk` beside
  `test_wm_start`, with `wm_dialog_size.c` and `art/about_card.h`):
  - With no image, the sizes match today's formula for one or more lines,
    with and without buttons, and when the title is wider than the text.
  - With a 72×104 image and four short lines, the height is the image's,
    the text's x is PAD + 72 + PAD, and the text is centered vertically.
  - With an image shorter than the text, the height is the text's and the
    image stays at the top.
  - If the dialog gets wider than the screen, nothing is clipped by code:
    record the width it reaches for the About text and check it is ≤ the
    smallest WM screen width (grep `wm_screen_now` for the mode; if the URL
    line makes it too wide, tell Andre rather than shortening the URL).
  - The embedded FVB: magic `FB`, version 1, width 72, height as converted,
    a transparent color set, and a length that matches the header (raw or
    RLE: for raw, 9 + ceil(w/2)·h).
- `make test` passes; the board battery's `wm.t` still passes (About is
  not driven there; grep `test/board/` for "About" to confirm).
- By hand (COVERAGE): open About on the board, take a screenshot with
  `kernel/tools/screenshot.py`, and attach it to the commit message notes.

## Open
- Line 4 in a smaller font: dropped for now (the dialog has one font).
