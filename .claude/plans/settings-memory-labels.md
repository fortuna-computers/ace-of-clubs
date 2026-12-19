# Plan 16.64: Settings Memory page labels overprint on refresh

## Goal
On the Settings app's Memory page (9.28b), the 2 s auto-refresh draws the bars' title and legend
text over the old text, so labels become unreadable. Make each refresh show clean text.

## Decisions
settings.md "Stacked bar erases its text (16.64)". Nothing else is needed: no interface change.

## Cause (checked in the code)
- `programs/wm/settings/settings_widgets.c` `stackbar_proc` (UI_MSG_PAINT, ~line 182): the title is
  `ui_draw_text(..., -1)` (transparent) with no fill behind it.
- `paint_legend` (~line 156): names and sizes are drawn with `bg -1`, and only the swatch area is
  filled. Cells `n..LEGEND_MAX-1` are never touched, so old rows stay when a bar loses parts.
- `sw_stackbar_set` (~line 209) always invalidates, even when nothing changed. `page_memory.c`
  `refresh()` calls it for all four bars every 2 s.
- The bar (`paint_bar`) already fills its inside black first, so it is fine.

## Steps
1. In `stackbar_proc`'s paint: before drawing the title, fill `0, 0, cw, fh + 2` (the title line,
   down to `bar_y`) with `ui_color(UI_COLOR_FACE)`. Check that the page's background really is
   the face color (the page box / window ground in `settings.c`). If it isn't, use whatever
   color the box paints with.
2. In `paint_legend`: loop over all `LEGEND_MAX` cells. For each one, fill the cell rect
   (`cx, cy, col_w, pitch`) with the face color first, then draw swatch, name and size only when
   `i < s->n`. Keep the fills per cell, not one fill of the whole widget (16.28: a big fill can
   show blank on the card).
3. In `sw_stackbar_set`: build the new state, and if the title, `n`, `scale`, the first `n`
   parts and the first `n` colors equal the stored ones, return without invalidating. Compare
   parts field by field or with `memcmp` on the struct copies. Zero `parts` and `colors` past `n`
   before storing, so a `memcmp` of the whole arrays is safe. A NULL `parts` with n = 0 (the
   `failed()` path) must still work: don't memcpy from NULL.
4. Docs: no `doc/` page describes this widget's painting, so nothing changes there
   (`doc/user/apps/gui/settings.md` already describes the page). Update COVERAGE's
   "Settings Memory page (9.28b)" hand-check line with the checks below. Add nothing to the
   module Code map (no new files).

## Tests
- Host: `make test` still passes (no new pure code).
- Board: the battery's `settings.t` still passes (starts and ends the app).
- By hand (Andre; add to COVERAGE "Checks by hand"): open Settings → Memory and leave it for
  1 min. Titles and legends stay crisp. Start `imgview` on a large photo, then quit it: the "PSRAM
  by process" legend gains a row and then loses it, with no leftover text. Then switch to
  another page and back: still clean.

## Open
Nothing.
