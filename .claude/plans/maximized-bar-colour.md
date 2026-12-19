# 9.27 Maximized windows: the menu bar in the title bar's colours

## Goal
While the focused window is maximized, the menu bar (already its title bar since 9.20: the
minimize/restore/close buttons right of the clock) is drawn in the focused title bar's colours
instead of the bar's own. Everywhere else the bar is unchanged.

## Decisions
See `modules/apps/gui.md`, DECISIONS "Maximized bar colours (9.27)". What the code needs beyond it:

- New in `programs/wm/wm/wm_theme.h` / `wm_theme.c` (plain C, host-tested):
  ```c
  typedef struct {
      uint8_t fill, text;          // the bar's background; its texts and icons
      uint8_t lit, lit_text;       // an open title, the current desktop cell, a pressed button
  } wm_bar_colors;

  // The menu bar's colours: maximized (the focused window is maximized, the bar is its
  // title bar) gives title_focused/title_focused_text with menu/menu_text when lit;
  // otherwise bar/bar_text with highlight/highlight_text.
  wm_bar_colors wm_theme_bar_colors(const wm_theme *t, bool maximized);
  ```
- The condition is the one that shows the buttons: `win_focused_maximized() != NULL`
  (`wm_menubar.c`, `draw_bar` sets `buttons_shown` from `mx.buttons_w > 0`). `bar_state_changed`
  (`wm_menubar.c:~704`) already redraws the bar exactly when that flips; `bar_focus_changed`
  redraws on every focus change. No new redraw trigger is needed.
- Unchanged: bevel and bottom edge lines (`t->bevel`, `t->edge`), the red marks (Wi-Fi off, muted),
  the Start card image, drop-downs and the calendar/volume popups (`bar_draw_frame`, `draw_row`).

## Steps
1. `wm_theme.h/.c`: add `wm_bar_colors` and `wm_theme_bar_colors` as above.
2. `wm_menubar.c`, `draw_bar`: compute `wm_bar_colors bc = wm_theme_bar_colors(t, buttons_shown)`
   once (after `buttons_shown` is set) and use it for `fc_clear` (was `t->bar`), the program titles
   (open: `bc.lit` / `bc.lit_text`, else `bc.text`), and pass it on to `draw_buttons`,
   `parts_draw_desks` and `parts_draw_title`.
3. `draw_buttons` (`wm_menubar.c:~76`): take the colours (`bc.lit` fill when down, `bc.lit_text`/`bc.text`).
4. `wm_barparts.c`: `parts_draw_desks(c, x, h)` and `parts_draw_title(c, part, x, w, h, open)` get a
   `const wm_bar_colors *` parameter (declarations in `wm.h`) instead of reading
   `highlight`/`highlight_text`/`bar_text` from the theme. Grep for other callers of both.
5. Leave `bar_create_popup(..., wm_theme_now.bar)` (`wm_menubar.c:~690`) as is: `draw_bar` clears
   the whole bar right after.
6. Docs: `doc/user/apps/gui/wm.md`, the maximized paragraph (~line 51): one sentence, "the menu bar
   takes the focused title bar's colours while it stands in for the title bar". Add the new helper
   to the `wm_theme.c` line of the Code map in `modules/apps/gui.md` only if that line lists functions.
7. COVERAGE: append to the "Maximized windows (9.20)" hand-check line (`.claude/COVERAGE.md`
   ~line 528): the bar turns blue with white text/icons while the maximized window has the focus,
   back to white on focus to a normal window or the desktop; an open menu title, the current
   desktop cell and a pressed button show as a white tab; Wi-Fi off/muted marks stay readable.
8. `TASKS.md`: move 9.27 to `TASKS_DONE.md`; delete this plan file in the same commit.

## Tests
Host, `programs/wm/wm/test/test_wm_menu.c` (where the theme tests are):
- defaults, not maximized: fill 15, text 0, lit 3, lit_text 15 (bar, bar_text, highlight, highlight_text).
- defaults, maximized: fill 3, text 15, lit 15, lit_text 0 (title_focused, title_focused_text, menu, menu_text).
- a loaded custom theme (distinct values for all eight keys): each case returns its own four keys,
  so a mix-up between e.g. `title` and `title_focused` or `menu` and `highlight` fails.
`make test` in `kernel/` and the WM build. Board: no battery change (the battery cannot see colours);
the look is the COVERAGE hand check of step 7.

## Open
Nothing.
