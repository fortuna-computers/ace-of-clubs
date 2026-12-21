# Plan 18.3.2: Terminal as a top-level Start menu entry

## Goal
Terminal leaves the Programming submenu and becomes its own entry at the top of the Start menu.

## Decisions
gui.md "Terminal at the top of the Start menu (18.3.2)". No code change: only the menu file.

## Facts (checked)
- `programs/etc/start.menu` is packed as `/sys/etc/start.menu`. Entries before any `[...]` come
  first, `-` is a separator. The file's header comment (lines 1-17) explains both.
  `Terminal = /sys/wm/term` is currently the first entry under `[Programming]`.
- The WM reads the file each time the menu opens (`doc/user/configuration.md` "The Start menu").

## Steps
1. In `programs/etc/start.menu`, before `[Accessories]`: `Terminal = /sys/wm/term`, then a line
   `-`. Remove `Terminal` from `[Programming]`.
2. Check that the menu parser accepts a separator between top-level entries and the first
   submenu (find the parser with `grep -rn "start.menu" programs/wm/wm`). If it does not, leave
   the separator out and say so in the commit message.
3. Docs: `doc/user/apps/gui/term.md` line 6 and line 23 ("From the Start menu, choose
   **Terminal**": still true; say it is at the top). `doc/user/apps/gui/wm.md` line ~45 (the
   list of `start.menu` sections): add that Terminal comes first.
4. Board check: `make flash`, open the Start menu, take a screenshot with
   `kernel/tools/screenshot.py` and check that Terminal opens. If `wm.t` asserts the menu's
   rows, run it: `BOARD_TEST_ARGS="wm" make board-test`.

## Tests
No host test (data file). `wm.t` if it checks the menu, plus the screenshot.
