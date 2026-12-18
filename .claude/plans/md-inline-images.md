# Plan 17.1h1: inline pictures and shared images in the Markdown view

Goal: `ui_md` (`sdk/ui/md/`) lets a small picture sit in a line of text, like a
character, and asks once per distinct `src` on a page. 17.1h2 (plan
`gopher-icons.md`) uses this to put type icons in front of Gopher menu items.

Layer: SDK widget library only. No change to `ui_md.h`'s functions or structs.

## Decisions

`modules/apps/markdown.md` "Inline pictures and shared images (17.1h1)". What
the code needs beyond it:

- **Inline test:** a doc image whose answered size has `h <= ch` (the layout's
  cell height) is inline. `h > ch` keeps today's behavior (a box on lines of its
  own). Unanswered or failed images still show `[alt]`, as today.
- **Inline width:** `ceil(w / cw)` cells. The picture is drawn at the left of
  those cells, at `y + (ch - h) / 2` on its line.
- **Wrapping:** the picture cell counts as part of a word (`in_word` true), so it
  stays with letters touching it and wraps only at spaces, like a character.
- **Links:** an inline picture inside a link gets the link's hit box over its
  cells (as `add_pic` does for block pictures now, `md_layout.c:282`).
- **Shared `src`:** at `ui_md_set_text`, each doc image gets `lead[i]`, the
  index of the first doc image of the page with the same `src` (exact `strcmp`;
  itself if none). Only leads are asked (`UI_IMAGE` index = `base + lead`).
  An occurrence in reach makes its lead asked (so a follower far down the page
  still triggers the ask when it is the one scrolled into view). The answer
  (`ui_md_set_image` / `ui_md_image_failed` / a budget or slot failure)
  applies to the lead and copies its size and state to every follower. One
  slot, one FVB copy, one budget charge (`pic_cost` once). `free_pics` and the
  `UI_LOST` re-upload touch leads only. Painting a follower uses its lead's slot.
  Followers keep their own alt text (shown while unanswered or failed).
- **Why it matters for speed:** every answer relayouts the page
  (`relayout_at` in `ui_md_set_image`, `sdk/ui/md/ui_md.c:1003`); a Gopher menu
  with 300 items and 11 icon kinds now relayouts 11 times, not 300.

## Code anchors (checked 2026-12-18)

- `sdk/ui/md/md_layout.c`: `has_pic` (:160), `build_text` makes a picture
  piece per answered image (:166-200), cells as `C_PIC` (:211), `add_pic` (:282),
  `in_word` (:291 area), `flow` puts a `C_PIC` on lines of its own (:318-327).
  The layout is a monospace grid: every cell is `cw x ch`.
- `sdk/ui/md/md_internal.h`: `ui_md_img` (:58), `ui_md_isize` (:109),
  `ui_md_pic` (:112), `ui__md_layout` (:134).
- `sdk/ui/md/ui_md.c`: `md_pic` (:33-38), `paint_pics` (:354),
  `free_pics` (:892), `request_images` (:913), `pic_of` (:937),
  `pic_failed` (:949), `ui_md_set_image` (:960-1005), `UI_LOST` re-upload
  (~:1026), page set (~:1199-1235).
- Host tests: `sdk/ui/test/test_ui_md_layout.c`, `sdk/ui/test/test_ui_md.c`
  (fake backend logs `uib_image_alloc`/`uib_upload`).

## Steps

1. `md_layout.c`: in `flow`, a `C_PIC` whose size has `h <= s->ch` is placed
   inline. Treat it as a word cell of `ceil(w / cw)` columns (make `in_word`
   true for it and teach the word-width count and `place` about its width, or
   give it its own branch in the word loop: whichever stays clearer). Record it
   with `add_pic` at the inline position. `img_y` for it is its line's `y`.
   A word longer than the line is still cut at a cell. A picture wider than the
   whole line stays alone on its own line (it is never split).
2. `ui_md.c`: add `int *lead` (per doc image) next to `pics`/`isz`, filled at
   page set, freed in `free_pics`. `request_images`: for an image in reach,
   ask its lead if the lead is `PIC_NONE`. `pic_of`: an index must name a lead
   (else `EINVAL`, "not one of this page's"). `ui_md_set_image` and
   `pic_failed`: after setting the lead, copy `isz` and the state (`PIC_SHOWN`
   or `PIC_FAILED`, slot -1 and no FVB for followers) to the followers.
   `paint_pics`: draw `pics[lead[img]].slot`. `UI_LOST`: re-upload leads only.
3. `ui_md_files.c` (mdview, Help) needs no change: it answers by index.
4. Host tests (below).
5. `doc/developer/gui/ui-md.md`, **Images** paragraph (:65-81): a picture no
   taller than a line of text sits in the text (it wraps like a word, it is
   part of a link it is in); taller ones keep a line of their own. Images with
   the same `src` on one page are asked for once (the first one's index) and
   share one card slot and one budget charge. Same in `ui_md.h`'s comment
   above `UI_IMAGE` (:36-40, "A picture is a box of its own lines...").
6. `.claude/modules/apps/markdown.md` Code map, the 17.6c line: add inline pictures in `flow`, `lead[]` in `ui_md.c`.
7. Remove this plan; TASKS.md row 17.1h1 -> done; commit.

## Tests

`test_ui_md_layout.c` (sizes given as `isz`, font cell e.g. 7x14):
- A 12x12 picture between two words: on the same line, 2 cells wide, `y`
  centered (`line_y + 1`), the next word starts 2 cells (+ space) further.
- `h == ch` is inline; `h == ch + 1` is a block (today's behavior, existing
  tests keep passing).
- Wrap: a line full of text, then " ![](a)word": the picture and `word` move
  to the next line together; a picture after a space at the line end wraps alone.
- A picture inside a link: one hit box covers its cells (with the link text's).
- An inline picture as the only thing in a paragraph: one line of `ch`, not `h`.
- A picture wider than the line but not taller than `ch`: alone on its line,
  not split.
- Table cells: unchanged (images there stay `[alt]`).

`test_ui_md.c` (fake backend):
- A page with `![a](x) ![b](y) ![c](x)`: two `UI_IMAGE` events (indexes of the
  1st and 2nd), answering `x` uploads once, and both `x` occurrences paint the
  same slot; the budget counts `x` once (fill the budget so a second charge
  would fail).
- A follower in reach while its lead is not (lead at the top, scrolled to the
  bottom where a follower is): the lead's index is asked.
- Answering a follower's own index: `EINVAL`.
- `ui_md_image_failed` on a lead: every occurrence shows `[alt]` with its own alt.
- `UI_LOST`: one re-upload per lead.
- New page (`ui_md_set_text`): slots freed once each.

Board: none needed beyond the host tests (mdview and Help keep working; the
existing `mdview`/`help` board tests cover the image path). Hand check: a
Markdown file with a 12x12 FVB in a sentence, opened in mdview, looks right
(add to COVERAGE "Checks by hand").

## Effort

M (~300-450 lines with tests).

## Open

- Pictures taller than the line never sit inline (no variable line height).
  With the tiny5 font (9 px lines) 12 px icons become blocks: OPEN_QUESTIONS
  "Gopher GUI (17.1)".
