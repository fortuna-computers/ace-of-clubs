# The window manager's protocol

How GUI programs talk to the window manager (WM). Programs do not speak it
themselves: the client library [wm_client.h](../developer/gui/wm-client.md)
does, and the widget library, the game library and the Lua `ui` and `game`
modules sit on top of that. This page is for someone changing the WM or the
library, or writing a client in another language. The definitions are
`sdk/wm/wm_proto.h` (the types, the constants and the packing functions
`wm_pack` and `wm_unpack`) and `sdk/wm/wm_proto.c`; the protocol's version,
`WM_PROTO_VERSION`, is **11**.

## The connection

The messages travel over POSIX message queues ([mqueue.h](../developer/posix/mqueue.md),
[IPC](ipc.md)). There are three kinds:

| Queue | Created by | Direction | Size |
|---|---|---|---|
| `/wm` | the WM | clients send `HELLO` | 16 messages of 16 bytes |
| `/wm.PID.out` | the client | client to WM: requests and drawing | 16 messages of 8 KB (PSRAM) |
| `/wm.PID.in` | the client | WM to client: replies and events | 64 messages of 64 bytes |

`PID` is the client's process id. To connect, a client:

1. opens `/wm` (`ENOENT` means there is no WM);
2. creates its two queues (`O_EXCL`: `EEXIST` means a stale process left them);
3. sends `HELLO` with the protocol version and its pid;
4. waits up to a second on its `.in` queue for `WELCOME` (the WM's protocol
   version, the screen's size and the number of windows left);
5. unlinks the two queue names (the WM unlinks them too once it has opened
   them: whoever is first wins). The queues live while both sides hold them.

A client that exits, or that the WM disconnects, closes its queues; the WM then
destroys the client's windows and frees its image and font slots on the card.
A client the WM disconnected sees `POLLHUP` on its `.in` queue.

## Message format

A message is a **type byte**, then the fields of its type, little endian,
packed with no padding. Text and data come last and run to the end of the
message: a window title, the bytes of a draw batch. A text with fields after it
(a window's title, then its owner) is NUL-terminated. `wm_pack` and
`wm_unpack` reject a type they do not know and a length that does not fit the
type; the WM answers it with `ERROR` (`EINVAL`) and goes on.

`req` is a 16-bit request number the client picks. A request that gets an
answer carries one, and the answer is a `REPLY` with the same `req`, a `status`
(0 or an errno) and a `value`. A request with no `req` (drawing, changing a
window) is not answered when it works, and fails with an `ERROR` message that
names the message type and the window or slot.

Big things are sent in **chunks**: a `DRAW` batch (the card's own command bytes)
or an `UPLOAD` file (an image or a font) up to 256 KB is cut into messages of at
most 8 KB. The first carries the total length, and a flag says more follow;
the next ones are marked as continuations and carry no length.

## From a client to the WM

| Type | Code | Fields | What it does |
|---|---|---|---|
| `HELLO` | 0x01 | version, pid | connects (on `/wm`) |
| `WINDOW_CREATE` | 0x10 | req, rectangle, background, flags, title, owner | opens a window; the reply's value is its id |
| `WINDOW_DESTROY` | 0x11 | id | closes it |
| `WINDOW_CONFIGURE` | 0x12 | id, rectangle | moves or resizes the client part |
| `WINDOW_TITLE` | 0x13 | id, title | |
| `WINDOW_MOTION_SET` | 0x14 | id, on | mouse-motion events on or off |
| `MENU_SET` | 0x15 | id, count, items | the window's menu bar |
| `WINDOW_STATE` | 0x16 | id, state | normal, minimized or maximized |
| `MENU_POPUP` | 0x17 | id, x, y, count, items | a pop-up menu at a point |
| `DRAW` | 0x18 | flags, id, [total], data | the card's drawing commands for a window |
| `IMAGE_ALLOC`, `FONT_ALLOC` | 0x20, 0x22 | req | takes a card slot; the reply's value is the slot |
| `IMAGE_FREE`, `FONT_FREE` | 0x21, 0x23 | id | frees it |
| `UPLOAD` | 0x24 | req, flags, id, [total], data | an FVB image or FVF font into a slot ([formats](../developer/formats.md)) |
| `SYNC` | 0x30 | req | the reply comes once everything sent before has reached the card |
| `LIST` | 0x31 | req | the WM answers with `LIST_CLIENT` and `LIST_WINDOW` messages, then a reply |
| `THEME_RELOAD` | 0x32 | | the WM rereads the theme (`wm reload`) |
| `THEME_GET` | 0x33 | req | the WM answers with `THEME`, then a reply |
| `CLIP_SET`, `CLIP_GET` | 0x34, 0x35 | req, chunks / req | the clipboard (UTF-8 text, 64 KB at most); a get is answered by `CLIP_DATA` messages, then a reply |
| `SHOT` | 0x36 | req, what | a screenshot (screen or focused window) as `SHOT_DATA` messages (the FVB file), then a reply |
| `FULLSCREEN` | 0x37 | req, id, on | hands the whole screen to a window (or takes it back) |

Window flags (`WINDOW_CREATE`): `MOTION`, `POPUP` (no frame, above the other
windows, never focused), `FIXED` (no resize or maximize), `MODAL` (blocks its
owner), `DOUBLE` (a back buffer on the card, for games) and `FRAMES` (tell me
when a frame has been shown). A window's position and size are those of its
**client part**, inside the frame; position `WM_PLACE_AUTO` lets the WM place
it, and size 0 gives a default one.

Menu items are a flat list: depth 0 is a title in the menu bar, 1 an item in
its drop-down, 2 an item in a submenu; each has flags (separator, disabled,
checked), an id that comes back in `MENU`, a shortcut (modifiers and a key,
or a keyboard code for keys like F1 and the arrows) and a label.

## From the WM to a client

| Type | Code | Fields | Meaning |
|---|---|---|---|
| `WELCOME` | 0x80 | version, width, height, max windows | the answer to `HELLO`; max windows counts all programs' windows together (the card's, less the root and the WM's own 4) |
| `REPLY` | 0x81 | req, status, value | the answer to a request |
| `ERROR` | 0x82 | errno, message type, id | a request without `req` failed |
| `CARD_EVENT` | 0x90 | the card's raw event bytes | a keyboard or mouse event, in the card's own format, already translated to the window's coordinates |
| `GEOMETRY` | 0x91 | id, rectangle | the client part's place on screen changed |
| `FOCUS` | 0x92 | id, on | the window gained or lost the focus |
| `CLOSE_REQUESTED` | 0x93 | id | the user clicked the close box: the client decides |
| `LOST` | 0x94 | | the card's images and fonts are gone (after kshell): upload them again |
| `POPUP_OUTSIDE` | 0x95 | id | a click outside a pop-up window |
| `LIST_CLIENT`, `LIST_WINDOW` | 0x96, 0x97 | a client's pid, counts; a window's owner, place, flags, title | the answers to `LIST` |
| `MENU` | 0x98 | id, item id | a menu item was picked, or its shortcut pressed |
| `STATE` | 0x99 | id, state | the window was minimized, maximized or restored |
| `THEME` | 0x9A | count, colors | the theme's colors by role, in the order of `wm_color_role` |
| `THEME_CHANGED` | 0x9B | | the theme was reloaded: ask again with `THEME_GET` |
| `MENU_POPUP_DONE` | 0x9C | id, picked, item | a pop-up menu closed |
| `CLIP_DATA` | 0x9D | req, bytes | a piece of the clipboard |
| `SHOT_DATA` | 0x9E | req, bytes | a piece of the screenshot |
| `SCREEN` | 0x9F | width, height, max windows | the screen's size changed; the numbers are `WELCOME`'s (version 0) |

`THEME` carries a table of colors indexed by role (`WM_COLOR_FACE`,
`_TEXT`, `_TEXT_DISABLED`, `_EDGE`, `_BEVEL_LIGHT`, `_BEVEL_DARK`, `_FIELD`,
`_FIELD_TEXT`, `_HIGHLIGHT`, `_HIGHLIGHT_TEXT`, `_FOCUS`). A client that knows
more roles than the table holds uses its own defaults for the rest, so new
roles are only ever added at the end.

## Rules to keep in mind

- **One connection per process.** The queue names hold the pid.
- **The `.in` queue is small.** The WM keeps a short backlog for a client whose
  queue is full; a client that still has not read when that is full too is
  disconnected as hung (its windows go) and the process is ended: SIGTERM at
  once, SIGKILL 2 s later if it is still there. `wm_fd` is the descriptor to `poll`.
- **Drawing is the card's own protocol**, not the WM's: the WM clips it to the
  window, offsets it, and forwards it. See [Graphics card](graphics-card.md) and
  [fortuna_client.h](../developer/ace/ace-gpu.md).
- **A change to the protocol bumps `WM_PROTO_VERSION`.** `HELLO` fails with
  `EPROTO` between versions; both sides are built from the same SDK.

## The WM's own popups

The menu bar, the drop-downs, the right-click menus, the calendar and the volume
view are windows the WM makes itself. The card draws to the screen as commands
arrive, so a redraw that starts by clearing the window can show it blank for a
frame. Each of these windows therefore asks the card for a back buffer (`0x9B`)
when the card's info answer says it fits (programs' windows come first), draws
whole into it and swaps (`0x9C`). The WM logs one line per window ("menu 12: back
buffer on (180x240)"). A window left without one draws on the screen and repaints
only the rows whose highlight changed.
