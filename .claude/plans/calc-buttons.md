# Plan: Programmer keys fill the window (18.1.1)

## Goal

In Programmer mode the calculator's keys stop short of the window's bottom: the radio groups
on the left set the height and the six key rows are shorter. Make the keys taller so the grid
ends where the groups end.

## Facts (checked)

- `programs/wm/calc/calc.c:28-36`: `GAP 4`, `PROG_CH 26`, `GROUPS_H (88 + 54 + 88 + 2 * GAP)` = 238.
- `PROG_BUTTONS` (`calc.c:62-76`) has 6 rows, so the keys are 6 * 26 + 5 * 4 = 176 px high:
  62 px are empty under them. Both start at y = 124 (`build_programmer`, `calc.c:306-321`);
  the window height is `124 + GROUPS_H + MARGIN` (`open_window`, `calc.c:362`).

## Steps

1. Replace the fixed `PROG_CH` with the row height that fills `GROUPS_H`:
   `#define PROG_ROWS 6` and `PROG_CH ((GROUPS_H - (PROG_ROWS - 1) * GAP) / PROG_ROWS)` (36),
   with the 2 px left over added to the last row (`add_buttons` gets the grid's total
   height, or the last row's buttons get `+ (GROUPS_H - grid)`). Keep it simple: one helper
   that turns a row and row span into y and h.
2. Check the window: the bottom row's lower edge equals the Base group's lower edge.

## Tests

- No host test covers the layout. Board: `test/board/calc.t` must still pass (it drives keys,
  not pixels).
- Hand check (add to COVERAGE "Checks by hand"): Programmer mode, the key grid's bottom
  lines up with the Base group's bottom, no gap under the keys.

## Docs

None (the calculator page shows no sizes). If `doc/user/apps/gui/calculator.md` has a
screenshot of Programmer mode, note in COVERAGE that it is stale.
