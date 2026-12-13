# Plan: 9.3c1 Color drop-down and swatch in the widget library

## Goal
Move the Settings app's color drop-down and swatch (`programs/settings/settings_widgets.c`,
`sw_color_dropdown`, `sw_swatch_*`) into `sdk/ui` as public widgets; Settings uses them.
One layer (library + the Settings switch), one tested commit. Effort S.

## Decisions
`modules/apps/ui.md`, Decisions, "Terminal settings (9.3c)". Code needs:

```c
// ---- Color drop-down and swatch (task 9.3c1) --------------------------------
// A drop-down (every ui_list_* / ui_dropdown_* call works on it) of the 16
// palette colors, items "N Name" (data = N), plus "none" (data -1) first when
// allow_none; 8 rows open. w 0: fits.
ui_widget *ui_color_dropdown_new(ui_widget *parent, int x, int y, int w, bool allow_none);
// The selected color 0-15, -1 none, -2 nothing selected; -2 and EINVAL for
// anything but a color drop-down.
int ui_color_dropdown_color(ui_widget *dd);
// Select color (silent); -1 selects "none" (EINVAL without it); -2 selects nothing.
int ui_color_dropdown_select(ui_widget *dd, int color);
// A beveled box filled with a palette color; -1: "none" (face, crossed), -2: empty.
ui_widget *ui_swatch_new(ui_widget *parent, int x, int y, int w, int h);
int ui_swatch_set(ui_widget *s, int color);   // EINVAL outside -2..15
```
- Names: the card's palette (`~/prj/fortuna-graphics-card/src/` grep `palette.c`); a
  private 16-entry table. Known: 0 black, 3 blue, 4 green, 5 sky blue, 6 lime, 7 cyan,
  8 red, 9 magenta, 10 dark orange, 11 violet, 12 orange, 14 yellow, 15 white
  (`sdk/ui/term/ui_term_colors.c:6`); read 1, 2, 13 from the card.

## Steps
1. `sdk/ui/ui_color.c` (new; touch `kernel/main/rom.cmake`), declarations in `ui.h` after
   the drop-down section (`ui.h:~593`); the swatch proc is `settings_widgets.c:62-84` moved,
   checking the kind at each call ("Adding a widget" in `modules/apps/ui.md`).
2. Settings: `page_background.c` (lines 30-77) and `page_appearance.c` (88-166) use the new
   calls; Appearance's single value drop-down switches between font numbers and colors
   (`sw_number_items`): use a color drop-down per kind (with and without none) plus the number
   one, showing one at a time. Values stay strings in the model: -1 -> "none", N -> "N".
   Delete `sw_color_dropdown`, `sw_swatch_*` from `settings_widgets.[ch]`.
3. Host test `sdk/ui/test/test_ui_color.c` (add to the list at `kernel/Makefile:285`):
   items and data, allow_none, select/color round trip for -2..15, EINVAL on a plain
   drop-down and on -1 without none, swatch set range, UI_CHANGED on a user pick only.
4. `make test`; board `BOARD_TEST_ARGS="settings ui"`.
5. Docs: `doc/developer/gui/` widgets page (the two widgets); Code map in
   `modules/apps/ui.md` (`ui_color.c`) and `modules/apps/settings.md` (settings_widgets now
   number drop-down and preview only).

## Open
- Lua binding (9.2.14) for the two widgets: a later line item, not here.
