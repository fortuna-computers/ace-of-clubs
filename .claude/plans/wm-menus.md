# Plan: task 9.1.1, menu bar, program menus and the theme

A DEVELOP session follows this plan alone; ask Andre before departing from
it. Read first: `doc/wm.md` (the client interface as built in 9.0.3),
`programs/wm/wm.h`, `sdk/wm/wm_proto.h`, `.claude/modules/apps/gui.md`, and
DECISIONS "Window-manager IPC (9.0.3)" and "WM menu bar (9.1.1)".

## Goal

The WM (`programs/wm`) gets a Mac-style **menu bar** along the top of the
screen. It shows the **focused window's menus**, which programs send as data.
The WM draws the bar, the drop-downs and submenus, handles the mouse, the
keyboard (F10) and the items' **shortcuts**, and sends the program
`WM_EV_MENU(window, id)` when an item is picked. The frames are restyled to
the **card demo look**, and every color, the font and the shadows come from
a **theme** in `[wm]` config keys, reloaded live.

Not in 9.1.1 (later subtasks, same bar):
- 9.1.2: the Ace of Clubs icon and Start menu at the bar's left, the clock
  and the Wi-Fi icon at its right. 9.1.1 leaves room for them: the bar's
  left starts with a 24-px gap where the icon will go, and nothing on the
  right.
- 9.1.3: minimize, maximize, Alt+Tab, the window list.

## Decisions (Andre, 2026-12-07)

1. **The WM draws the bar and the menus** (not a separate panel program,
   not drop-downs drawn by apps). A new module `wm_menubar.c`.
2. **Menus are per window.** The bar shows the focused normal window's menus.
   A window without menus (or no focus) shows an empty program area.
3. **Item features:** separators, disabled items, check marks, submenus.
4. **Shortcuts are handled by the WM:** an item declares one. The WM shows it
   at the item's right and, when the focused window has that item, turns the
   key press into `WM_EV_MENU`. The program never sees that key (press or
   release). A **disabled** item's shortcut is **swallowed**: no event, no key.
5. **Updates resend the whole set** (`MENU_SET` replaces everything; count 0
   removes the menus). There is no per-item update message.
6. **Wire format: a flat list with depth** (below).
7. **The bar's strip is reserved:** no window (normal or popup) goes under
   it. Auto placement, dragging, resizing and `CONFIGURE` keep the outer
   rectangle's top at or below the bar's bottom. The bar is always above
   every window.
8. **Keyboard:** F10 opens the menus. It is a WM-only key like Ctrl+Alt+W:
   the program never sees it, and a shortcut can't use it.
9. **Look:** the card demo's GUI (white bevelled bar and windows, sky and
   black edges, dotted dark green desktop, blue focused title; mockup 1 at
   https://claude.ai/artifact/6dqRH8wxnsCYRE2EVmGZip). The frames are
   restyled to match.
10. **Theme:** colors, desktop pattern, font and shadows are `[wm]` config
    keys (task 7.1's settings). Their defaults, in `/sys/etc/system.conf`,
    are the card demo look. A future settings app changes them.
11. **The theme applies live:** a new message `THEME_RELOAD` (and the
    command `wm reload`) makes the WM reread the keys and redraw the bar,
    the menus, every frame and the desktop.

## Protocol (version 2)

`WM_PROTO_VERSION` becomes 2 (new messages; a v1 client gets `EPROTO` as
today). Little-endian, as every other message.

Client to WM, on `.out`:

| Type | Message | Fields |
|---|---|---|
| 0x15 | MENU_SET | window (u16), count (u16), then `count` items |
| 0x32 | THEME_RELOAD | (none) |

One item: depth (u8), flags (u8), id (u16), modifiers (u8), key (u32),
label (UTF-8, NUL-ended).
- **depth**: 0 is a title in the bar ("File"), 1 an item in its drop-down,
  2 an item in a submenu. An item followed by items one level deeper is a
  submenu's parent (shows ►, has no shortcut, isn't picked itself).
- **flags**: bit 0 separator (label empty, id ignored), bit 1 disabled,
  bit 2 checked (✓, font cell U+2713).
- **id**: returned in `WM_EV_MENU`. Any value; titles' and parents' ids are
  ignored.
- **modifiers**: the card's `FcEvent.modifiers` bits (0 Shift, 1 Ctrl,
  2 Alt, 3 Super). **key**: 0 no shortcut; a Unicode character (a letter
  matches either case); or `WM_KEY_HID(code) = 0x80000000 | code` for keys
  without a character (F1–F12, arrows, Delete, Home…).

WM to client, on `.in`:

| Type | Message | Fields |
|---|---|---|
| 0x98 | MENU | window (u16), id (u16) |

`LIST_WINDOW`'s flags get bit 3, "has menus", so `wm list` and the tests see
that a `MENU_SET` took effect. `wm list` prints `menus` on the window's line.

**Validation** (failures come back as `WM_EV_ERROR` for `MENU_SET`, the
menus left as they were):
- `EPERM`: another client's window. `EINVAL`: an unknown window or a popup;
  the bytes don't hold `count` whole items; the first item isn't depth 0; a
  depth over 2 or one that rises by more than 1; an empty title, drop-down
  or submenu; a separator at depth 0 or as a parent; a shortcut on a title
  or a parent; a label over 40 bytes or a title over 20; more than 12 titles
  or 255 items; two items with the same shortcut; a reserved key as a
  shortcut (F10, Ctrl+Alt+Backspace, Ctrl+Alt+W, and Alt+Tab, Alt+Shift+Tab
  kept for 9.1.3). Each failure logs a line naming the window, the item's
  index and the rule (`wm: MENU_SET window 5 item 7: depth jumps 0 -> 2`).
- `MENU_SET` must fit one `.out` message (8 KB); the library returns
  `EMSGSIZE` above that (about 200 items of 30-byte labels).

## Library (`sdk/wm/wm_client.h`)

```c
typedef struct {
    uint8_t depth;          // 0 title, 1 item, 2 submenu item
    uint8_t flags;          // WM_MENU_SEPARATOR | WM_MENU_DISABLED | WM_MENU_CHECKED
    uint16_t id;
    uint8_t mods;           // WM_MOD_SHIFT | WM_MOD_CTRL | WM_MOD_ALT | WM_MOD_SUPER
    uint32_t key;           // 0, a character, or WM_KEY_HID(code)
    const char *label;
} wm_menu_item;

int wm_menu_set(uint16_t win, const wm_menu_item *items, size_t n);   // async; n 0 removes
int wm_theme_reload(void);                                            // async
```

`WM_EV_MENU`: `ev.menu.window`, `ev.menu.id`. The constants go in
`wm_proto.h` (shared with the WM). `wm_pack`/`wm_unpack` learn MENU_SET
(the items stay packed bytes in the message; the WM's `wm_menu.c` parses
them), THEME_RELOAD and MENU.

## Theme (`[wm]` keys)

Colors are palette indices 0–15; `none` turns off a bevel or a shadow.
Defaults (the card demo look) go in `programs/etc/system.conf`, each with a
one-line comment:

| Key | Default | What |
|---|---|---|
| `desktop` | 2 | desktop color |
| `desktop_pattern` | dots | `none`, `dots` (one pixel every 4, rows offset), `checker` |
| `desktop_pattern_color` | 4 | |
| `font` | 0 | built-in font slot 0–4 for the bar, menus and titles |
| `bar`, `bar_text` | 15, 0 | the bar |
| `menu`, `menu_text`, `menu_disabled` | 15, 0, 5 | drop-downs |
| `highlight`, `highlight_text` | 3, 15 | the open title and the item under the pointer |
| `edge` | 0 | outlines of the bar, menus and frames |
| `bevel` | 5 | inner light line on the top and left edges, or `none` |
| `shadow` | 0 | menus' and windows' drop shadow (2 px right and below), or `none` |
| `title`, `title_text` | 15, 0 | unfocused title bar |
| `title_focused`, `title_focused_text` | 3, 15 | focused title bar |

- Sizes follow the font: bar and title bar = font height + 4, menu rows =
  font height + 2. A font change on reload keeps every client part's size
  and position on screen, moves the outer rectangles, and sends GEOMETRY
  only where the client part changed (it shouldn't).
- A bad value (`desktop = 99`, `font = 9`, `bevel = maybe`) is logged on the
  WM's stderr, naming the key, the value and what's allowed, and the
  default is used: `wm: theme: wm.desktop = 99: not a color 0-15 or none;
  default 2 used`. The WM reads the theme at start and on THEME_RELOAD.
- `wm reload` (like `wm list`): connects, sends THEME_RELOAD, then SYNC,
  and exits 0 (1 with a message on stderr when no WM runs).

## How the WM does it

New files in `programs/wm/` (plain C and host-tested where marked):
- `wm_theme.{h,c}` (host-tested): `wm_theme` struct and
  `wm_theme_load(get, ctx, &theme)`, where `get` is a key getter (the WM
  passes one over `ace_config_get`; tests pass a table). Parsing, defaults
  and the bad-value messages (returned as text, so tests check them) live
  here. The defaults are one table (Representation).
- `wm_menu.{h,c}` (host-tested): parse and validate MENU_SET's items into a
  `wm_menu` (flat array plus each item's parent and child range); layout
  (title positions in the bar, drop-down and submenu rectangles from the
  font's size, clamped to the screen); shortcut lookup
  (`wm_menu_shortcut(menu, mods, hid, ch)` returns the item or none, and
  whether it's disabled); shortcut text (`Ctrl+Shift+S`, `F5`, `Del`, from
  a table of HID names); and the **navigation state machine**: state (open
  title, highlighted item, open submenu and its item), inputs (pointer
  press/release/motion at a bar or menu position, keys), outputs (redraw
  these parts, pick id, close). Disabled items and separators are skipped
  by the arrows and can't be picked.
- `wm_menubar.c` (the card side, not host-tested): the bar and the open
  drop-down/submenu as **WM-owned popup windows** (no frame; the bar is
  created at setup and in `wins_recreate`, drop-downs when opened, destroyed
  when closed), drawing with the theme, routing the bar's and menus' card
  events into the state machine, sending MENU to the owner.
- `wm.c`: F10 and the shortcuts in the key path, next to the escape keys
  (`wm_route`), before keys go to the focused client. While a menu is open,
  every key goes to the menu. A press outside the bar and menus closes them
  and is not delivered (as with popups).
- `wm_windows.c`: frames drawn from the theme (bevel, shadow, colors, font;
  close box as today, min/max come in 9.1.3), insets from the font; the
  desktop pattern on the root's Exposes; the bar strip kept clear (auto
  placement starts below it; `win_configured`/`win_resize_requested`/
  `win_configure` clamp the outer top to the bar's bottom, for popups too);
  the bar and an open menu raised again after any window is raised or a
  popup created.
- `wm_clients.c`: MENU_SET (validate, store on the `win_t`, redraw the bar
  if that window has the focus; a MENU_SET for a window whose menu is open
  closes the menu first), THEME_RELOAD, MENU sends, LIST's new flag.

Behavior details (Claude's choices, settled here):
- **Mouse:** pressing a title opens its drop-down; releasing over an item
  picks it (press, drag, release), and a click on a title leaves the menu
  open for a second click (click, then click). While open, moving over
  another title switches menus; resting over a parent opens its submenu at
  once (no delay); moving back to the parent's drop-down closes it. A
  release over nothing, a disabled item or a separator leaves the menu open.
- **Keys while open:** Left/Right change title (wrapping), or Right opens
  a submenu and Left closes it. Up/Down move (wrapping, skipping disabled
  items and separators). Enter picks (or opens a submenu). Esc and F10
  close it all. F10 with no menus does nothing.
- **Focus changes, the window's destruction or its client's exit close an
  open menu** and update the bar. A pick sends MENU, then closes the menu.
- **Shortcuts** need the exact modifiers. A character key compares case-
  folded with `FcKey.ch` (so Ctrl+S matches with Caps Lock); a HID key
  compares `FcKey.hid`. Only the focused window's menus count. Keys go
  through the shortcut check before the client, never while a menu is open.
- **Shadows** are drawn inside the window's outer rectangle (right and
  bottom insets grow by 2). The two corner squares the shadow doesn't cover
  are filled with the desktop color, so they show the desktop's color but
  not its pattern (an open question).
- **The desktop pattern** must not cost a full screen of `fc_pixels` per
  Expose (~77 KB, half a second over SPI). Upload a small tile image (e.g.
  16×16) once, at setup and after LOST, and blit it over each exposed
  rectangle, clipped. Measure a full-screen repaint and log it with `-v`.
- **Card window budget:** the bar and up to two open menus are WM windows.
  WELCOME's max windows becomes the card's minus 3, and the WM refuses a
  client's create past that (`ENOSPC`, as today when the table is full).

## Steps

1. Protocol and library: version 2, MENU_SET, THEME_RELOAD, MENU, LIST flag
   bit 3; `wm_menu_item`, `wm_menu_set`, `wm_theme_reload`, the event.
   Host tests in `sdk/wm/test/test_wm_proto.c` (round trips, sizes,
   `EMSGSIZE`).
2. `wm_theme` and its host tests; defaults in `programs/etc/system.conf`.
3. `wm_menu` (parse/validate, layout, shortcuts, state machine) and its host
   tests (`programs/wm/test/`, beside `test_wm_parts.c` or a new
   `test_wm_menu.c`).
4. Restyle the frames and the desktop from the theme; keep the bar strip
   clear. Check by eye with `wmdemo`.
5. `wm_menubar.c`: bar, drop-downs, submenus, mouse and keys, F10,
   shortcuts, MENU; THEME_RELOAD and `wm reload`.
6. `wmdemo` gets menus (below) and prints each MENU it gets; `wmtest` and
   `wm.t` grow (below).
7. Docs: `doc/wm.md` (MENU_SET, MENU, THEME_RELOAD, the bar, F10, shortcut
   rules, the theme keys, `wm reload`, version 2); `.claude/modules/apps/
   gui.md` (the bar and theme design); COVERAGE.md for the new checks.

## Tests

Host (`make test`):
- Proto: MENU_SET packs and unpacks with 0, 1 and 200 items; a set past
  8 KB is `EMSGSIZE`; MENU and THEME_RELOAD round trips; LIST's bit 3.
- Theme: every default; each key with a good value; bad values (out of
  range, not a number, `none` where it isn't allowed, an unknown pattern)
  give the default and a message naming the key; unknown `[wm]` keys are
  ignored.
- Menu validation: each EINVAL rule above, one test each, and a valid set
  with every feature (separator, disabled, checked, submenu, shortcuts).
- Layout: title positions, drop-down width from the longest label plus the
  longest shortcut, a drop-down near the right edge shifted left, a submenu
  that doesn't fit on the right opening on the left, a tall drop-down cut at
  the screen's bottom (provisional).
- Shortcuts: exact modifiers (Ctrl+S doesn't fire on Ctrl+Shift+S, nor on
  S alone); case folding; HID keys; disabled item swallowed (returns the
  item, marked disabled); no match when the set is empty; shortcut text
  (`Ctrl+Q`, `Ctrl+Shift+S`, `Alt+F4`, `Del`).
- State machine: open by press, pick by release; click-click; switching
  titles by motion; submenu open on hover and closed on return; arrows
  wrapping and skipping disabled items and separators (a drop-down with
  only disabled items: Up/Down stay put); Enter on a parent opens it; Esc
  and F10 close; a press outside closes (and says "swallow").

Board (`wm.t`, through `wmtest`, which runs its own WM). The battery has no
keyboard or mouse, so picking and shortcuts are host-tested and checked by
hand:
- MENU_SET on an own window: `wm list` shows `menus`; count 0 removes it.
- MENU_SET on another client's window: `EPERM`; on a popup: `EINVAL`; a
  depth jump, a duplicate shortcut and F10 as a shortcut: `EINVAL` (the
  WM's log names the rule).
- CONFIGURE with the top inside the bar: GEOMETRY puts the client part
  below the bar; WINDOW_CREATE with y in the bar: the same.
- THEME_RELOAD: `config set wm.desktop 99`, `wm reload`: the WM's log has
  the bad-value line; `config unset wm.desktop`, `wm reload`: no such line.
  `wm reload` with no WM: exit 1.
- A v1 client gets `EPROTO` (if wmtest doesn't check it yet).
- WELCOME's max windows is the card's minus 3.

By hand (`wmdemo`, list them in the commit and in STATUS "Ask Andre"):
- wmdemo's menus: File (New Ctrl+N, Open… Ctrl+O, Open Recent ► three
  names, separator, Save Ctrl+S, Save As… disabled, separator, Auto-save
  checked and toggled on pick by resending the set, separator, Quit Ctrl+Q
  ending wmdemo), Edit (Undo Ctrl+Z disabled, Cut, Copy, Paste), Help
  (About). Two windows, the second with no menus, to see the bar change
  with focus.
- Mouse press-drag-release and click-click; F10 and the arrows; a shortcut;
  a disabled shortcut swallowed; a menu open when the window closes
  (Ctrl+Alt+W); the bar after kshell; `config set wm.title_focused 12`,
  `wm reload`; `config set wm.font 2`, `wm reload` (taller bar and titles).

## Open questions (provisional choices; record them in OPEN_QUESTIONS.md)

- Submenus one level deep only (depth ≤ 2).
- Limits: 12 titles, 255 items, labels 40 bytes, titles 20 bytes, one 8 KB
  message.
- A drop-down taller than the screen is cut (no scrolling).
- The shadow corners show the desktop color, not its pattern.
- Bar titles that don't fit the bar's width are left out (9.1.2's clock and
  icons will take room on the right).
- The theme isn't shared with clients yet; 9.2's toolkit will want it
  (read the same `[wm]` keys, or a message).
- Any client may send THEME_RELOAD.
