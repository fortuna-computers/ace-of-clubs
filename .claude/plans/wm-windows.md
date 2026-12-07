# Plan: task 9.1.3, minimize, maximize, Alt+Tab, the window list

A DEVELOP session follows this plan alone; ask Andre before departing from
it. **Needs 9.1.1 built** (bar, menus, theme; `.claude/plans/wm-menus.md`).
It doesn't need 9.1.2, but if 9.1.2 is built first, put the Windows icon
left of its Wi-Fi icon. Read first: `doc/wm.md`, `programs/wm/wm.h`,
`sdk/wm/wm_proto.h`, `.claude/modules/apps/gui.md`, DECISIONS "WM menu bar
(9.1.1)" and "WM window states (9.1.3)".

## Goal

Normal windows can be **minimized**, **maximized** and restored by the user
(title-bar boxes, double-click, the Windows menu, Alt+Tab) and by their own
program. A **Windows icon** on the bar lists every window. **Alt+Tab** shows
a switcher box.

## Decisions (Andre, 2026-12-07)

1. **Window list: a Windows icon on the bar's right** (left of Wi-Fi and the
   clock once 9.1.2 exists). It opens a drop-down of every normal window by
   title: the focused one checked (✓), minimized ones in brackets
   (`[Editor]`). Picking one restores it if needed, then raises and focuses
   it.
2. **Alt+Tab is a switcher box:** while Alt is held, a WM box in the middle
   of the screen lists the windows in most-recently-used order. Each Tab
   moves down and Shift+Tab up (both wrap). Releasing Alt restores, raises
   and focuses the chosen window. Esc cancels. One quick Alt+Tab switches
   to the previous window. Alt+Tab and Alt+Shift+Tab are WM-only keys (9.1.1
   already refuses them as shortcuts).
3. **Double-click on the title bar toggles maximize.**
4. **Protocol:** an event `WM_EV_STATE(window, state)` on every change; a
   request `WINDOW_STATE(window, state)` for a program to minimize, maximize
   or restore its own window; a create flag **`WM_WINDOW_FIXED`** (no resize
   zones, no maximize box, no double-click) for dialogs. Drawing to a
   minimized window is accepted and dropped by the WM; on restore the card's
   Exposes make the program redraw.

## Protocol

If 9.1.1's version 2 has already been committed, this is version 3;
otherwise stay at 2. In both cases a client of another version gets
`EPROTO`.

| Dir | Type | Message | Fields |
|---|---|---|---|
| to WM | 0x16 | WINDOW_STATE | window (u16), state (u8: 0 normal, 1 minimized, 2 maximized) |
| to client | 0x99 | STATE | window (u16), state (u8) |

- WINDOW_CREATE's flags get bit 2, `fixed`. `wm_window_spec` gets
  `bool fixed`.
- LIST_WINDOW's flags get bit 4 minimized, bit 5 maximized, bit 6 fixed.
  `wm list` prints `minimized`, `maximized`, `fixed`.
- WINDOW_STATE errors (as `WM_EV_ERROR`): `EPERM` another client's window;
  `EINVAL` a popup, an unknown state, or maximized on a fixed window. A
  request for the state the window is already in does nothing (no event).
- STATE goes out after the change, after any GEOMETRY it caused. A new
  window starts normal and gets no STATE.

Library: `int wm_window_state(uint16_t win, uint8_t state);` (async),
`WM_STATE_NORMAL/MINIMIZED/MAXIMIZED`, `WM_EV_STATE` with `ev.state.window`
and `ev.state.state`.

## How the WM does it

- **Frames:** the title bar gets three boxes on the right:
  minimize, maximize (the maximize box becomes "restore" while maximized),
  close. Fixed windows have minimize and close only. Each box is a button
  zone. Zone sets: 0 normal (move, resize, three buttons), 1 fixed (move,
  two buttons, no resize), 2 maximized (three buttons, no move or resize).
  Drawn with 9.1.1's theme (box glyphs as in mockup 1).
- **Maximize:** the outer rectangle becomes the screen below the bar (the
  work area). The WM keeps the normal rectangle and gives it back on
  restore. The program gets GEOMETRY then STATE. A maximized window can't
  be moved or resized by the mouse (zone set 2); CONFIGURE from its program
  restores it first, then applies (provisional).
- **Minimize:** the card has no hide command. The WM moves the window off
  screen (outer x = screen width; the card clips it) and remembers its
  rectangle. It isn't drawn, gets no mouse events and loses the focus. The
  focus goes to the most recently used visible window, or the root. The
  program's open popups get `WM_EV_POPUP_OUTSIDE`, as if clicked away. Its
  DRAW batches are read and dropped (counted; `wm -v` logs it). GEOMETRY is
  **not** sent for the off-screen move: the program keeps its last real
  geometry. Restore moves it back, raises it, and the card's Exposes follow.
  A minimized window keeps its card window, so the budget is unchanged.
- **MRU order:** a list of normal windows by last focus, kept in
  `wm_windows.c`. Used by the switcher and by the focus after minimize or
  destroy. The Windows menu instead lists windows in **stacking order**,
  top first (provisional, like the Mac's Window menu).
- **Windows icon:** a small "two stacked windows" bitmap in `bar_text`. Its
  drop-down reuses 9.1.1's menu machinery (WM-owned items; ids map to
  windows). With no windows, one disabled item "No windows". Titles cut to
  40 bytes. In 9.1.1/9.1.2's keyboard order it sits before Wi-Fi.
- **Switcher box:** a WM-owned popup window, centered, one row per window
  (title, `[minimized]` marked), the chosen row highlighted, about 12 rows
  visible (scrolls to keep the choice in view, provisional). It uses one of
  the menu window slots (a menu open at Alt+Tab is closed first), so the
  WM's reserved budget stays 9.1.2's 4. With one window or none, Alt+Tab
  does nothing.
- **Alt release:** the card sends modifier key releases (HID 0xE2/0xE6);
  the switcher ends on the release of either Alt key. Keys other than Tab,
  Shift, Esc and the arrows (Up/Down move like Shift+Tab/Tab) are swallowed
  while it's open.
- **Double-click:** two presses of button 0 on the title bar (outside the
  boxes) within 400 ms and 4 px (provisional) toggle maximize. The card
  starts a drag on the press, so the WM must ignore a drag of zero length.
  Check what the card sends for a click on a move zone and handle it in
  `win_frame_button`/the route.
- **kshell recovery** (`wins_recreate`) restores states: minimized windows
  stay off screen, maximized ones keep the work area and zone set 2.
- **Theme reload** (9.1.1): a font change moves the bar's bottom, so
  maximized windows are re-fitted to the new work area (GEOMETRY sent).

Pure parts, host-tested (`programs/wm/test/`): MRU list (focus, destroy,
minimize), the switcher's state machine (Alt down/Tab/Shift+Tab/arrows/Esc/
Alt up → chosen window or cancel), double-click detection, maximize and
restore rectangle math (work area, restore after a theme change).

## Steps

1. Protocol and library (WINDOW_STATE, STATE, fixed flag, LIST bits) with
   host tests.
2. Zone sets, three boxes, maximize/restore, double-click.
3. Minimize/restore (off screen, focus, popups, dropped draws).
4. MRU list and the Alt+Tab switcher.
5. The Windows icon and its drop-down.
6. wmdemo: a third window created fixed, menu items Minimize and Maximize
   (exercising WINDOW_STATE), printing STATE events. wmtest/wm.t (below).
7. Docs: `doc/wm.md` (states, the boxes, double-click, Alt+Tab, the Windows
   menu, fixed windows, WINDOW_STATE/STATE, LIST flags),
   `.claude/modules/apps/gui.md`, COVERAGE.md.

## Tests

Host: as listed under "Pure parts", plus the proto round trips and the
errors' rules (popup, fixed + maximized, unknown state).

Board (`wm.t` via `wmtest`, requests instead of a mouse):
- WINDOW_STATE maximized: GEOMETRY equals the work area minus the frame,
  then STATE maximized; `wm list` shows `maximized`. Restore: GEOMETRY back
  to the old rectangle, STATE normal.
- WINDOW_STATE minimized: STATE minimized, no GEOMETRY; `wm list` shows
  `minimized` and the window isn't `focused`; a DRAW to it gets no error.
  Restore: STATE normal, `focused`.
- A second window: minimizing the focused one moves the focus to the other
  (FOCUS events).
- Errors: another client's window `EPERM`; a popup, state 3, and maximized
  on a fixed window `EINVAL`. The same state twice: no second event.
- A fixed window: `wm list` shows `fixed`.

By hand (`wmdemo`; commit and STATUS "Ask Andre"): the three boxes;
double-click; dragging a maximized window (nothing happens); the Windows
menu with minimized entries; Alt+Tab, held with several Tabs, Shift+Tab,
Esc, a quick tap; minimize while a popup is open; kshell with one window
minimized and one maximized; `config set wm.font 2` + `wm reload` with a
maximized window.

## Open questions (provisional choices; record them in OPEN_QUESTIONS.md)

- Minimize = moved off screen (the card has no hide command; a card
  command could replace this later).
- The Windows menu is in stacking order and the switcher in MRU order.
- CONFIGURE on a maximized window restores it first.
- Double-click: 400 ms, 4 px.
- The switcher shows about 12 rows and scrolls.
- No keyboard shortcuts for minimize, maximize or close (Alt+F4 and the
  like) yet.
