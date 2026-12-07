# Plan: task 9.2.9, popup (context) menu

A popup menu at a point, drawn and run **by the WM** with the menu bar's
code, look and keys; the widget library (`sdk/ui/`) asks for it and gets the
pick back. Plus a context message in the core so right-click and the
keyboard open it the same way. **Needs 9.2.1 built** (`.claude/plans/ui-core.md`
until developed, then its commit and `.claude/modules/apps/ui.md`); 9.2.7's
list box for the last step (right-click selection; skip that step if 9.2.7
isn't built yet and say so in the commit). Read DECISIONS "Scrollbar, list
box, drop-down, popup menu (9.2.6-9.2.9)" and "WM menus, Start menu and
window states as built (9.1.1-9.1.3)" first; the WM's menu code is
`programs/wm/wm_menu.{h,c}` (rules, host-tested) and `wm_menubar.c`
(drawing, the open state); client docs `doc/wm.md` "Menus".

## Decisions taken (Andre, 2026-12-07)

1. **The WM draws it:** one new request opens the WM's own drop-down at a
   point, with the menu bar's code, look and keys. Why: one look and one
   implementation of menu navigation; the WM already takes the keys while
   a menu is open.
2. **The program always learns that it closed:** one reply after a pick or
   a dismissal (Esc, a press outside), so widgets can drop a "context"
   highlight.
3. **Keyboard:** Shift+F10 and the Menu key open the context menu of the
   focused widget, through the same core message as a right-click.
4. **Contents:** the `wm_menu_item` data without the title level: depth 0
   an item, depth 1 a submenu item; submenus allowed; shortcuts are shown
   as hints but not bound (the window's menu bar binds keys).

## Protocol (`sdk/wm/wm_proto.h`; the next `WM_PROTO_VERSION`)

9.2.1 takes version 4 and 0x33/0x9A/0x9B: check `wm_proto.h` and use the
next version and free type numbers (proposed below).

| Direction | Type | Message | Fields |
|---|---|---|---|
| to WM | 0x17 | MENU_POPUP | window (u16), x, y (i16, the window's client coordinates), count (u16), items (`wm_menu_encode`) |
| to client | 0x9C | MENU_POPUP_DONE | window (u16), picked (u8: 0/1), id (u16: the item, when picked) |

- **Checks** (refusal = `WM_EV_ERROR` for MENU_POPUP, nothing opens):
  `EPERM` another program's window; `EINVAL` an unknown or minimized
  window, a depth above 1, a submenu parent with no items, nothing
  pickable (empty, only separators), the MENU_SET item checks that apply
  (label length, separators, ...). `EMSGSIZE` in the library, like
  `wm_menu_set`. Popup windows of the program may own one too.
- **One popup menu at a time**, the WM's. A new MENU_POPUP while one is
  open closes it first (MENU_POPUP_DONE picked 0 to its owner). Opening one
  closes the bar's open menu; opening the bar (F10, a click on it) closes
  the popup menu (DONE picked 0).
- **Closed without a pick** (DONE picked 0): Esc, a press outside it (the
  press is swallowed, as the bar's), its window destroyed (no DONE: the
  window is gone) or minimized, the client gone (nothing sent), Alt+Tab,
  LOST/kshell (the WM's windows are recreated; the menu is not).
- **Pick:** DONE picked 1 with the id. The menu bar's `WM_MENU` is not
  sent for popup picks.
- **Placement:** the point on screen = client origin + (x, y). The menu's
  top-left goes there; past the right edge it opens to the left of the
  point; past the bottom, above it; never above the bar's strip; still too
  tall: cut as the bar's drop-downs are (OPEN_QUESTIONS). Submenus as in
  the bar.
- **Mouse:** like an open drop-down of the bar: moving over items
  highlights them; resting over a parent opens its submenu; a release over
  an item picks it (so press-drag-release from the right press that opened
  it works); a release elsewhere leaves it open; a click on an item picks.
  A release over the point where it opened, within 4 px and before any
  move, never picks (the right press that opened it).
- **Keys** (the WM takes them all while it is open, as for the bar):
  Up/Down, Right into a submenu, Left out of one (at the top level:
  nothing), Enter picks, Esc closes (from a submenu: back one level, as the
  bar does). Shortcuts are drawn but not bound.
- **Shift+F10 goes to the program** (a WM change): today F10 with any
  modifier is the WM's (`wm_menu.c`'s reserved keys, `bar_key`). Make it
  F10 without Shift; Shift+F10 is then a reserved shortcut no longer, and
  reaches the focused window like any key. Update `doc/wm.md`.
- **Library (`sdk/wm`):** `int wm_menu_popup(uint16_t win, int x, int y,
  const wm_menu_item *items, size_t n)` (asynchronous), event
  `WM_EV_MENU_POPUP_DONE` with `popup_done.window`, `.picked`, `.id`.
- **WM side:** reuse `wm_menu`'s layout and navigation: one way is to
  build a `wm_menu` with a synthetic title (depth 0) above the items
  (depths + 1) and run the existing open-drop-down state with no bar
  drawn, positioned at the point. Keep `wm_menubar.c` from growing much
  past ~550 lines: if it does, put the popup menu in `wm_popupmenu.c`
  (and add it to the Code map in `.claude/modules/apps/gui.md`).
- `wm list` unchanged.

## Widget library

```c
int ui_popup_menu(ui_widget *w, int x, int y, const wm_menu_item *items, size_t n);
// x, y in w's coordinates. Then, on w: UI_MENU (arg: the item id, as the
// window's UI_MENU) when picked, and always UI_MENU_CLOSED (arg NULL)
// after it. Errors from the WM come back as logged lines (no callback).
typedef struct { int x, y; bool keyboard; } ui_context;
// UI_MSG_CONTEXT (arg ui_context *, widget coordinates); event UI_CONTEXT
```
- The library remembers which widget asked; the DONE goes to it (dropped,
  logged at debug level, if it was destroyed meanwhile). A second
  `ui_popup_menu` before the first's DONE: the first widget gets its
  `UI_MENU_CLOSED` when that DONE arrives (the WM sends it).
- `UI_MENU` on a widget reuses the window's event number: a callback on a
  window gets both its menu bar's picks and its own popup menus' picks.
- **`UI_MSG_CONTEXT`:** a right-button press sends `MOUSE_DOWN` and then
  `UI_MSG_CONTEXT` (pointer position) to the widget under the pointer;
  Shift+F10 or the Menu key (HID 0x65) send it to the focused widget (or
  the window) with `keyboard` true, at (0, widget height). Unhandled, it
  bubbles to the parents and the window, the coordinates converted to each.
  `ui_default_proc` handles it by emitting `UI_CONTEXT` (arg the same
  `ui_context *`) when a callback is set on the widget (1), else 0. A
  disabled widget: no message, it goes to the first enabled parent.
- **List box (9.2.7):** a right press on a row that isn't selected selects
  it (as a left click would, `UI_CHANGED`); on a selected row, the
  selection stays. Keyboard context: at the current row's bottom-left.

## Programs

- `uidemo`: a right-click (or Shift+F10) on the window background opens a
  menu with items, a separator, a disabled item, a checked item and a
  submenu; the pick is printed; a list box with its own context menu.
- `uitest`: a mode that sends a popup menu (no WM error after `wm_sync`;
  `wm list` shows nothing new: the WM's windows aren't listed), and
  refusals: an empty set and a depth-2 item give `EINVAL` events.
- `wmtest` (the WM's board test program, see `test/board/wm.t`): MENU_POPUP
  refusals (another client's window: `EPERM`, unknown window).

## Tests

WM host tests (`programs/wm/test/`): the popup set's checks (depths,
empty, separators only, label length); placement (corner, right edge flip,
bottom flip, under the bar); navigation through the same rules as the bar
(Down, Right into a submenu, Left out, Esc in a submenu then at the top,
Enter picks, disabled items skipped); the opening release doesn't pick;
a second popup replaces the first (DONE 0 for it); F10 still the WM's,
Shift+F10 not reserved any more (a shortcut on it is accepted).

Library host tests (`sdk/ui/test/`, fake backend): `ui_popup_menu` sends
the request with the point converted to client coordinates; DONE picked
emits `UI_MENU` then `UI_MENU_CLOSED` on the asking widget; DONE 0 only
`UI_MENU_CLOSED`; the asking widget destroyed meanwhile: nothing, no
crash; right press: `MOUSE_DOWN` then `CONTEXT`; Shift+F10 and the Menu
key: `CONTEXT` with `keyboard` on the focused widget; bubbling with
converted coordinates; `UI_CONTEXT` callback stops the bubbling; disabled
widget skipped; list box right press selection rules.

Board: `ui.t` runs the new uitest mode; `wm.t` the new wmtest checks.

## Steps

1. Protocol, `sdk/wm` (`wm_menu_popup`, the event), the WM's popup menu
   and the Shift+F10 change; WM host tests; `wmtest` checks; board run of
   `wm.t`. Docs: `doc/wm.md` "Menus" (popup menus, Shift+F10): this is the
   client reference, kept current with the protocol.
2. Library: `ui_popup_menu`, `UI_MSG_CONTEXT`/`UI_CONTEXT`, host tests.
3. List box right press (if 9.2.7 is built), host tests.
4. `uidemo`, uitest mode, `ui.t`; board run of `ui.t`.
5. Docs: `.claude/modules/apps/ui.md` (context menus), the WM module file
   `.claude/modules/apps/gui.md` (popup menus, Code map), COVERAGE.md.

## Open (record in OPEN_QUESTIONS if still open after building)

- Shift+F10 freed from the WM: provisional (Claude's), as on Windows.
- The 4 px "opening release" rule: provisional.
- Popup menus too tall for the screen are cut, like the bar's.
