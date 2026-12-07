# Plan: task 9.2.8, drop-down

A drop-down (Windows' "drop-down list" combo box) for the widget library
(`sdk/ui/`): a box showing the chosen item; it opens a list in a card popup
to pick from. **Needs 9.2.7 built** (the list box and the row store
`ui_items.c`; `.claude/plans/ui-scroll-list.md` until developed, then its
commit and `.claude/modules/apps/ui.md`). Read DECISIONS "Scrollbar, list
box, drop-down, popup menu (9.2.6-9.2.9)" first. The WM side exists: client
popups (`wm_window_spec.popup`: no frame, above normal windows, never
focused) and `WM_EV_POPUP_OUTSIDE` (a press outside the program's popups;
the press isn't delivered); see `doc/wm.md`.

## Decisions taken (Andre, 2026-12-07)

1. **List only:** no typing (no editable combo).
2. **Closed and focused:** Up/Down pick the previous/next item without
   opening (`UI_CHANGED` each time); Alt+Down, F4 or Space open the list.
3. **Up to 8 rows** visible (a scrollbar past that), `ui_dropdown_set_rows`
   per widget; the list is at least as wide as the box; it opens below the
   box, or above when the screen's bottom is too close.
4. Single selection; `UI_CHANGED` for user picks only (program calls silent).

## API

```c
ui_widget *ui_dropdown_new(ui_widget *parent, int x, int y, int w, int h);
int ui_dropdown_set_rows(ui_widget *w, int rows);   // 1..32; default 8
int ui_dropdown_open(ui_widget *w, bool open);      // the program may open/close it
bool ui_dropdown_is_open(ui_widget *w);
// Items and selection: the ui_list_* functions also take a drop-down
// (add, insert, remove, clear, count, text, data, set_text, set_data,
// selected, select, select_none, current = selected, show = no-op).
// UI_CHANGED, arg NULL: the user picked another item.
```
- The drop-down keeps a `ui_items` store; each `ui_list_*` checks the
  widget kind and works on the list box's or the drop-down's store
  (`ui_list_select(dd, i, false)` on the selected item = none selected).
  `UI_LIST_MULTI` doesn't exist here. Changes while open update the open
  list.
- `ui_widget_set_text` on a drop-down: `EINVAL`, logged (its text is the
  selected item's; read it with `ui_list_text(w, ui_list_selected(w))`).

## Core addition: popups (private to the library, `ui_popup.c`)

Not public API (no new interface): a library-internal way for a widget to
own a floating window.
```c
// ui_internal.h
ui_window *ui_popup_open(ui_widget *owner, int x, int y, int w, int h);  // owner's coords
void ui_popup_close(ui_window *popup);
```
- Creates a ui window with `wm_window_spec.popup`, placed on screen from
  the owner window's last GEOMETRY plus the owner's position; the caller
  passes coordinates it already clamped to the screen (`wm_screen()`).
  The popup's root widget paints FACE like any window; the caller adds
  widgets to it.
- **Keys:** popups never get the keyboard, so while a popup is open its
  owner window's key messages go to the popup's focused widget first
  (unhandled ones then go to the owner widget, not up the owner's tree).
- **Closing:** `UI_MSG_POPUP_CLOSED` (arg NULL) goes to the owner widget
  when the popup closes for any reason other than `ui_popup_close`:
  `WM_EV_POPUP_OUTSIDE`, the owner window losing the keyboard (FOCUS
  false), moving (GEOMETRY), being minimized, LOST; and when the owner is
  hidden, disabled or destroyed (the popup goes with it). One popup per
  window at a time: opening a second closes the first (with the message).
- **Mouse across windows:** the WM grabs the pointer from press to release
  for the pressed window. While the owner holds the capture and its popup
  is open, the library hands motion and the release to the popup's widgets,
  translated through both windows' screen positions (press-drag-release).
- Host tests drive it with the fake backend (popup flag in the create,
  POPUP_OUTSIDE, focus loss).

## Drop-down (`ui_dropdown.c`)

- **Look:** a sunken bevel with FIELD inside; the selected item's text in
  FIELD_TEXT at 3 px padding; at the right, inside the bevel, an arrow
  button like the scrollbar's down arrow (`UI_SCROLL_SIZE` wide; share the
  drawing helper with `ui_scroll.c` through a private header), sunken while
  the list is open or the button is pressed. Focused and closed: the text
  on HIGHLIGHT in HIGHLIGHT_TEXT (Windows' look) plus the dotted focus
  rectangle. Disabled: FACE, TEXT_DISABLED, not focusable. None selected:
  empty text.
- **Fit:** w 0 = widest item (at least 10 cells) + 6 + `UI_SCROLL_SIZE`,
  recomputed on item changes while auto; h 0 = font height + 6.
- **The open list:** a popup holding a list box (single mode, a private
  "hover" flag: the row under the pointer becomes current and highlighted;
  no FIELD bevel, a 1 px EDGE outline instead) that shows the drop-down's
  store (shared, not copied). Rows = min(count, rows setting); width =
  max(box width, widest item + 4 + scrollbar if needed). Placed under the
  box; if its bottom passes the screen's, above the box; if neither fits,
  on the side with more room with fewer rows. x moved left to stay on
  screen. The current row starts at the selected item (shown); none: the
  first. Empty store: it doesn't open.
- **Mouse:** a left press on the box opens it (a press while open closes
  it, no change). Press-drag-release: releasing over a row picks it; a
  release on the box leaves it open for a second click; a click on a row
  picks it. Wheel over the closed box: nothing (it bubbles; Windows'
  wheel-changes-value is a common annoyance).
- **Keys closed (focused):** Up/Down previous/next item (none selected:
  Down picks the first), Home/End first/last, `UI_CHANGED` when it moved;
  Alt+Down, F4, Space open; Enter, Tab, Esc bubble.
- **Keys open:** Up/Down/PgUp/PgDn/Home/End move the highlight; Enter,
  Alt+Up, F4 pick the highlighted row and close; Esc closes without a
  change; Tab closes without a change and then bubbles (focus moves).
  Enter or Esc never reach the window's default/cancel button while open.
- Pick: if a different row, select it, invalidate, `UI_CHANGED`; close.
  `UI_MSG_POPUP_CLOSED`: closed, no change.

## Programs

- `uidemo`: a drop-down of 5 colors (a label shows the pick), one of 40
  items (scrollbar in the list), one near the window's bottom (opens
  upward when the window is low on screen), a disabled one.
- `uitest`: a mode that creates a drop-down, opens it with
  `ui_dropdown_open` (a popup appears in `wm list`), flushes, closes it
  (gone from `wm list`).

## Tests (host, `sdk/ui/test/`)

- Popup core: create carries the popup flag and the screen position from
  the owner's geometry; owner window keys reach the popup's focused widget;
  POPUP_OUTSIDE, owner focus loss, owner moved, owner hidden / disabled /
  destroyed each close it with `UI_MSG_POPUP_CLOSED` (destroy: no message
  to a dead owner, no leak); a second popup closes the first; press on the
  owner, drag into the popup, release there: the popup's widget gets the
  translated release.
- Drop-down closed: Up/Down/Home/End change and emit once, not past the
  ends; Alt+Down, F4, Space open; Enter reaches the default button;
  `ui_list_*` on a drop-down work, on a wrong kind `EINVAL`; set_text
  refused; fit width follows the widest item.
- Open: placement below; above near the screen bottom; fewer rows when
  neither fits; x clamped; rows = min(count, setting); scrollbar when more;
  width at least the box's; empty store doesn't open.
- Picking: click a row: CHANGED once, closed; same row: no CHANGED;
  press-drag-release picks; release on the box keeps it open; Esc and a
  press outside: no change; Enter picks; Tab closes and moves the focus;
  Enter while open doesn't click the default button.
- Store changes while open (remove the highlighted row, clear) don't
  crash and update the list; destroying the drop-down while open destroys
  the popup.

Board: `ui.t` runs the new uitest mode.

## Steps

1. `ui_popup.c` (internal API, key routing, closing, cross-window drag),
   the list's private hover flag; host tests.
2. `ui_list_*` dispatching on the kind; the drop-down; host tests.
3. `uidemo`, uitest mode, `ui.t`; board run of `ui.t` (and `wm.t` if the
   WM was touched: it shouldn't need to be).
4. Docs: `.claude/modules/apps/ui.md` (popups, the drop-down),
   COVERAGE.md.

## Open (record in OPEN_QUESTIONS if still open after building)

- `ui_list_*` taking a drop-down (instead of `ui_dropdown_add` etc.):
  provisional, fewer functions for the Lua binding; Andre may prefer
  separate names.
- The popup API stays private until a second user (tooltips?) needs it
  public.
- The wheel doesn't change a closed drop-down.
