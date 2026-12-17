# Plan: maximized windows without a frame (task 9.20)

## Goal
A maximized window covers the whole work area with no frame, and the menu
bar acts as its title bar: while the focused window is maximized, the bar
shows minimize, restore and close buttons right of the clock.

## Decisions
`modules/apps/gui.md`, Decisions "Maximized windows without a frame (9.20)".
What the code needs beyond it:
- Maximized insets are all 0; the outer rectangle = the client = `wm_work_area(...)`
  (`programs/wm/wm/wm_states.c:113`). No card or protocol change: the card
  takes per-window insets (`fc_set_insets`, already used in
  `wm_windows.c:1080`), and the client only sees a bigger `WM_EV_GEOMETRY`.
- The buttons: three squares, each `wm_bar_h()` wide, order minimize, restore,
  close (close at the screen's right edge). Glyphs: the ones `wm_frame_draw`
  draws for the boxes (`wm_windows.c:305-336`, restore = the "two small
  windows" glyph); move them into a shared helper rather than copying them.
  Colors: bar text on the bar background; highlight colors while pressed
  (pressed = between press and release over the same button; act on the
  release inside it, like the frame boxes, `wm_windows.c:855`).
- Shown only when the focused window (`wm_focus`) is a maximized, not
  minimized, normal window. Any focus or state change that flips this
  relayouts and redraws the bar.
- Actions: minimize = `win_set_state(w, WM_STATE_MINIMIZED)`; restore =
  `WM_STATE_NORMAL`; close = what `BOX_CLOSE` does today (a blocked window
  activates its dialog instead, `wm_windows.c:858`). Factor the frame-box
  handler's body into one function per box both callers use.
- Double click on the bar outside every title, desktop cell and button,
  with a maximized focused window: restore it. The card marks
  `double_click` on any window's second press
  (`sdk/fortuna_client/fortuna_client.h:426`).
- F10 navigation skips the buttons (they are not menu titles, like the
  desktop cells, `wm_menubar.c:487`).

## Steps
1. **Insets per state** (`wm_windows.c`). Add a helper
   `static FcInsets insets_for(const win_t *w)`: `{0}` for popups and for a
   maximized window (or a minimized one whose `unminimize` is maximized),
   else `wm_frame_insets()`. Use it:
   - in `win_set_state` (`:957`): when the insets change, send
     `fc_set_insets` before `card_configure`, and keep `w->insets` in step.
     Maximize: `w->normal = w->outer` (framed) as today, then
     `w->outer = work_area()`. Restore: `w->outer = w->normal` and the frame
     insets back. Minimize/unminimize keep the insets of the state it
     returns to (a minimized-from-maximized window stays at 0 insets).
   - in the theme reload loop (`:1051-1086`): `w->normal` is a framed
     rectangle, so reframe it with the old and new **frame** insets
     (not `w->insets`, which is 0 while maximized); set `w->insets` from
     `insets_for(w)`.
   - window creation (`:640`) is unchanged: new windows start normal.
   - `draw_frame` (`:389`): nothing to draw for a maximized window (no
     frame part left). Check `wm_frame_draw` is not called with zero insets
     elsewhere (Expose of the frame part).
2. **Zone set**: `WM_FRAME_MAXIMIZED` gets no zones (no boxes, no move,
   no resize). Check that `fc_define_zone_set` with n = 0 is accepted by the
   card (grep `~/prj/fortuna-graphics-card/doc/protocol.md` for the zone set
   command); if not, give it one zone of zero size. `win_title_double_click`
   no longer applies to maximized windows (no title bar).
3. **Bar buttons** (`wm_menubar.c`, `wm_barparts.c`, `wm_menu.h`).
   - `wm_menu_metrics` gets `int buttons_w` (0 or 3 * bar height): room at
     the screen's right edge, right of the right titles. `wm_menu_bar_layout`
     (`wm_menu.c`) puts the right titles flush against `screen_w - buttons_w`
     and the desktop cells left of them (`desks_x`, `wm_menubar.c:51`);
     program titles that don't fit are left out as today.
   - `bar_metrics()` sets `buttons_w` from "the focused window is
     maximized" (a small function in `wm_windows.c`, e.g.
     `win_t *win_focused_maximized(void)`, declared in `wm.h`).
   - Draw the buttons in the bar's draw (`wm_menubar.c:205-230`), after the
     titles.
   - Pointer (`wm_menubar.c:470-520`): before the menu handling, like the
     desktop cells: a press on a button marks it pressed (redraw), a release
     inside the same button acts (step "Actions" above), a release elsewhere
     unpresses. Then the double click on an empty bar part restores.
   - Relayout and redraw the bar when the condition flips: focus changes
     (where the bar already rejoins on focus change: the program's menus
     follow focus) and `win_set_state` of the focused window. Find the
     existing "focused window changed" hook in `wm_menubar.c` and add the
     state change.
4. **Tests** (below), then `doc/` pages, then the Code map.

## Tests
Host (`programs/wm/wm/test/`, `make test` in `kernel/`):
- `test_wm_menu.c`: bar layout with `buttons_w` 0 and 3*h: the right
  titles end at `screen_w - buttons_w`; the desktop cells move left by the
  same amount; a long program menu loses titles to the room taken, never
  overlapping the buttons; `buttons_w` 0 gives today's layout exactly.
- `test_wm_states.c`: `wm_reframe` of a framed normal rectangle with the
  frame insets (font change while maximized) gives the same client size.
- If the insets choice is a pure function (`insets_for` on a state and
  `unminimize`), host-test it: normal, fixed, maximized,
  minimized-from-maximized, minimized-from-normal, popup.

Board (`programs/tests/wmtest/wmtest.c:842`, run by `test/board/wm.t`):
- Change the maximize check: the GEOMETRY is now `x == 0`,
  `y == BAR_H`, `w == s->width`, `h == s->height - BAR_H`.
- Restore still gives 50,100 200x100 (unchanged check).
- Add: maximize, minimize, restore through `WINDOW_STATE`: comes back
  maximized with the frameless geometry (`x == 0, y == BAR_H`).
- Add: maximize, then `config set wm.font` + `wm reload` (or whatever the
  test already uses for a theme change, if any): still `x == 0`, `y` the new
  bar height. Skip if wmtest has no theme-change path; then it's a hand check.

Hand checks (add to `.claude/COVERAGE.md`, "Checks by hand"): the three
buttons appear right of the clock only when a maximized window has the focus
and go when it doesn't (click the desktop, Alt+Tab to a normal window);
each button works; pressed look; double-click on empty bar restores; a
maximized `term`/`ide` fills the screen edge to edge with no gap; a dialog
opened over a maximized window (blocked: close activates the dialog);
`wm reload` with another font while maximized; F10 skips the buttons.

## Docs (DEVELOP updates them in the same commit)
- `doc/user/apps/gui/wm.md`: "What it does" (bar's right side: the three
  buttons while a maximized window has the focus) and "How to use it",
  Maximize (no frame, whole screen below the bar, the bar's buttons,
  double-click on the empty bar restores; title-bar double click only
  maximizes now).
- `doc/developer/gui/wm-client.md:104-106`: a maximized window's client
  part is the whole work area (no frame).
- Screenshot `doc/user/apps/gui/img/wm.png` unchanged; a new shot of a
  maximized window is optional (`kernel/tools/screenshot.py`).
- `.claude/modules/apps/gui.md` Code map: only if a file is added.

## Open (provisional, not asked)
- The pressed look is the highlight colors; no hover look (the bar has
  none for titles either).
- A maximized window that loses the focus keeps no buttons anywhere; it
  can be restored through the Windows menu or by focusing it.
