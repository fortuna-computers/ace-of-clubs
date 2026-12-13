# Plan: 9.2.15b Double-click on the title bar maximizes / restores

## Goal
A double-click with the left button on a window's title bar toggles maximized and
normal, like the maximize box. **Needs the card change** in
`git show 3ff2db9:doc/card-prompts/card-title-double-click.md` (paste it into a card session) first: don't start until the card
project has it (check its `doc/protocol.md` § Events for "move zone").

## Why the card
The title bar is a move zone (0x97 action 1): the card drags on a press there and
sends the WM nothing, and presses it keeps are never marked as double. The agreed
fix (Andre, 2026-12-08; the card's own OPEN_QUESTIONS proposal): the card sends the
second press of a double click on a move zone as a normal mouse-button event
(frame part, flags bit 5) and its release, and starts no drag. Maximized windows
have no move zone (frame kind MAXIMIZED), so their title-bar presses already reach
the WM as frame-part mouse-button events and are already marked.

## Decisions
- Toggle: normal -> maximized, maximized -> normal. Same rules as the maximize box
  (`programs/wm/wm_windows.c` ~line 734, `BOX_MAXIMIZE`): nothing for a fixed
  window (`w->fixed`); a window blocked by a dialog is activated instead
  (`win_blocked`, as `BOX_CLOSE` does). Popups and dialogs without a maximize box:
  nothing.
- Only the title bar (y inside the title height, not on a box), left button,
  `pressed && double_click`, part `FC_PART_FRAME`. The release that follows is
  swallowed (not sent to the program).

## Steps
1. Find where the WM gets frame-part mouse-button events (`programs/wm/wm.c`
   `mouse()`, `wm_route.c`); add a `win_title_double_click(win_t *w, x, y)` in
   `wm_windows.c` that hit-tests the title (reuse the frame geometry used to build
   the zone set) and toggles with `win_set_state`.
2. `doc/`: if the window-manager user page exists (12.2), one line on it.
3. Host test in the WM's tests (the frame geometry / toggle rule, if the existing
   tests cover `wm_windows.c`); otherwise a `wmtest` check is not possible (no
   synthetic card double-click): hand check.
4. TASKS.md 9.2.15b: Implemented ✅; delete this file and the card prompt; remove
   the title-bar item from OPEN_QUESTIONS "Window manager" and STATUS "Seen, not
   fixed".

## Verification
`make test`; `BOARD_TEST_ARGS="wm" make board-test`; by hand: wmdemo, double-click
a title (maximizes), again (restores), a dialog's title, a fixed window, a single
click-and-drag still moves the window.
