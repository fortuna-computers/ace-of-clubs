# Plan: Frotz selection and copy (14.28f)

## Goal

Select text in the Frotz window (history and screen) with the mouse and copy it into
the WM clipboard. After 14.28d.

## Decisions

modules/apps/frotz.md "Frotz (14.28)". Exact choices, following `ui_term`'s selection
(DECISIONS "GUI terminal as built (9.3a/b)") where it applies:
- Drag selects in the lower window (wrapped-line + column positions mapped to
  paragraph offsets, so a selection survives rewrap); double-click a word; the upper
  window is not selectable.
- Copy: Ctrl+C, and Edit > Copy (new Edit menu); copy-on-select as in `term`. Through
  `ui_clip_set_text` / `ui_clip_text` (`sdk/ui/ui.h:420-423`).
- Paste (Ctrl+V, Edit > Paste) into the input line while a line read is pending:
  first line only, control characters dropped.
- Selection colors: theme selection role.
- Clears on new output under it or when history drops its paragraph.

## Steps

1. Selection in `zscreen_text` (offsets, hit test from cell, text of a range) + host tests.
2. Mouse and paint in `zscreen.c`; Edit menu, copy/paste in `frotz.c`.
3. Docs: `frotz.md` (selection, copy, paste). COVERAGE "Checks by hand": select across
   a wrap, resize, the selection stays on its words; paste a command.

## Tests

Host: hit test at the start, middle, end of a wrapped line; range text across two
paragraphs; selection kept through a rewrap; dropped with its paragraph. Board: none
(the battery cannot drag).

## Docs

`doc/user/apps/gui/frotz.md`.

## Open

None.
