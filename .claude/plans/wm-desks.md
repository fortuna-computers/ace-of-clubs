# Plan 9.14a: virtual desktops in the WM (rules, switching, keys)

Goal: the WM keeps 4 desktops. Alt+1..4 switches, Alt+Shift+1..4 moves the
focused window. Alt+Tab lists only the current desktop. Programs aren't told
(no protocol change). The bar's numbers and the Windows menu come in 9.14b
(`wm-desks-bar.md`).

## Decisions

All the choices and the reasons for them are in `modules/apps/gui.md`, DECISIONS
"WM virtual desktops (9.14)". This plan adds only what the code needs:

- `#define WM_DESKS 4`. Desktops are numbered 0-3 in the code and shown as 1-4.
- New file `programs/wm/wm_desks.c`/`.h`, plain C and host-tested. It decodes the keys:
  ```c
  // A desktop key press: Alt+1..4 (switch) or Alt+Shift+1..4 (move the
  // focused window). The desktop 0-3, *move set; -1: not a desktop key.
  // Modifiers exactly Alt or Alt+Shift (either Alt key; Ctrl, GUI: no),
  // HID codes 0x1E-0x21 (the digit keys, so the layout's shifted
  // characters don't matter). Releases: -1.
  int wm_desk_key(const FcEvent *ev, bool *move);
  ```
  It also holds `wm_desk_reserved(mods, key)`, which `wm_menu.c`'s `reserved()`
  calls: Alt or Alt+Shift with HID 0x1E-0x21, or the characters '1'-'4'.
- `win_t` gets `uint8_t desk`. `wm_windows.c` gets `static uint8_t desk_now`
  (start at 0), plus a helper `hidden(w) = w->desk != desk_now`.

## Steps

1. **`wm_desks.c/.h`** with `wm_desk_key` and `wm_desk_reserved`. Add a host test
   `programs/wm/test/test_wm_desks.c` and a target in `kernel/Makefile` next to
   `test_wm_states` (`kernel/Makefile:283`). The wm program's sources are
   taken from its folder (`kernel/main/rom.cmake:53`); check that the new file gets built.
2. **Reserved keys:** `wm_menu.c` `reserved()` (`wm_menu.c:44`) returns
   "Alt+1..4" for them, so a program's `MENU_SET` with such a shortcut is
   refused, like Alt+Tab. Extend `test_wm_menu.c`.
3. **The desktop of a window** (`win_create`): a normal window or popup gets
   `desk_now`. A dialog (`owner_id`) gets its owner's desk. If the owner is
   hidden, the dialog is hidden too: its program can't see that, and it
   appears when the user goes there.
4. **Hiding:** `card_configure` (`wm_windows.c:379`) puts the window off screen
   when it is minimized **or** hidden (same formula). `visible()`
   (`wm_windows.c:388`) is false for hidden windows, so `focus_elsewhere` and
   the MRU picks skip them. `win_set_state` on a hidden window keeps its
   state, but neither places it on screen nor focuses it (a program's
   `WINDOW_STATE normal` on a window of another desktop). No `WM_EV_STATE` is
   sent for hiding. `wins_recreate` (kshell) keeps `desk`; it goes through
   `card_configure`, so hidden windows stay off screen. Check this.
5. **`desk_switch(n)`** (wm_windows.c, declared in wm.h):
   - Nothing if n == `desk_now`.
   - Close what is open: `switcher_close()`, `pmenu_close()`, `bar_close()`,
     and send `WM_POPUP_OUTSIDE` to each client popup on the old desktop (as
     `wm_windows.c:803` does).
   - Set `desk_now = n`. For every used window whose visibility changed,
     `card_configure` it. Flush the `wm_cmd` before it fills up:
     `wm_cmd_add` exits on overflow (`wm.c:103`).
   - Set the focus to `wm_mru_first(visible)`, or the root.
   - Windows coming back get Expose events from the card, and their programs
     redraw, as after a restore. Log `desktop N` with `wm_debug`.
6. **`desk_move(w, n)`**: move w's whole chain (`win_root(w)` and its dialogs)
   to desk n. If n is current, nothing happens. Then hide the windows
   (`card_configure`) and `focus_elsewhere`. Minimized windows can't have the
   focus, so the key only moves visible ones.
7. **`win_activate`** (`wm_windows.c:871`): if `w->desk != desk_now`, call
   `desk_switch(w->desk)` first. This covers Alt+Tab, the Windows menu and
   `start_open_app` (`wm_start.c:241`).
8. **Alt+Tab:** the switcher (`wm_switcher.c:111`) lists only the windows of
   the current desktop (filter `wins_mru()` by desk, minimized ones of this
   desktop included as today).
9. **Keys in `wm.c`** (`WM_KEY_FORWARD`, `wm.c:308`): right after
   `switcher_key` (which swallows every key while its box is open), add
   `wm_desk_key`. When it matches and no mouse button is held (`grab.active`
   false), call `desk_switch` or, for a move, `desk_move(win_focused())`. In
   both cases, call `wm_keys_keep` so the release doesn't reach the client.
   While the grab is active the key is swallowed and nothing happens.

## Tests

Host (`test_wm_desks.c`):
- Alt+1..4 → 0..3, not a move. Alt+Shift+1..4 → move. Right Alt works too.
- Ctrl+Alt+1, GUI+Alt+1, a bare 1, Alt+5, Alt+0 → -1. A release → -1.
- `wm_desk_reserved`: HID and character forms, with Alt and with Alt+Shift.
  Ctrl+1 and Alt+Ctrl+1 are not reserved.

Host (`test_wm_menu.c`): a set with shortcut Alt+2 is refused, Ctrl+2 is
accepted.

Board: `wm.t` must still pass (regression only; the battery can't press
Alt+digit on the card's keyboard). Add these to `.claude/COVERAGE.md`
"Checks by hand":
- Switch with windows on 2 desktops; each desktop keeps its own focus.
- Move a window with Alt+Shift+2; it comes back with Alt+2 and redraws.
- A minimized window stays minimized across switches.
- Alt+Tab lists only this desktop.
- A combo box drop-down closes when switching.
- After kshell, windows are still on their desktops.
- A Start menu item for a program running on another desktop switches there.

## Docs (in the same commit)

- `doc/user/apps/gui/wm.md`: a "Desktops" paragraph in "How to use it", the
  keys table (Alt+1..4, Alt+Shift+1..4), and Alt+Tab saying "this desktop's
  windows".
- `doc/developer/gui/wm-client.md`: under "Window states", a window on another
  desktop behaves like a minimized one (no mouse events, no focus, drawing
  dropped, Expose on return) but no `WM_EV_STATE` is sent. Under `wm_menu_set`,
  shortcuts Alt+1..4 and Alt+Shift+1..4 are refused.
- `.claude/modules/apps/gui.md`: add `wm_desks.c/.h` and `test_wm_desks.c` to the
  Code map.

## Open

See OPEN_QUESTIONS "WM virtual desktops (9.14)": `wm list` shows no desktop,
client popups hide with their desktop, and the WM's own dialog shows on every
desktop.
