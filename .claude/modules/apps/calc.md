# Calculator (`/sys/wm/calc`, task 9.4c)

One program, two modes, Standard (pocket calculator over `double`) and Programmer (64-bit integer, width, sign, base, whole expressions), switched from the window's View menu; Start menu: Accessories > Calculator. What it does for the user: `doc/user/apps/gui/calc.md`. The logic is two pure C engines, host-tested; `calc.c` only maps buttons and keys to key codes and shows the engines' text.

## Code map

- `programs/wm/calc/calc_keys.h`: key codes shared by both engines (clear keys are lower-case letters so they never clash with the hex digits).
- `programs/wm/calc/calc_std.[ch]`: Standard engine: immediate evaluation left to right, no precedence; entry text up to 16 digits; `%` pocket rule; `Error` until `C`/`CE`.
- `programs/wm/calc/calc_prog.[ch]`: Programmer engine: token array (64, one slot kept free for `=`) evaluated by recursive descent with C's precedence; parentheses up to 16; values are bit patterns masked to the width; `calc_prog_text` renders any base.
- `programs/wm/calc/calc.c`: `main`, `-p`; the button tables (`STD_BUTTONS`, `PROG_BUTTONS`: label, key, grid cell and span as data); the keys widget (takes the keyboard, maps keys); the display widget; radio groups; the View menu.
- `programs/wm/calc/test/test_calc_std.c`, `test_calc_prog.c`: host tests (in `make test`).
- `test/board/calc.t`: board smoke test (windows open and close, nothing refused).

## Decisions

- **Engines as plain structs, the window as glue (9.4c, 2026-12-13).** Plans `calc-engine.md`, `calc-ui.md` followed. `CK_CLEAR`, `CK_CLEAR_ENTRY` and the other non-printing keys are lower-case letters (`c`, `e`, `b`, `n`, `r`, `i`): the plan's `CK_CLEAR = 'C'` clashed with hex digit C. The Programmer `NOT` applies at once to a typed value and is a prefix token before an operand to come (`NOT (2+3)`). `%` after `*` or `/` shows the entry divided by 100 (50 * 10 % shows 0.1; `=` gives 5). Programmer buttons are not focusable and a full-window keys widget holds the keyboard, so Enter is always `=`. A mode switch opens the other mode's window and destroys this one (each engine keeps its state in the program); the title stays "Calculator", the View menu shows the mode with a check mark. A 64-bit BIN value takes two label lines (the text split at its last 32 bits).

## Open

- Repeat-`=`, the `Error` recovery rule (`C`/`CE` only), the pocket `%` rule, refusing digits past the width, the 64-token limit and stored operands keeping their bit pattern on a width change are provisional (OPEN_QUESTIONS).
- The window is recreated on a mode switch, so it may reappear at another place; `ui_window_resize` (9.3c3) could resize one window instead.
- The look on the board is unchecked.
