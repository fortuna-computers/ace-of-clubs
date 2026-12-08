# The window manager: client interface

GUI programs (clients) get windows, draw in them and receive their input
through the **window manager** (WM), `/sys/wm`. The WM is the only program
that opens the graphics card in GUI mode: it owns the card's window ids,
image slots and font slots, draws window frames, routes the card's events to
the program that owns each window, and cleans up after a program that exits,
crashes, is killed or hangs.

Programs talk to it with a small library compiled into each of them,
`<wm_client.h>` (`sdk/wm/`), over POSIX message queues. This file describes
the library, the protocol under it, and the rules both follow.

## Running it

- `wm &` starts it (from sh). It refuses to start when another WM runs
  (`/wm` exists) or another program reads the card's events (`EBUSY`).
  `wm -v` logs every message, in readable form, on its stderr. `wm -s`
  is a session started by init (task 9.6): the Start menu then has no
  Quit GUI.
- `wm list` prints the WM's clients and windows (one line each; the `wm
  list` connection itself is marked):

  ```
  client 12: 2 windows, 1 images, 0 fonts, .in 0, merged 0, dropped 0
  window 3: client 12, 100,50 300x200, focused, menus "Editor"
  ```

  A window's line also says `popup`, `motion`, `minimized`, `maximized`,
  `fixed`, `modal` and `owner N` (a dialog's owner window) when they apply.

- `wm reload` makes the running WM reread its theme (below) and redraw
  everything. Both exit 1, with a message on stderr, when no WM runs.

- `wm clip` prints the clipboard (below, "Clipboard") to stdout, with no
  newline added; `wm clip set [WORDS...]` sets it to the words joined by
  spaces, or to stdin when there are none; `wm clip clear` empties it.
  Errors: `wm clip: <what>: <reason>`, exit 1 (`File too large` past
  64 KB, `Illegal byte sequence` for text that isn't UTF-8).

- The WM runs until it is killed, or until Ctrl+Alt+Backspace or the Start
  menu's Quit GUI. When it quits, it ends the programs it launched from the
  Start menu (as `kill` does); the card goes back to terminal mode (the
  last gpu fd closed) and every other client sees `ECONNRESET`.
- Escape keys, never passed to programs (neither the press nor its
  release): **Ctrl+Alt+Backspace** quits the WM; **Ctrl+Alt+W** disconnects
  the program that owns the focused window (its windows go, the WM logs
  "client <pid> closed by Ctrl+Alt+W"); **F10** opens the menus (with
  any modifiers but Shift: **Shift+F10** is the program's, its context
  menu key);
  **Alt+Tab** and **Alt+Shift+Tab** open the window switcher (below,
  "Window states").

## The theme

The WM's look comes from the `[wm]` settings (`config set wm.<key>
<value>`, then `wm reload`); `/sys/etc/system.conf` holds the defaults (the
card demo's look) with a comment on each. Colors are palette indices 0-15.

| Key | Default | What |
|---|---|---|
| `desktop` | 2 | desktop color |
| `desktop_pattern` | dots | `none`, `dots` (one pixel every 4, rows offset), `checker` |
| `desktop_pattern_color` | 4 | |
| `font` | 0 | built-in font 0-4 for the bar, menus and title bars |
| `bar`, `bar_text` | 15, 0 | the menu bar |
| `menu`, `menu_text`, `menu_disabled` | 15, 0, 5 | drop-downs |
| `highlight`, `highlight_text` | 3, 15 | the open title and the item under the pointer |
| `edge` | 0 | outlines of the bar, menus and frames |
| `bevel` | 5 | inner light line on the top and left edges, or `none` |
| `shadow` | 0 | menus' and windows' drop shadow (2 px right and below), or `none` |
| `title`, `title_text` | 15, 0 | unfocused title bar |
| `title_focused`, `title_focused_text` | 3, 15 | focused title bar |

The bar and title bars are the font's height plus 4, menu rows plus 2. A
`clock_format` (default `%H:%M`) is the bar's clock, a `strftime` format
(`%I:%M %p` for 12-hour). A bad value is logged on the WM's stderr and the
default used (`wm: theme:
wm.desktop = 99: not a color 0-15; default 2 used`). A font change keeps
every client part where it is: the frames grow or shrink around them.

## Building a GUI program

Add the library's sources: `$(ACE_WM_CLIENT)` in the make rule's
prerequisites (`build/app: app.c $(ACE_WM_CLIENT) $(ACE_DEPS)`), or
`SOURCES app.c ${ACE_WM_CLIENT}` with CMake. It includes the card's client
library (`<fortuna_client.h>`), which builds the drawing commands; don't add
`$(ACE_FORTUNA_CLIENT)` as well.

## The library (`<wm_client.h>`)

Calls return -1 and set `errno` on failure. One connection per process; the
library is not thread-safe.

| Call | |
|---|---|
| `wm_connect()` | Connect. `ENOENT`: no WM; `EPROTO`: another protocol version; `EISCONN`: already connected; `ETIMEDOUT`: no answer in 1 s; `ECONNREFUSED`: the WM has no room (15 clients); `EEXIST`: queues left by a stale process with this pid. |
| `wm_disconnect()` | Close; the WM destroys the program's windows and frees its slots. Exiting does the same. |
| `wm_fd()` | The queue events arrive on, for `poll()`: `POLLIN` an event (or a reply) waits; `POLLHUP` the WM is gone. |
| `wm_screen()` | Screen width, height and the maximum windows (root included): the card's, less the 4 the WM keeps for its bar, menus and dialog. |
| `wm_window_create(&spec)` | A window: its id, or `EINVAL` (a bad spec; for a dialog: an owner without `modal`, an unknown or popup owner, `modal` with `popup`), `EPERM` (another program's owner), `ENOSPC` (the card's table is full). |
| `wm_window_destroy(win)`, `wm_window_configure(win, x, y, w, h)`, `wm_window_title(win, s)`, `wm_window_motion(win, on)` | Asynchronous: a failure comes back as an `WM_EV_ERROR` event. |
| `wm_window_state(win, state)` | Minimize (`WM_STATE_MINIMIZED`), maximize (`WM_STATE_MAXIMIZED`) or restore (`WM_STATE_NORMAL`) the program's own normal window. Asynchronous: `WM_EV_STATE` follows the change; `EINVAL` (a popup, an owned dialog, an unknown state, maximized for a fixed window) and `EPERM` come as `WM_EV_ERROR`. |
| `wm_draw(win, bytes, n)` | Whole `fc_*` commands for the window's client part, up to 256 KB (`EMSGSIZE` above). |
| `wm_image_alloc()`, `wm_font_alloc()` | A slot of the program's own (images 0–1023, fonts 8–15), or `ENOSPC`. |
| `wm_image_free(slot)`, `wm_font_free(slot)` | Asynchronous; the card's copy is deleted. |
| `wm_upload(slot, file, n)` | An FVB image (magic "FB") or FVF font (magic "FF") into an owned slot, replacing what it held. Waits: 0, or `EPERM` (not yours), `EINVAL` (a free slot, or neither magic), `ENOMEM` (the card has no room), `EIO` (the card didn't answer). |
| `wm_sync()` | Waits until everything sent so far reached the card. |
| `wm_list(...)` | The WM's clients and windows (what `wm list` prints). |
| `wm_menu_set(win, items, n)` | The window's menus (below): the whole set, replacing what it had; `n` 0 removes them. Asynchronous (`EINVAL`, `EPERM` come as `WM_EV_ERROR`); `EMSGSIZE` when the set doesn't fit one 8 KB message (about 200 items of 30-byte labels). |
| `wm_menu_popup(win, x, y, items, n)` | A popup (context) menu at (x, y) in the window's client coordinates (below, "Popup menus"). Asynchronous: `WM_EV_MENU_POPUP_DONE` follows when it closes; refusals (`EINVAL`, `EPERM`) come as `WM_EV_ERROR`; `EMSGSIZE` as for `wm_menu_set`. |
| `wm_theme_reload()` | The WM rereads its theme and redraws (what `wm reload` sends). Asynchronous. |
| `wm_clip_set(type, data, n)` | Replace the clipboard with `n` bytes of `type` (`WM_CLIP_TEXT`, UTF-8: the only one now); `n` 0 empties it. Waits: 0, or `EFBIG` (over 64 KB), `EINVAL` (another type), `EILSEQ` (not UTF-8). |
| `wm_clip_get(&type, &n)` | The clipboard: a malloc'd copy with a NUL after its `n` bytes (the caller frees); empty: `""`, `n` 0, type 0. NULL and `errno` on error. |
| `wm_event_next(&ev, timeout_ms)` | The next event: 1, 0 on timeout (-1 waits forever), or -1 (`ECONNRESET`: the WM is gone or dropped the program). |

`wm_window_spec`: `x`, `y` (the client part's corner on screen; both
`WM_PLACE_AUTO` to let the WM place it), `w`, `h` (the client part's size;
both 0 for a default size, one of them alone is `EINVAL`), `background` (the
color the card fills exposed areas with; `FC_BACKGROUND_NONE` for none),
`motion` (mouse-motion events), `popup`, `fixed` (no resizing, no
maximize: dialogs), `title` (up to 63 bytes of UTF-8), `modal` and `owner`
(a modal dialog and the program's window it blocks, 0 for none: "Modal
windows" below). Fields left out of a designated initializer are 0: a
normal window.

### Events (`wm_event`)

| `type` | Field | When |
|---|---|---|
| `WM_EV_CARD` | `card` (an `FcEvent`) | Keyboard (the focused window), mouse button and motion, Expose: only for the window's client part, in client coordinates. |
| `WM_EV_GEOMETRY` | `geometry` | The client part on screen: after create, and after every move or resize. |
| `WM_EV_FOCUS` | `focus_in` | The window got or lost the keyboard. |
| `WM_EV_CLOSE_REQUESTED` | | The close box was clicked. The program decides (destroy the window, or ask). |
| `WM_EV_LOST` | | The card lost every image and font (kshell): upload them again into the same slots, which stay the program's. Exposes follow, so windows redraw. |
| `WM_EV_POPUP_OUTSIDE` | `window`: the popup | A mouse press landed outside the program's popups. The press itself is not delivered. |
| `WM_EV_ERROR` | `error.err`, `error.msg_type`, `error.id` | A request without a reply failed (`EPERM`: another program's window or slot; `EINVAL`: unknown). |
| `WM_EV_MENU` | `menu.window`, `menu.id` | The user picked a menu item, by the mouse, the keyboard or its shortcut. |
| `WM_EV_MENU_POPUP_DONE` | `popup_done.window`, `popup_done.picked`, `popup_done.id` | A popup menu closed: an item picked (`picked` true, its `id`), or dismissed (Esc, a press outside it, its window minimized, the bar opening, Alt+Tab, a newer popup menu, kshell). None when its window was destroyed. |
| `WM_EV_STATE` | `state.window`, `state.state` | The window was minimized, maximized or restored (by the user or `wm_window_state`), after the `WM_EV_GEOMETRY` the change caused. A new window starts normal and gets none. |

### Menus

The WM draws a menu bar along the top of the screen. It shows the
**focused window's menus**, which the program sends as data with
`wm_menu_set`; the WM draws the titles, drop-downs and submenus, handles the
mouse and the keys, and sends `WM_EV_MENU` with the item's `id` when one is
picked. A window without menus (or no focus) shows none. The program's
titles sit between the WM's own: the Start menu's card at the left, the
Wi-Fi icon and the clock at the right (below, "The bar's own titles");
titles that don't fit between them are left out.

```c
static const wm_menu_item items[] = {
    { 0, 0, 0, 0, 0, "File" },                            // a title
    { 1, 0, ID_NEW, WM_MOD_CTRL, 'n', "New" },            // Ctrl+N
    { 1, 0, 0, 0, 0, "Open Recent" },                     // a submenu's parent
    { 2, 0, ID_RECENT1, 0, 0, "notes.txt" },
    { 1, WM_MENU_SEPARATOR, 0, 0, 0, "" },
    { 1, WM_MENU_DISABLED, ID_SAVE_AS, 0, 0, "Save As…" },
    { 1, WM_MENU_CHECKED, ID_AUTO, 0, WM_KEY_HID(0x3E), "Auto-save" },   // F5
    { 0, 0, 0, 0, 0, "Help" },
    { 1, 0, ID_ABOUT, 0, 0, "About" },
};
wm_menu_set(win, items, sizeof items / sizeof items[0]);
```

`wm_menu_item` (in `wm_proto.h`): `depth` (0 a title in the bar, 1 an item
in its drop-down, 2 an item in a submenu; an item followed by items one
level deeper is a submenu's parent: it shows ►, has no shortcut and isn't
picked itself), `flags` (`WM_MENU_SEPARATOR`: a line, label empty, id
ignored; `WM_MENU_DISABLED`: grey, can't be picked; `WM_MENU_CHECKED`: ✓),
`id` (any value: it comes back in `WM_EV_MENU`), `mods` and `key` (the
shortcut: `WM_MOD_SHIFT`, `WM_MOD_CTRL`, `WM_MOD_ALT`, `WM_MOD_SUPER`; `key`
0 for none, a Unicode character, a letter matching either case, or
`WM_KEY_HID(code)` for keys without one, F1-F12, arrows, Delete...),
`label` (UTF-8, up to 40 bytes; titles up to 20).

Rules (the WM refuses a set that breaks one with `EINVAL`, keeps the menus
it had, and logs the rule: `wm: MENU_SET window 5 item 7: depth jumps 0 ->
2`): the first item is a title; depths go up one level at a time, at most
to 2; every title and submenu lists something besides separators; titles
aren't separators or empty; no shortcut on a title or a parent; at most 12
titles and 255 items; no two items with the same shortcut; no shortcut on
the WM's keys (F10 without Shift, Ctrl+Alt+Backspace, Ctrl+Alt+W, Alt+Tab,
Alt+Shift+Tab). Only normal windows have menus (a popup's: `EINVAL`).

To change an item (a check mark, enabling it), send the whole set again;
a set sent for a window whose menu is open closes it first.

- **Mouse:** a press on a title opens its drop-down; releasing over an
  item picks it (press, drag, release), and a click on a title leaves the
  menu open for a second click. Moving over another title switches menus;
  resting over a parent opens its submenu. A release over nothing, a
  disabled item or a separator leaves the menu open; a press outside the
  bar and menus closes them and isn't delivered.
- **Keyboard:** F10 opens the focused window's first title, or the Start
  menu when it has none. Left/Right change title, across the Start menu,
  the program's titles, Wi-Fi and the clock, wrapping (or close/open a
  submenu), Up/Down move (skipping separators and disabled
  items), Enter picks, Esc and F10 close. While a menu is open, every key
  is the menu's.
- **Shortcuts:** a key press with exactly an item's modifiers and key, while
  the item's window has the focus and no menu is open, sends that item's
  `WM_EV_MENU`; the program never sees the key (press or release). A
  disabled item's shortcut is swallowed: no event, no key.
- The focus moving, the window's destruction or its program's exit close an
  open menu.

### Popup menus

`wm_menu_popup(win, x, y, items, n)` opens a popup (context) menu: the
WM's own drop-down, with the bar's look, mouse and keys, its top-left at
(x, y) in the window's client coordinates. Programs open one on a right
press, Shift+F10 or the Menu key (the widget library does: `ui_popup_menu`).

- **Items:** `wm_menu_item` without titles: depth 0 an item, 1 an item in
  a submenu (the parent is the depth 0 item before it). Flags as in the
  bar; shortcuts are drawn but not bound (bind them with `wm_menu_set`).
- **Rules** (`EINVAL`, logged as `wm: MENU_POPUP window 5 item 2: depth 2
  over 1`; nothing opens): at least one item, and one that can be picked
  (not a separator, disabled or a parent); depths 0 and 1, up one level at a
  time; the label, separator and shortcut rules of `wm_menu_set` (item
  numbers counted from 0 in the popup's own list); not on a minimized or
  unknown window (`EINVAL`) or another program's (`EPERM`). Popups may have
  one.
- **Placement:** past the screen's right edge it opens to the left of the
  point, past the bottom above it, never over the bar; one too tall is cut.
- **One at a time:** a new one closes the open one (its DONE, not picked,
  first); it closes the bar's open menu, and opening the bar (F10, a click)
  closes it.
- **Mouse:** as the bar's drop-downs: moving highlights, resting on a parent
  opens its submenu, a release or a click over an item picks it, so
  press-drag-release from the press that opened it works. The release of
  that press within 4 pixels of the point, before the pointer moved
  farther, picks nothing. A press outside closes it and isn't delivered.
- **Keys:** every key is the menu's while it is open: Up/Down, Right into a
  submenu, Left out of one, Enter picks, Esc closes (in a submenu: back to
  the top level). F10 closes it and opens the bar.
- **Closing:** `WM_EV_MENU_POPUP_DONE` after a pick (`picked`, `id`; no
  `WM_EV_MENU`) or a dismissal; none when the window was destroyed or the
  program left.

### The bar's own titles

- **The Start menu**, behind the Ace of Clubs card at the bar's left:
  About Ace of Clubs; the programs listed in `start.menu`; kshell; Quit GUI
  (not with `wm -s`); Restart...; Turn off.... **About** shows the ABI
  version, the uptime, the IP address and the number of processes.
  **Quit GUI** quits as Ctrl+Alt+Backspace does, first asking "Quit the
  GUI? 2 programs will be closed." when programs it launched still run.
  **Restart** and **Turn off** ask first, then shut the system down cleanly
  (`ace_reboot`, `ace_halt` in `<ace/proc.h>`); Turn off leaves the screen
  saying "You can turn off the power now.".
- **`start.menu`**: `/sys/etc/start.menu` (built in), then
  `/sd/etc/start.menu` (yours), both read each time the Start menu opens.
  The format is `system.conf`'s:

  ```
  # a comment (also ;), only at the start of a line
  Label = /sys/program arg1 arg2
  -
  [Games]
  Tetris = /sd/bin/tetris
  ```

  `Label = command line` is an entry (labels up to 40 bytes); `[Name]` is a
  submenu holding the entries up to the next `[...]`; `-` is a separator.
  Entries before any `[...]` are at the top level. The /sd file's top-level
  entries follow /sys's, and a section named as one in /sys adds to it. A
  bad line is skipped and logged (`wm: /sd/etc/start.menu:4: no '='
  (Label = command); line skipped`); past 255 items the rest is left out.
  The command line is split on spaces (no quotes), and its first word must
  be an absolute path. The WM starts it with `posix_spawn` in its own
  environment and directory, in a process group of its own; its stdin is
  empty (end of file) and its stdout and stderr are the WM's stderr. The WM
  logs `wm: started pid 12: /sys/tests/wmdemo` and `wm: pid 12 exited
  (0)`; a program that can't start shows a dialog ("Couldn't start
  /sys/foo: No such file or directory").
- **Wi-Fi** (left of the clock): a fan, with a red line across it when not
  connected (polled every 2 s). Its drop-down shows the network's name, the
  state, the IP address and signal, or why it isn't connected. Info only.
- **The clock** (`clock_format`, right-aligned): `--:--` while the clock
  isn't set (before 2026). Its drop-down shows the date and the time with
  seconds. Info only.
- **Dialogs** (confirmations, About) are the WM's own windows, centered:
  Enter confirms, Esc and the close box cancel, a click on a button picks
  it. One at a time.

### Window states

A normal window is **normal**, **minimized** or **maximized**. The user
changes it with the title bar's boxes, the Windows menu and Alt+Tab; the
program with `wm_window_state`. Each change sends `WM_EV_STATE`.

- **Maximize** (the middle box; it becomes "restore" while maximized): the
  window fills the screen below the bar. `WM_EV_GEOMETRY` says the new
  client part, then `WM_EV_STATE`. It can't be moved or resized by the
  mouse while maximized; a `wm_window_configure` restores it first, then
  applies. Restore gives back the rectangle it had. A theme change that
  moves the bar's bottom fits maximized windows to the new space.
- **Minimize** (the left box): the window leaves the screen (the WM moves it
  off screen: the card has no hide command), gets no mouse events and loses
  the focus; the program's open popups get `WM_EV_POPUP_OUTSIDE`. No
  `WM_EV_GEOMETRY` is sent: the program keeps its last geometry. Drawing to
  it is accepted and dropped (counted in `wm list`'s `dropped`). Restoring
  it puts it back where it was, raised and focused; its Exposes make the
  program redraw. A window minimized while maximized comes back maximized
  when the user restores it; `wm_window_state(win, WM_STATE_NORMAL)`
  restores it to its normal rectangle.
- **The Windows menu**, behind the two-windows icon in the bar's right
  (left of Wi-Fi): every normal window by title, top of the stack first, the
  focused one checked, minimized ones in brackets (`[Editor]`); "No windows"
  when there are none. Picking one restores it if needed, raises and
  focuses it.
- **Alt+Tab**: while Alt is held, a box in the middle of the screen lists
  the windows, most recently used first (minimized in brackets), the chosen
  one highlighted. Tab and Down move down, Shift+Tab and Up up (both wrap);
  releasing Alt restores, raises and focuses the chosen window; Esc
  cancels. A quick Alt+Tab switches to the previous window; Alt+Shift+Tab
  starts at the last one. While the box is open, other keys are swallowed.
  With fewer than two windows nothing opens. An open menu closes first.
- Not yet: a double-click on the title bar to maximize (the card reports
  nothing for a click on a move zone), keyboard shortcuts for minimize,
  maximize or close.

### Modal windows

A window created with `modal` and an `owner` (one of the program's own
normal windows, maybe a dialog itself) is a **dialog** that blocks its
owner until it is destroyed (task 9.2.12a). Only the owner is blocked: the
program's other windows keep working. A window is *blocked* while it owns a
dialog; the windows it owns, directly or through its dialogs, are its
*chain*, and the last dialog of the chain (the newest, when one window owns
several) is its *top*.

- **Placement.** With `WM_PLACE_AUTO` and a size, the dialog's frame is
  centered over its owner's frame (`modal` with no owner: over the screen
  below the bar), then moved inside the screen below the bar. When the
  owner moves later, the dialog stays where it is.
- **Frame.** An owned dialog has the move and close boxes only (no
  minimize, maximize or resize), whatever `fixed` says.
- **Owner minimized** when the dialog is created: the WM restores it first.
  The program's popups get `WM_EV_POPUP_OUTSIDE`, an open popup menu on the
  owner closes (`WM_EV_MENU_POPUP_DONE`, not picked), and a pointer grab on
  the owner ends.
- **Focus.** The dialog gets the focus. Whenever the focus lands on a
  blocked window (a click, its title bar dragged, the WM's own pick), it
  goes on to the window's top, raised. The owner is never told it has the
  focus.
- **Mouse and keys.** The owner's client part gets no mouse or key events.
  Its close box does nothing but bring the top up; its minimize and
  maximize boxes work.
- **States.** Minimizing the owner minimizes its chain; restoring it
  restores the chain and focuses its top. Maximizing or restoring the owner
  between normal and maximized leaves its dialogs where they are. A
  dialog's own state follows its owner's: `wm_window_state` on it is
  refused (`EINVAL`).
- **Alt+Tab and the Windows menu** leave owned dialogs out; picking a
  blocked window brings up its top.
- **Menus.** `wm_menu_set` on a blocked owner still works (the bar shows
  the focused dialog's menus meanwhile); `wm_menu_popup` on it is refused
  (`EINVAL`).
- **Destroy.** Destroying a window destroys its chain first, without
  events. A program that disconnects loses all its windows, as always.
- `modal` with no owner: placed like a dialog (over the screen) and
  otherwise a normal window: it blocks nothing.
- Not yet (provisional): owned windows that aren't modal (tool palettes;
  refused now), application-modal dialogs (blocking all of a program's
  windows), a cue (flash, beep) when the user clicks a blocked owner.

### Clipboard

The WM keeps one clipboard (task 9.2.13): up to 64 KB (`WM_CLIP_MAX`) of
one type, for now only UTF-8 text (type 0, `WM_CLIP_TEXT`; other values
are reserved). It is replaced whole by each `wm_clip_set` and outlives the
program that set it; a WM restart empties it. There is no change
notification. The widget library's text field and area use it for
cut, copy and paste (`ui_clip_*`, `ui_widget_edit` in `sdk/ui/ui.h`).

## How it behaves

- **Drawing.** A `wm_draw` is a *batch*: the WM puts it together and
  writes it to the card in one piece, after setting the target to the
  window's client part. Batches from different programs never mix, and the
  card never gets part of one: a batch left unfinished (the program died
  mid-batch) is discarded whole. Drawing is clipped to the client part and
  to what other windows leave visible. `wm_draw` blocks while the WM is
  behind: the SPI link (~150 KB/s) is the limit.
- **Trust.** The WM doesn't parse drawing bytes. A program that puts window
  or mode commands in a batch reaches the card with them; don't.
- **Frames.** The WM draws every normal window's frame from the theme: an
  edge line, a title bar (the font's height plus 4) with the title and the
  minimize, maximize and close boxes, and a drop shadow inside the window's
  rectangle. Dragging the title bar moves the window; the edges and corners
  resize it (the card shows a rubber band, the WM accepts the size). The
  focused window's title bar is blue by default. A fixed window
  (`spec.fixed`) has no maximize box and can't be resized.
- **The bar's strip** is the bar's: no window, normal or popup, goes above
  its bottom edge. Creating, configuring, dragging or resizing a window
  there puts its top (the frame's, for a normal window) at the bar's
  bottom, and GEOMETRY says where the client part ended up.
- **Focus.** A new normal window gets the focus; a click focuses and raises
  a window. Keys go to the focused window's program. When the focused
  window is minimized or destroyed, the focus goes to the most recently
  used visible window, or the desktop.
- **Pointer grab.** From a press in a window's client part until every
  button is up, all mouse events go to that window, in its coordinates
  (which may be negative or past its size), so drags work outside it.
- **Popups** (menus, dropdowns, tooltips): no frame, above normal windows,
  never focused; keys keep going to the focused normal window. Their
  geometry is in screen coordinates (use `WM_EV_GEOMETRY` to place them by
  a window). A press outside them sends `WM_EV_POPUP_OUTSIDE` (one per open
  popup) and is not delivered, so clicking away from a menu only closes it.
  Closing popups is the program's job.
- **Mouse motion** is merged when a program falls behind: while its queue
  holds 48 of 64 messages, motion is held and replaced by newer motion
  (relative movement summed), and sent once there's room, always before any
  other event. Clicks never overtake the move that led to them.
- **Hung programs.** The WM never waits for a program. One that doesn't
  read its events for 2 s while its queue is full is disconnected: its
  windows and slots go, and its next call fails with `ECONNRESET`.
- **kshell.** Entering kshell empties the card. When it leaves, the WM
  recreates every window (same ids, geometry, stacking, focus, states) and sends
  `WM_EV_LOST` to every program; the card's Exposes make them redraw.
- Window ids are not reused right away, so a late event never reaches the
  wrong window.

## The protocol

The library speaks it; a program in another language (Lua's `string.pack`)
can too. Every message is a type byte, then fixed little-endian fields; text
and data run to the message's end (except where a table says NUL-ended:
a field follows the text). The layouts are in `sdk/wm/wm_proto.h`
(`wm_pack`, `wm_unpack`).

**Connection.** The WM holds the queue `/wm`. A client creates
`/wm.<pid>.out` (client to WM: 16 messages of 8 KB) and `/wm.<pid>.in` (WM
to client: 64 messages of 64 bytes), both with `O_CREAT | O_EXCL`, and sends
HELLO on `/wm`. The WM opens both queues, unlinks their names at once (the
client unlinks them too after WELCOME; whoever is first wins), and answers
WELCOME with its own version; on a version mismatch it then closes them.
With the names gone, either side sees `POLLHUP` on its queue when the other
closes (exit, crash, kill, disconnection): a queue fd reports `POLLHUP` when
its holder is the only one left and the queue has no name.

On `/wm`:

| Type | Message | Fields |
|---|---|---|
| 0x01 | HELLO | version (u8), pid (u32) |

The protocol is version 7 (the clipboard, task 9.2.13); a client of
another version gets `EPROTO`.

Client to WM, on `.out` (`req`: u16, chosen by the client and echoed in the
REPLY):

| Type | Message | Fields | Answer |
|---|---|---|---|
| 0x10 | WINDOW_CREATE | req, x, y (i16), w, h (u16), background (u8), flags (u8: bit 0 motion, bit 1 popup, bit 2 fixed, bit 3 modal), title (NUL-ended), owner (u16; 0 none) | REPLY: window id |
| 0x11 | WINDOW_DESTROY | window (u16) | |
| 0x12 | WINDOW_CONFIGURE | window, x, y, w, h (client part) | GEOMETRY if it changed |
| 0x13 | WINDOW_TITLE | window, title | |
| 0x14 | WINDOW_MOTION | window, on (u8) | |
| 0x15 | MENU_SET | window, count (u16), then `count` items: depth (u8), flags (u8), id (u16), modifiers (u8), key (u32), label (UTF-8, NUL-ended) | |
| 0x16 | WINDOW_STATE | window, state (u8: 0 normal, 1 minimized, 2 maximized) | STATE when it changed |
| 0x17 | MENU_POPUP | window, x, y (i16: client coordinates), count (u16), then `count` items as MENU_SET's | MENU_POPUP_DONE when it closes |
| 0x18 | DRAW | flags (u8: bit 0 more follows, bit 1 continuation), window, [not on continuations: total length (u32)], fc bytes | |
| 0x20 | IMAGE_ALLOC | req | REPLY: slot |
| 0x21 | IMAGE_FREE | slot (u16) | |
| 0x22 | FONT_ALLOC | req | REPLY: slot |
| 0x23 | FONT_FREE | slot | |
| 0x24 | UPLOAD | req, flags (as DRAW), slot, [first: total length (u32)], file bytes | REPLY: status |
| 0x30 | SYNC | req | REPLY once a card echo sent after everything before it came back |
| 0x31 | LIST | req | LIST_CLIENT and LIST_WINDOW messages, then REPLY (value: how many) |
| 0x32 | THEME_RELOAD | | |
| 0x34 | CLIP_SET | req, flags (as DRAW), type (u16, < 256), [first: total length (u32)], bytes | REPLY: status (0, `EFBIG`, `EINVAL`, `EILSEQ`) |
| 0x35 | CLIP_GET | req | CLIP_DATA messages, then REPLY (status 0, value: the type) |

WM to client, on `.in`:

| Type | Message | Fields |
|---|---|---|
| 0x80 | WELCOME | version (u8), screen width, height (u16), max windows (u8) |
| 0x81 | REPLY | req, status (i16: 0 or an errno), value (u16) |
| 0x82 | ERROR | errno (i16), the failed message's type (u8), its window or slot (u16) |
| 0x90 | CARD_EVENT | the card's event bytes, in the card's format (`fc_parser_feed`) |
| 0x91 | GEOMETRY | window, x, y, w, h: the client part on screen |
| 0x92 | FOCUS | window, in (u8) |
| 0x93 | CLOSE_REQUESTED | window |
| 0x94 | LOST | |
| 0x95 | POPUP_OUTSIDE | popup window |
| 0x96 | LIST_CLIENT | pid (u32), windows (u8), image slots (u16), font slots (u8), `.in` fill (u8), merged motions (u32), dropped messages (u32) |
| 0x97 | LIST_WINDOW | window, owner pid (u32), x, y, w, h, flags (u8: bit 0 popup, bit 1 focused, bit 2 motion, bit 3 menus, bit 4 minimized, bit 5 maximized, bit 6 fixed, bit 7 modal), title (up to 40 bytes, NUL-ended), owner window (u16; 0 none) |
| 0x98 | MENU | window, id (u16): the item picked |
| 0x99 | STATE | window, state (u8): after the change, after any GEOMETRY it caused |
| 0x9C | MENU_POPUP_DONE | window, picked (u8: 0/1), id (u16: the item, when picked) |
| 0x9D | CLIP_DATA | req (CLIP_GET's), up to 61 bytes of the clipboard, to the message's end |

A DRAW or UPLOAD bigger than one message is split: the first message
carries the total length and has "more follows" set; continuations have the
continuation bit, and the last one has "more follows" clear. Any other
message in between, or a new first message, discards the unfinished batch.
UPLOAD's kind (image or font) comes from the file's magic.

CLIP_SET is split the same way; a total of 0 (one message, no data)
empties the clipboard. The total is checked against 64 KB on the first
message (`EFBIG` at once, the rest of the batch dropped), the type and the
UTF-8 once the batch is whole; the clipboard changes only when all of it
passed. CLIP_GET's answer is a stream of CLIP_DATA messages the WM sends
as `.in` has room (it never waits on a client; events may come between
them), then the REPLY; an empty clipboard gets only the REPLY. One CLIP_GET
at a time per client (another one meanwhile: `EBUSY`); a CLIP_SET meanwhile
doesn't change what the stream sends.

## Limits (provisional)

Batches and uploads up to 256 KB; `.out` 16 × 8 KB (128 KB of PSRAM per
client), `.in` 64 × 64 B; hung after 2 s with a full queue; motion merged
from 48 of 64 messages; 15 clients (32 queues in the system); windows: the
card's table (32, root included) less 4 for the bar, two menus and a
dialog. Menus: one
level of submenus, 12 titles, 255 items, labels of 40 bytes (titles 20),
one 8 KB message per set; a drop-down taller than the screen is cut; titles
that don't fit the bar are left out.
