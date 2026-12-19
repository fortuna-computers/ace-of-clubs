# Plan 16.5b: sdk/ui draws dots, focus rings and bevels with card protocol 8

## Goal
`sdk/ui` sends one card command per focus ring, bevel and dotted tree line
instead of point lists (0x22, 4 bytes per dot) and four lines. A focus ring of a
200x20 button goes from ~880 bytes to 10, a bevel from 40 to 11 (audit
`.claude/reviews/16.5-card-offload-audit.md`, item 2-3).

## Decisions
DECISIONS "Card drawing commands in sdk/ui (16.5b)" in `.claude/modules/apps/ui.md`
(card protocol 8 required, no fallback). What the code needs beyond it:

- Card commit 8f301f4 in `~/prj/fortuna-graphics-card` (protocol 8). Builders, from
  its `client/fortuna_client.h`:
  ```c
  int fc_dotted_line(uint8_t *buf, size_t max, int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                     uint8_t color);                                  // 0x2F, 10 bytes
  int fc_dotted_rect(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t width,
                     uint16_t height, uint8_t color);                 // 0x30, 10 bytes
  int fc_bevel_rect(uint8_t *buf, size_t max, int16_t x, int16_t y, uint16_t width,
                    uint16_t height, uint8_t top_left, uint8_t bottom_right);   // 0x31, 11 bytes
  ```
  Semantics in the card's `doc/protocol.md` (0x2F-0x31 paragraphs): the dotted
  rectangle and bevel draw exactly the pixels today's `ui_draw_focus` and
  `ui_draw_bevel` draw (`sdk/ui/ui_paint.c:395-440`); the dotted line puts its dots on
  even coordinates **of the target** (window client coordinates), where
  `ui__draw_dots` used even widget coordinates. Accepted: a tree whose origin is odd
  shifts its dots by one pixel; they still line up with each other.
- The WM forwards a DRAW batch's bytes unparsed (`programs/wm/wm/wm_clients.c:546-548`):
  no WM change.

## Steps
0. **Preflight, before any code change** (board, `TEST.lock`; unattended: the same). The
   card must already run protocol 8, or the whole task is wasted:
   - Boot the stock firmware and read the debug log for `graphics card: protocol N`
     (`kernel/gfx/gfx.c:291`; `kernel/tools/kshell-drive.sh` shows it, or `reboot` and
     read the boot log). With the stock build (client library for protocol 7) a card on
     protocol 8 also logs the warning `the card speaks protocol 8; the kernel's client
     library is for 7`: that warning is the expected proof here.
   - N = 8: go on. Anything else (7 or no line): **stop, change nothing**. Unattended:
     skip the item with the reason "card is not on protocol 8"; interactive: tell
     Andre to flash the card (card repo commit 8f301f4 or later).
   - Run `BOARD_TEST_ARGS="gfx wm" make board-test` once on the unchanged tree to have
     a baseline (a protocol-8 card must still pass them with the protocol-7 client;
     note any failure that is there before the change, so step 5 does not blame this
     task for it). Known today: gfx.t:8 and wm.t:23 failed in the 2026-12-18 battery
     (STATUS); a failure there is not a reason to stop.
1. Vendor: copy `client/fortuna_client.c` and `client/fortuna_client.h` from the card
   repo (commit 8f301f4 or later, unchanged) over `sdk/fortuna_client/`.
   `FC_PROTOCOL_VERSION` becomes 8; the kernel compiles the same copy
   (`kernel/main/CMakeLists.txt:51`), so `kernel/gfx/gfx.c:280,297,353` (info retry,
   boot warning, clock) now expect 8. Check nothing else used a changed signature
   (`make`, `make test`).
2. `sdk/ui/ui_paint.c`:
   - `ui_draw_bevel`: one `fc_bevel_rect(px(x), py(y), width, height, tl, br)`.
   - `ui_draw_focus`: one `fc_dotted_rect(..., UI_COLOR_FOCUS)`.
   - `ui__draw_dots`: keep the slanted-line `EINVAL` and the color check; send one
     `fc_dotted_line` with the translated endpoints (no sorting or parity work: the
     card does it). Update its comment (even window coordinates).
   - Drop the `malloc`s and the 16000/8000 limits; instead `EINVAL` when a width or
     height exceeds 65535 (the 16-bit fields). `width <= 0 || height <= 0` still
     returns 0 with nothing sent.
   - Each reserves its fixed size (10 or 11 bytes) like `ui_draw_image` does.
3. Host tests (`sdk/ui/test/`):
   - `fake_backend.c` `uib_draw`: decode 0x2F (`dotline x,y x,y cN`, 10 bytes), 0x30
     (`dotrect x,y WxH cN`, 10), 0x31 (`bevel x,y WxH cN cM`, 11).
   - `test_ui.c` `test_draw_helpers`: the bevel and focus at widget (20,30) give
     exactly one `bevel 20,30 10x5 c<light> c<dark>` and one `dotrect 20,30 10x5 c<focus>`,
     and no `pixels` or extra `line`. Add: a sunken bevel swaps the colors; width 0 sends
     nothing; width 70000 is `EINVAL`.
   - `test_ui_tree.c` `dots_are`: read `dotline` commands instead of `pixels`
     (the focus ring is now a `dotrect`, so the "last one is the focus" skip goes);
     keep the expected strings by turning each line into its dot count (even
     coordinates between the endpoints, in window coordinates). If the tree's
     origin in `setup()` is odd and the counts change, fix the expectations and say
     so in the commit message.
   - A slanted `ui__draw_dots` is still `EINVAL` (add if no test covers it).
4. Docs (same commit):
   - `doc/internals/graphics-card.md`: rename the "Protocol 7" section's opening to
     the current version, or add a short "Protocol 8" section: sdk/ui uses 0x2F-0x31,
     needs a card with protocol 8 (an older card goes out of step on them), the byte
     figures above.
   - `doc/developer/gui/ui.md` near `ui_draw_bevel`/`ui_draw_focus` (line ~565): one
     line that each is a single card command.
   - `.claude/modules/apps/ui.md` Code map: no new files; nothing unless a line names
     the point lists.
   - `TASKS.md`: move 16.5b to Part 2 (done); delete this plan.
5. Board (the card is on protocol 8: checked in step 0): the boot log shows
   `graphics card: protocol 8` and no version warning; then
   `make board-test BOARD_TEST_ARGS="ui uilua gfx wm"`.
6. Hand check, add to COVERAGE "Checks by hand": `uidemo` windows with a focused
   button, a tree view with lines and sunken fields look as before (screenshot
   `kernel/tools/screenshot.py` before/after if convenient).

## Tests
- Host: steps 3 (bytes and counts); `make test` all green.
- Board: step 0 (preflight and baseline), step 5; step 6 by hand.

## Open
- None. A public dotted-line call (for separators) waits for a program that needs one.
