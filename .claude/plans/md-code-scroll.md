# Plan: code blocks scroll sideways in the Markdown view (16.49)

## Goal
A fenced code block (```` ``` ````, `UI_MD_CODEBLOCK`) in `ui_md` (and so in `mdview`,
Help, the IDE's Markdown preview) never wraps its lines. A block whose longest line is
wider than its box gets its own horizontal scroll bar at the bottom of the box; other
blocks look as they do today. One task, one layer (`sdk/ui/md/`), M.

## Decisions
- `modules/apps/ui.md` DECISIONS "Code blocks scroll sideways in ui_md (16.49)" (the
  behavior, the defaults Andre accepted, and why the bar is drawn and not a `ui_scroll`).
- Inline code is not touched: DECISIONS "Inline code in ui_md (16.40)" still holds.
- Constants (the code needs these; the entry gives the behavior):
  - `HBAR_H 8` (md_layout.c): the bar strip's height, px, inside the box, below the
    last line's `CODE_PAD`.
  - `HWHEEL_CELLS 8` (ui_md.c): cells per Shift+wheel notch.

## Today (read in the code)
- `code_block()` `sdk/ui/md/md_layout.c:359`: wraps at `cols` (line 377: `if (col >=
  cols)`), clamps a tab at `cols` (line 373), emits one frag per code point (merged by
  `add_frag`), then one `UI_MD_D_BOX` deco for the whole box.
- Frags are sorted by y, then x (`ui__md_layout`, line 656); painting (`paint()`
  `ui_md.c:374`) walks them from `ui__md_first_frag_at`, with the page origin
  `pen.ox/oy`; `clip_to` clips to the paint rectangle.
- The pointer goes through `pos_of()` (`ui_md.c:575`) → `ui__md_pos_at` (page
  coordinates), and `link_at()` → `ui__md_hit_at`. Code blocks have no links.
- Wheel: `UI_MSG_WHEEL` `ui_md.c:932`; `ui_mouse.mods` carries the modifiers
  (`sdk/ui/ui.h:316`). DEVELOP: check the backend fills `mods` on a wheel event (grep the
  WHEEL dispatch in `sdk/ui/`); if it does not, that fix is part of this task.
- `ui__scroll_area(w, rect, dx, dy, fill)` (`ui_internal.h:299`) takes a dx too.

## Steps
1. **Layout** (`md_internal.h`, `md_layout.c`):
   - A new record per wide code block: `typedef struct { int block; int x, y, w, h; int
     content_w; } ui_md_wide;`. `x, y, w, h` is the text area inside the box
     (`left + CODE_PAD`, `top + CODE_PAD`, `right - left - 2*CODE_PAD`, lines * ch).
     `content_w` is the longest line's cells * cw. `ui_md_layout` gets `ui_md_wide
     *wides; int nwides;` (freed in `ui__md_layout_free`). Add `int16_t wide` to
     `ui_md_frag`: the index into `wides`, or -1. Every other frag sets it to -1;
     `add_frag` gets it as a parameter and does not merge across different values.
   - `code_block()`: no wrap, no tab clamp. Lay the block out first, track the widest
     line, and if it is wider than the text area, append a `ui_md_wide`, tag the
     block's frags with its index, and make the box `HBAR_H` taller (the bar's strip
     sits below the bottom `CODE_PAD`). The frags keep their unscrolled x (they run
     past the box); the widget adds the offset.
   - `finish_line`/`clipx` do not apply to code blocks (only tables use `clipx`).
2. **Widget state** (`ui_md.c`): `int *hx` (the scroll per doc block, in px, 0..
   `content_w - w`), allocated with the doc (`nblocks`), zeroed by `ui_md_set_text`,
   kept across relayouts and clamped to the new `wides` after each one
   (`relayout_at`). Indexed by block, so it survives a relayout that renumbers
   `wides`.
3. **Painting**: in `paint_frag`, a frag with `wide >= 0` is drawn at `x - hx[block]`
   and clipped to its wide's text area (intersected with the paint rectangle; use
   the `limited`/`lim` mechanism, which the selection uses too, or a second clip
   rectangle). The selection highlight also gets the offset. After the decos, each
   visible wide draws its bar in the strip: the track in `UI_COLOR_FACE` darkened
   (or `UI_COLOR_EDGE` outline) and a raised thumb (`ui_draw_bevel`). Thumb length
   is `w * w / content_w` (at least `HBAR_H * 2`), position in proportion to `hx`.
   Follow `ui_scroll.c`'s look, without the arrows.
4. **Pointer** (`ui_md.c`): a helper `wide_at(m, page_x, page_y)` gives the wide whose
   box contains the point (bar strip included), or -1.
   - `pos_of`: when the point is in a wide's text area, add `hx` to x before
     `ui__md_pos_at`. A drag started in a block keeps the same block's offset.
   - `mouse_down` on a bar strip: on the thumb, start a thumb drag (`m->hdrag =
     wide`, keep the grab offset; `mouse_move` sets `hx` from x); on the track, page
     by the text area's width minus one cell toward the click. Neither touches the
     selection.
   - `UI_MSG_WHEEL` with `UI_MOD_SHIFT` over a wide: `hx -= wheel * HWHEEL_CELLS * cw`,
     clamped. Shift+wheel elsewhere and the plain wheel scroll the page vertically
     as today.
   - `set_hx(w, m, block, x)`: clamp, store, then `ui__scroll_area` on the wide's
     visible text area with the dx (it falls back to repainting), and invalidate the
     bar strip.
5. **Find** (`ui_md_find`): after `set_sel`, when the match's first frag has `wide >=
   0` and its x range is outside `[hx, hx + w)`, set `hx` so the match starts one third
   into the text area (clamped). Add a helper next to `ui__md_y_of` that returns the
   frag index for an offset, so both the y and the wide come from it.
6. **Docs**: `doc/developer/gui/ui-md.md`: code blocks never wrap; a wide block has
   its own bar (drag, click on the track, Shift+wheel); find reveals the match
   sideways; copy takes whole lines. Check `doc/user/apps/gui/mdview.md` and
   `help.md` for a keys/mouse list that needs Shift+wheel, and add it. Update the
   `md_layout.c` line in `modules/apps/ui.md`'s Code map if it describes wrapping.
7. Delete this plan, update the TASKS.md row (done, Part 2), commit.

## Tests
Host (`make test` in `kernel/`, the `sdk/ui/test/` files):
- `test_ui_md_layout.c`: rewrite `test_code` (it expects a 100-char line wrapped into
  40/40/20): now one frag line at y 8, `nwides == 1`, `content_w == 100 * cw`, box
  height `1 * ch + 2*CODE_PAD + HBAR_H`, frags tagged with wide 0.
  - A block that fits: `nwides == 0`, box height as before, frags `wide == -1`.
  - Exactly as wide as the text area: not wide (no bar).
  - Several lines, only one long: one wide; `content_w` from the longest line.
  - Tabs past the edge: a tab at col 38 of 40 goes to col 40, then on (no clamp).
  - A code block in a list and in a quote: the wide's `x` follows the indent.
  - Two wide blocks: two entries, in order, with their own blocks.
  - Paragraph frags around them have `wide == -1`; the 16.40 inline-code tests pass
    unchanged.
- `test_ui_md.c` (fake backend):
  - Shift+wheel over a wide block scrolls it (`hx` changes: check painted text x via
    the fake backend's draw log), clamps at both ends; plain wheel there scrolls the
    page; Shift+wheel over a paragraph scrolls the page.
  - Click on the track pages; dragging the thumb follows the pointer and clamps.
  - Bar clicks do not change the selection.
  - A click in a scrolled block selects the character under the pointer (offset
    applied); drag-select and Copy across the hidden part copy the whole lines.
  - Resize narrower: a block becomes wide (bar appears); wider: the bar goes and
    `hx` is 0. A kept `hx` is clamped after a resize.
  - `ui_md_set_text` resets every `hx`.
  - Find a word in the hidden part of a wide block: the block scrolls to show it.
  - Painting: a wide block's frags are not drawn outside its text area (fake backend
    clip log), and nothing draws over the vertical scroll bar.
- Board: none new; `help.t` and `mdview.t` must still pass. Hand check for COVERAGE
  "Checks by hand": open a page with a long fenced line in `mdview` and Help, scroll
  it with the thumb, the track and Shift+wheel.

## Open
- Selection drag past a block's left or right edge does not scroll it sideways
  (OPEN_QUESTIONS "Code block scroll (16.49)").
- No keys for sideways scrolling (the view has no cursor).
