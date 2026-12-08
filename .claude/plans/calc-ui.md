# Plan: calculator program (task 9.4c-b)

Needs 9.4c-a (`calc-engine.md`, done: `calc_std`, `calc_prog`, `calc_keys.h`) and
the widget library (`sdk/ui/ui.h`; label, button, radio, menu bar). Decisions:
DECISIONS "Calculator (9.4c)" (Andre, 2026-12-08).

## Goal

`/sys/calc`: a window with two modes, **Standard** and **Programmer**, switched
from a `View` menu, in the Start menu under a new **Accessories** submenu.

## Decisions (Andre)

- Mode switch from the window's menu bar (`View` > Standard / Programmer).
- Start menu: `[Accessories]` section in `programs/etc/start.menu` with
  `Calculator = /sys/calc`.
- Keyboard: digits, `+ - * /`, Enter or `=` for equals, Backspace, Esc is `C`;
  Programmer also `( )`, `A`-`F`, `& | ^ ~ < > %`. (`%` is percent in
  Standard, remainder in Programmer.)
- Programmer: radio groups for width (8/16/32/64), Signed/Unsigned and base
  (HEX/DEC/OCT/BIN); keys invalid in the base are disabled (greyed); four
  small-font labels show the value in HEX, DEC, OCT and BIN; an expression
  line (small font) above the main display. Standard: a single display.

## Provisional (open questions)

- **A window can't resize** (`ui.h`: "A window can't" move or resize), so a mode
  switch **destroys the window and creates the other one** (the WM places it
  anew; each mode keeps its engine state in the program). If this feels bad on
  the board, the alternative is one fixed window sized for Programmer.
- Layout, sizes and fonts: DEVELOP measures from `ui.h`'s font table (built-in
  fonts 0-4) and the widget sizes in `modules/apps/ui.md`. Aim: Standard about
  4 columns x 6 rows of buttons; Programmer adds the radio groups at the left or
  top and a 4 column hex keypad. 64-bit BIN is 64 digits plus 15 spaces: show it
  as two labels of 32 bits (the engine's text split at the middle space).
- The `View` menu check mark: if menu items can't show a check (see `UI_MENU`
  in `ui.h`), put the mode in the title ("Calculator - Programmer").

## Steps

1. `programs/calc/calc.c`: `main` (`ui_init`, window per mode, `ui_run`),
   button table (label, key code, grid position) as data, one callback for
   all buttons that calls `calc_*_key` and refreshes the labels, keyboard
   handling (`UI_KEY` or the window proc: see `ui.h`), menu, radio callbacks
   calling `calc_prog_set_*`. After each key, refresh: main display,
   expression line, the four base labels, and the enabled state of the digit
   buttons (`calc_prog_key_enabled`).
2. `kernel/main/rom.cmake`: `set(program_sources_calc ${ACE_UI})` and add `calc`
   wherever `wificonf` is listed to be built into `/sys`.
3. `programs/etc/start.menu`: the `[Accessories]` section.
4. Board test `test/board/calc.t` (pattern: `wificonf.t`: spawn from sh, drive
   the window through the WM test hooks used there; check at least: starts,
   `2+3*4=` in each mode gives 20 vs 14 on the display label, base change shows
   the same value in the labels, View switches modes, closing exits).
5. `.claude/modules/apps/calc.md` (created by 9.4c-a): add `calc.c` and the table
   to the Code map; `COVERAGE.md` for `calc.t`; `TASKS.md` (9.4c done); STATUS is
   the documentation session's job.
6. Run `make test` and `BOARD_TEST_ARGS="calc" make board-test` (`TEST.lock`).
   Commit with `Decisions:` and `Open questions:`; delete this plan file.

## Tests

Host: none beyond 9.4c-a's (the engines hold the logic; `calc.c` only maps keys).
Board: `calc.t` as in step 4.

## Ask Andre to try by hand (for STATUS)

Both modes with mouse and keyboard; the mode switch; width/sign changes with a
pending expression; a 64-bit BIN label fitting; the Accessories submenu.
