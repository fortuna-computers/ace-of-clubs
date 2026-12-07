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
  `wm -v` logs every message, in readable form, on its stderr.
- `wm list` prints the WM's clients and windows (one line each; the `wm
  list` connection itself is marked):

  ```
  client 12: 2 windows, 1 images, 0 fonts, .in 0, merged 0, dropped 0
  window 3: client 12, 100,50 300x200, focused "Editor"
  ```

- The WM runs until it is killed, or until Ctrl+Alt+Backspace. When it
  ends, the card goes back to terminal mode (the last gpu fd closed) and
  every client sees `ECONNRESET`.
- Escape keys, never passed to programs (neither the press nor its
  release): **Ctrl+Alt+Backspace** quits the WM; **Ctrl+Alt+W** disconnects
  the program that owns the focused window (its windows go, the WM logs
  "client <pid> closed by Ctrl+Alt+W").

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
| `wm_screen()` | Screen width, height and the card's maximum windows (root included). |
| `wm_window_create(&spec)` | A window: its id, or `EINVAL` (a bad spec), `ENOSPC` (the card's table is full). |
| `wm_window_destroy(win)`, `wm_window_configure(win, x, y, w, h)`, `wm_window_title(win, s)`, `wm_window_motion(win, on)` | Asynchronous: a failure comes back as an `WM_EV_ERROR` event. |
| `wm_draw(win, bytes, n)` | Whole `fc_*` commands for the window's client part, up to 256 KB (`EMSGSIZE` above). |
| `wm_image_alloc()`, `wm_font_alloc()` | A slot of the program's own (images 0–1023, fonts 8–15), or `ENOSPC`. |
| `wm_image_free(slot)`, `wm_font_free(slot)` | Asynchronous; the card's copy is deleted. |
| `wm_upload(slot, file, n)` | An FVB image (magic "FB") or FVF font (magic "FF") into an owned slot, replacing what it held. Waits: 0, or `EPERM` (not yours), `EINVAL` (a free slot, or neither magic), `ENOMEM` (the card has no room), `EIO` (the card didn't answer). |
| `wm_sync()` | Waits until everything sent so far reached the card. |
| `wm_list(...)` | The WM's clients and windows (what `wm list` prints). |
| `wm_event_next(&ev, timeout_ms)` | The next event: 1, 0 on timeout (-1 waits forever), or -1 (`ECONNRESET`: the WM is gone or dropped the program). |

`wm_window_spec`: `x`, `y` (the client part's corner on screen; both
`WM_PLACE_AUTO` to let the WM place it), `w`, `h` (the client part's size;
both 0 for a default size, one of them alone is `EINVAL`), `background` (the
color the card fills exposed areas with; `FC_BACKGROUND_NONE` for none),
`motion` (mouse-motion events), `popup`, `title` (up to 63 bytes of UTF-8).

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
- **Frames.** The WM draws every normal window's frame: a 1-pixel border
  and a title bar with the title and a close box. Dragging the title bar
  moves the window; the edges and corners resize it (the card shows a
  rubber band, the WM accepts the size). The focused window's title bar is
  blue.
- **Focus.** A new normal window gets the focus; a click focuses and raises
  a window. Keys go to the focused window's program.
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
  recreates every window (same ids, geometry, stacking, focus) and sends
  `WM_EV_LOST` to every program; the card's Exposes make them redraw.
- Window ids are not reused right away, so a late event never reaches the
  wrong window.

## The protocol

The library speaks it; a program in another language (Lua's `string.pack`)
can too. Every message is a type byte, then fixed little-endian fields; text
and data run to the message's end. The layouts are in `sdk/wm/wm_proto.h`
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

Client to WM, on `.out` (`req`: u16, chosen by the client and echoed in the
REPLY):

| Type | Message | Fields | Answer |
|---|---|---|---|
| 0x10 | WINDOW_CREATE | req, x, y (i16), w, h (u16), background (u8), flags (u8: bit 0 motion, bit 1 popup), title | REPLY: window id |
| 0x11 | WINDOW_DESTROY | window (u16) | |
| 0x12 | WINDOW_CONFIGURE | window, x, y, w, h (client part) | GEOMETRY if it changed |
| 0x13 | WINDOW_TITLE | window, title | |
| 0x14 | WINDOW_MOTION | window, on (u8) | |
| 0x18 | DRAW | flags (u8: bit 0 more follows, bit 1 continuation), window, [not on continuations: total length (u32)], fc bytes | |
| 0x20 | IMAGE_ALLOC | req | REPLY: slot |
| 0x21 | IMAGE_FREE | slot (u16) | |
| 0x22 | FONT_ALLOC | req | REPLY: slot |
| 0x23 | FONT_FREE | slot | |
| 0x24 | UPLOAD | req, flags (as DRAW), slot, [first: total length (u32)], file bytes | REPLY: status |
| 0x30 | SYNC | req | REPLY once a card echo sent after everything before it came back |
| 0x31 | LIST | req | LIST_CLIENT and LIST_WINDOW messages, then REPLY (value: how many) |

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
| 0x97 | LIST_WINDOW | window, owner pid (u32), x, y, w, h, flags (u8: bit 0 popup, bit 1 focused, bit 2 motion), title (up to 40 bytes) |

A DRAW or UPLOAD bigger than one message is split: the first message
carries the total length and has "more follows" set; continuations have the
continuation bit, and the last one has "more follows" clear. Any other
message in between, or a new first message, discards the unfinished batch.
UPLOAD's kind (image or font) comes from the file's magic.

## Limits (provisional)

Batches and uploads up to 256 KB; `.out` 16 × 8 KB (128 KB of PSRAM per
client), `.in` 64 × 64 B; hung after 2 s with a full queue; motion merged
from 48 of 64 messages; 15 clients (32 queues in the system); windows: the
card's table (32, root included).
