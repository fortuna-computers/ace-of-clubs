# Plan 9.14b: desktops on the menu bar and in the Windows menu

Goal: the bar shows the numbers 1-4, with the current desktop highlighted and
a click switching to it. The Windows menu groups the windows by desktop and
gets a "Move to desktop" submenu. Needs 9.14a (`desk_switch`, `desk_move`,
`win_t.desk`, `WM_DESKS`).

## Decisions

All the choices are in `modules/apps/gui.md`, DECISIONS "WM virtual desktops (9.14)".
This plan adds:

- The desktop part is not a menu: it has no drop-down. It is a new bar part,
  `PART_DESKS`, placed on the right before `PART_WINDOWS`. `parts_menu(PART_DESKS)`
  returns NULL. The bar's layout (`wm_menubar.c:37-41`, `right_w`) must still
  reserve its width. Read how `wm_menubar.c` lays out the right parts and
  hit-tests titles before choosing between these two ways of adding it:
  (a) extend the part list with a flag "no menu, clicks go to
  `parts_click(part, x)`", or (b) give the part its own hit test in
  `bar_mouse`. Pick the smaller change.
- Drawing: four cells, each one digit wide plus `PAD` on each side, in the
  bar's font. The current desktop is drawn as an open title is (the
  highlight colors `parts_draw_title(..., open=true)` uses); the others are
  drawn as closed titles.
- After every `desk_switch`, the bar redraws that part (a hook in wm.h:
  `bar_desks_changed()`).
- Windows menu (`wm_barparts.c` `windows_menu()`):
  - The windows are grouped by desktop 1-4, in MRU order inside each group.
    Each group that has windows gets a disabled heading "Desktop N", and the
    groups are separated by separators. The current desktop's checked
    (focused) mark stays as it is today.
  - Then a separator, and "Move to desktop" (a submenu of 1-4) for the
    focused window. The current desktop's item is disabled. The submenu itself
    is disabled when there is no focused window.
  - The item ids must not collide with window ids: use a range above the
    window ids, e.g. 0xFF01-0xFF04, after checking `parts_pick`
    (`wm_barparts.c:334`).
  - Picking a window still calls `win_activate`, which switches desktop (9.14a).

## Steps

1. Add `PART_DESKS` to the part enum (`wm.h`), to the bar's layout and to its
   hit test, and draw the part. Clicking a cell calls `desk_switch`.
2. Add the `bar_desks_changed()` hook and call it from `desk_switch`.
3. Build the grouped Windows menu and the Move submenu, and handle the new
   picks in `parts_pick`. If the grouping logic is more than a few lines, put
   it in plain C (in `wm_desks.c`: e.g. `wm_desk_order(ids, desks, n, out)`)
   and test it on the host.
4. Docs: `doc/user/apps/gui/wm.md`: the bar's numbers (in "What it does"),
   the Windows menu's groups and "Move to desktop". Retake the `wm.png`
   screenshot if it's easy (`kernel/tools/screenshot.py`). Add new files to
   `modules/apps/gui.md`'s Code map, if any.

## Tests

- Host: the grouping (if it's in `wm_desks.c`): empty desktops get no
  heading, MRU order is kept inside each group, a single desktop in use gets
  one heading.
- Host (`test_wm_parts.c`): the Move submenu disables the current desktop.
  With no focused window, it is disabled.
- Board: `wm.t` must still pass. Add to COVERAGE "Checks by hand": the
  highlight follows Alt+digit and clicks; the Windows menu across desktops;
  "Move to desktop".

## Open

None of its own; see 9.14a.
