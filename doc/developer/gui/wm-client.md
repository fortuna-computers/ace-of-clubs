# wm_client.h

The window manager's client library: windows, drawing, events, menus and the
clipboard, all through the window manager (which must be running). A shared
library, `wm` (`/sys/lib/libwm.so.1`; `ACE_USES = wm`), or compiled into a
program with `$(ACE_WM_CLIENT)`; see [GUI development overview](gui-overview.md).

Drawing is the card's own command bytes, built with `<fortuna_client.h>` and
sent with `wm_draw`. There is **one connection per process** and the library is
not thread-safe. Functions return -1 and set `errno` on failure; `ECONNRESET`
means the window manager is gone or dropped this program (call
`wm_disconnect`, and `wm_connect` again if you like). The messages the library
sends are described in [the window manager's protocol](../../internals/wm-protocol.md).

## Functions

- Connection: `wm_connect`, `wm_disconnect`, `wm_fd`, `wm_screen`, `wm_sync`, the macro `WM_GUI_PROGRAM`
- Windows: `wm_window_create`, `wm_window_destroy`, `wm_window_configure`,
  `wm_window_title`, `wm_window_motion`, `wm_window_state`
- Drawing: `wm_draw`, `wm_image_alloc`, `wm_image_free`, `wm_font_alloc`,
  `wm_font_free`, `wm_upload`
- Events: `wm_event_next`
- Menus: `wm_menu_set`, `wm_menu_popup`
- Theme: `wm_theme_reload`, `wm_theme_get`
- Clipboard: `wm_clip_set`, `wm_clip_get`
- Full screen: `wm_fullscreen`
- Others: `wm_shot`, `wm_list`

## Connection

### Synopsis

```c fragment
int wm_connect(void);
void wm_disconnect(void);
int wm_fd(void);
const wm_info *wm_screen(void);
int wm_sync(void);

typedef struct {
    uint16_t width, height;
    uint8_t max_windows;   // all programs' windows together: the card's, less the root and 4 for the WM's own
} wm_info;
```

### Description

`wm_connect` connects to the window manager. `wm_disconnect` closes the
connection: the window manager destroys the program's windows and frees its
card slots. `wm_fd` is the descriptor events arrive on, for `poll()` (`POLLIN`;
`POLLHUP` when the window manager is gone), -1 when not connected. `wm_screen`
gives the screen's size. `wm_sync` waits until everything sent so far has
reached the card.

`WM_GUI_PROGRAM();` (at file scope, once) marks the program as a window program: it adds a
one-byte section named `.ace.gui` to the ELF file, and [File Manager](../../user/apps/gui/files.md)
then runs the program without a terminal. Programs that use [`<ui.h>`](ui.md) or the game library
are marked already; write it only in a program that uses this raw client.

### Return value

`wm_connect` returns 0, or -1 with `ENOENT` (no window manager), `EPROTO`
(another protocol version), `EISCONN`, `ETIMEDOUT` (no answer in 1 second),
`ECONNREFUSED` (no room) or `EEXIST` (queues of a stale process with this pid).
`wm_screen` returns `NULL` when not connected. The screen is 640x480, or 848x480 while the monitor is 16:9: don't assume 640. The size can change while the program
runs, when the monitor's aspect changes: `WM_EV_SCREEN` says so, and `wm_screen` then
returns the new size.

## Windows

### Synopsis

```c fragment
typedef struct {
    int x, y;            // client part's corner; both WM_PLACE_AUTO: the WM places it
    int w, h;            // client part's size; both 0: a default size
    uint8_t background;  // fill for exposed areas; FC_BACKGROUND_NONE: none
    bool motion;         // mouse-motion events from the start
    bool popup;          // no frame, above normal windows, never focused
    bool fixed;          // no resizing and no maximize
    const char *title;   // up to WM_TITLE_MAX (63) bytes of UTF-8; NULL: none
    bool modal;          // a modal dialog: blocks its owner until it goes
    int owner;           // the dialog's owner window of this program; 0: none
    bool double_buffer;  // the card's back buffer for the client part (see below)
    bool frames;         // WM_EV_FRAME after each swap
} wm_window_spec;

int wm_window_create(const wm_window_spec *spec);
int wm_window_destroy(int win);
int wm_window_configure(int win, int x, int y, int w, int h);
int wm_window_title(int win, const char *title);
int wm_window_motion(int win, bool on);
int wm_window_state(uint16_t win, uint8_t state);
```

### Description

A window has a **client part**, the area the program draws in; the window
manager adds the frame. Fields left out of a designated initializer are 0, so
set `x` and `y` to `WM_PLACE_AUTO` to let the window manager place the window.
A window placed this way that would run off the screen is moved left and up until
it fits (one larger than the screen starts at the left, below the bar).

- `wm_window_create` makes a window. A `WM_EV_GEOMETRY` and then Expose events
  follow. The window manager draws the frame and title.
- `wm_window_configure` moves or resizes the client part (the window manager
  decides; a geometry event follows when it changed).
- `wm_window_motion` turns mouse-motion events on or off.
- `wm_window_state(win, state)` asks for `WM_STATE_NORMAL` (restore),
  `WM_STATE_MINIMIZED` or `WM_STATE_MAXIMIZED`. It is asynchronous:
  `WM_EV_STATE` follows the change.

**Window states.** A normal window is normal, minimized or maximized. The user
changes it with the title bar's boxes, the Windows menu and Alt+Tab. A
maximized window has no frame: its client part is the whole screen below the
bar (a `WM_EV_GEOMETRY` tells the new size), and it cannot be moved or resized
by the mouse; the menu bar has its minimize, restore and close buttons. A minimized window leaves the screen, gets no mouse events and
loses the focus; no `WM_EV_GEOMETRY` is sent, and drawing to it is accepted and
dropped. Restoring puts it back where it was, raised and focused, and the
program redraws on the Expose events.

A window on another virtual desktop (Alt+1..4) behaves the same way: it is off
screen, gets no mouse events and no focus, drawing to it is dropped, and the
program redraws on the Expose events when the user comes back. No `WM_EV_STATE`
is sent for it, and its state (normal, minimized, maximized) is kept. A
dialog belongs to its owner's desktop. A window created while the user is on
desktop 2 is on desktop 2.

**Modal windows.** A window created with `modal` and an `owner` blocks that
window: the window manager centers the dialog over the owner and keeps the
owner's focus and clicks for the dialog. Most programs use the widget
library's dialogs instead ([`ui_dialog_new`](ui.md)).

**Double-buffered windows (games).** With `double_buffer` the card gives the
window's client part a back buffer (`fc_double_buffer`, which costs
2 x ((w + 1) / 2) x h bytes of the card's image and font memory). Drawing in
`wm_draw` goes to the back buffer, and a batch that ends with
`fc_swap_window(id)` shows it at the next VSync, with no tearing. The card
repaints the window from the last swapped frame when it moves or is uncovered,
so such a window gets no Exposes for that (only one for the whole client part
at the start, and after a resize). The swap is not a request: the program puts
`fc_swap_window` in its own batch. The card's stream waits for that VSync, so
the window manager's write can block up to about 16 ms: it is meant for
programs that draw once per frame.

- If the card has no room for the buffers when the window is made (the window
  manager asks the card's free memory), the program gets `WM_EV_ERROR` with
  `ENOMEM` and `msg_type` `WM_WINDOW_CREATE`, and the window stays
  single-buffered. It still draws, and a swap then only waits for the VSync.
  The buffer is made again after a card recovery (kshell).
- The window manager keeps the client part at an **even screen x** (the buffer
  packs two pixels to a byte): when a placement, a move or a configure would
  leave it odd, the window is put 1 pixel left (right at the screen's left
  edge). `WM_EV_GEOMETRY` has the real place.
- A minimized window's drawing is dropped, swaps included: no frames.
- `fc_scroll` works in a window's batch like any other command.

With `frames`, each swap of the window sends `WM_EV_FRAME` (`ev.frame.window`,
`ev.frame.vsync`: the card's VSync count, low 16 bits) once the frame is on
screen: consecutive frames 1 apart missed no VSync; 2 means it came a VSync
late. Frame events work with single-buffered windows too.

### Return value

`wm_window_create` returns the window's id, or -1 with `EINVAL` (a bad spec; an
owner without `modal`, a popup or an unknown owner; `modal` with `popup`;
`double_buffer` with `popup`),
`ENOSPC` (the card's window table is full) or `EPERM` (another program's
owner). The others return 0, or -1 and `errno`. A refusal of a request with no
reply, such as `wm_window_state`, comes as `WM_EV_ERROR` (`EINVAL`: a popup, an
unknown state, or maximize for a fixed window; `EINVAL` from
`wm_window_configure`: a zero size, or one whose frame would pass 65535;
`EPERM`: another program's window).

## Drawing

### Synopsis

```c fragment
int wm_draw(int win, const void *fc_bytes, size_t n);
int wm_image_alloc(void);
int wm_image_free(int slot);
int wm_font_alloc(void);
int wm_font_free(int slot);
int wm_upload(int slot, const void *file, size_t n);
```

### Description

`wm_draw` sends whole `fc_*` commands (up to `WM_BATCH_MAX`, 256 KB) for the
client part of `win`. They reach the card together, never mixed with another
program's, and are clipped to the client part and to what other windows leave
visible. It blocks while the window manager is behind: the link is the limit.
The window manager does not parse the bytes: do not put window or mode commands
in a batch.

Images and fonts live in card **slots**: images 0 to 1023, fonts 8 to 15. A
program allocates its own slots with `wm_image_alloc` and `wm_font_alloc`, and
gives them back with `wm_image_free` and `wm_font_free`. `wm_upload` sends an
FVB image or FVF font file into an owned slot (by the slot's kind), replacing
what it held, and waits for the window manager's answer. Upload again on
`WM_EV_LOST`.

### Return value

`wm_draw` returns 0, or -1 with `EMSGSIZE` above the limit. The allocators
return the slot, or -1 with `ENOSPC`. `wm_upload` returns 0, or -1 with `EPERM`
(not your slot), `ENOMEM` (the card has no room) or `EMSGSIZE`.

## Events

### Synopsis

```c fragment
int wm_event_next(wm_event *ev, int timeout_ms);

typedef struct {
    wm_event_type type;
    uint16_t window;     // the window it is about (0 for LOST)
    union {
        FcEvent card;
        wm_rect geometry;
        bool focus_in;
        struct { int err; uint8_t msg_type; uint16_t id; } error;
        struct { uint16_t window; uint16_t id; } menu;
        struct { uint16_t window; bool picked; uint16_t id; } popup_done;
        struct { uint16_t window; uint8_t state; } state;
    };
} wm_event;
```

### Description

`wm_event_next` waits up to `timeout_ms` for the next event (-1: forever, 0:
look only). The types:

| Type | Meaning |
|---|---|
| `WM_EV_CARD` | the card's own event for one of the program's windows, in `ev.card`: keyboard, mouse button or motion, Expose. Coordinates are the client part's |
| `WM_EV_GEOMETRY` | the client part's place on screen, in `ev.geometry` (after create, move, resize) |
| `WM_EV_FOCUS` | the window got (`focus_in` true) or lost the keyboard |
| `WM_EV_CLOSE_REQUESTED` | the user clicked the close box: destroy the window, or ask first |
| `WM_EV_LOST` | the card's images and fonts are gone (kshell): upload them again |
| `WM_EV_POPUP_OUTSIDE` | a press outside the program's popups (`window` is the popup) |
| `WM_EV_ERROR` | a request without a reply failed |
| `WM_EV_MENU` | the user picked a menu item (or its shortcut) |
| `WM_EV_STATE` | the window was minimized, maximized or restored |
| `WM_EV_THEME_CHANGED` | the theme was reloaded: call `wm_theme_get` again |
| `WM_EV_MENU_POPUP_DONE` | a popup menu closed |
| `WM_EV_SCREEN` | the screen's size changed (the monitor's aspect): `wm_screen` has the new size |
| `WM_EV_FRAME` | a swap of a window made with `frames` is on screen: `ev.frame.window`, `ev.frame.vsync` |

### Return value

1 (`*ev` filled), 0 (nothing in `timeout_ms`), or -1 with `ECONNRESET` (the
window manager is gone or dropped this program).

A program that waits on other things too polls `wm_fd()` together with them and
calls `wm_event_next(&ev, 0)` while it returns 1.

## Menus

### Synopsis

```c fragment
typedef struct {
    uint8_t depth;     // 0 title, 1 item, 2 submenu item
    uint8_t flags;     // WM_MENU_SEPARATOR | WM_MENU_DISABLED | WM_MENU_CHECKED
    uint16_t id;       // comes back in WM_EV_MENU
    uint8_t mods;      // shortcut: WM_MOD_SHIFT | WM_MOD_CTRL | WM_MOD_ALT | WM_MOD_SUPER
    uint32_t key;      // the shortcut's character, or 0
    const char *label; // UTF-8
} wm_menu_item;

int wm_menu_set(uint16_t win, const wm_menu_item *items, size_t n);
int wm_menu_popup(uint16_t win, int x, int y, const wm_menu_item *items, size_t n);
```

### Description

`wm_menu_set` gives a window menus. The window manager shows the focused
window's menus in its menu bar and sends `WM_EV_MENU` when an item is picked,
by the mouse, by F10 and the keyboard, or by its shortcut (Alt+1..4 and Alt+Shift+1..4 belong to the desktops and are refused). `items` is the whole
set: titles at depth 0, their items at depth 1 and submenu items at depth 2
(submenus go one level deep). It replaces the window's menus; `n` 0 removes
them. Limits: 12 titles, 255 items, labels of 40 bytes (20 for titles), and
about 8 KB for the whole set.

`wm_menu_popup` opens a popup (context) menu at `x`, `y` in the client
coordinates of `win`, drawn and run by the window manager (items have no titles:
depth 0 an item, 1 a submenu item; shortcuts are shown but not bound).
`WM_EV_MENU_POPUP_DONE` follows when it closes, picked or not. Only one popup
menu is open at a time: a new one closes the open one.

### Return value

0, or -1 with `EMSGSIZE` (the set does not fit one message). A refused set
comes as `WM_EV_ERROR` (`EINVAL`; the window manager's log says which rule is
broken; `EPERM`: another program's window).

## Theme

### Synopsis

```c fragment
int wm_theme_reload(void);
int wm_theme_get(uint8_t *colors, int max);
```

### Description

`wm_theme_reload` makes the window manager reread its theme (the `[wm]` and
`[ui]` settings) and redraw; every client then gets `WM_EV_THEME_CHANGED`.
`wm_theme_get` copies the theme's colors by role (`wm_color_role` in
`wm_proto.h`) into `colors`, up to `max`.

### Return value

`wm_theme_get` returns how many colors the window manager sent (maybe fewer than
`WM_COLOR_COUNT`, from an older one: keep your own defaults for the rest), or -1.

## Clipboard

### Synopsis

```c fragment
#define WM_CLIP_TEXT ...   // UTF-8 text, the only type now
int wm_clip_set(uint8_t type, const void *data, size_t n);
void *wm_clip_get(uint8_t *type, size_t *n);
```

### Description

The window manager keeps one clipboard, and it outlives the program that set it.
`wm_clip_set` replaces it with `n` bytes (`n` 0 clears it). `wm_clip_get` returns
a `malloc`'d copy, `n` bytes plus a NUL, that the caller frees; when the
clipboard is empty it is `""` with `*n` 0 and `*type` 0. From the shell: `wm
clip` ([the desktop](../../user/apps/gui/wm.md)). The widget library has
[`ui_clip_set_text` and `ui_clip_text`](ui.md).

### Return value

`wm_clip_set`: 0, or -1 with `EFBIG` (over 64 KB), `EINVAL` (another type) or
`EILSEQ` (not UTF-8). `wm_clip_get`: `NULL` and `errno` on error.

## Full screen

### Synopsis

```c fragment
int wm_fullscreen(int win, bool on);
```

### Description

`wm_fullscreen` lends the graphics card to the program for a while: a
full-screen [game](../../game/README.md) takes the whole screen this way.
Only the program whose window `win` has the focus may ask. On:

1. `wm_fullscreen(win, true)`: the window manager closes its menus, the
   Alt+Tab box and its dialogs, stops drawing and gives up the card's events
   (it keeps the card open, so the card never drops to terminal mode).
2. The program opens the card itself with `ace_gpu_open(ACE_GPU_EVENTS)`
   ([ace/gpu.h](../ace/ace-gpu.md)) and may switch its mode, say to 320x240
   double-buffered.

Off, in this order:

1. The program closes every gpu descriptor it opened.
2. `wm_fullscreen(win, false)`: the window manager opens the card's events
   again (retrying while it is still busy), switches it back to GUI mode and
   recreates every window. Every program, this one too, gets `WM_EV_LOST`:
   upload images and fonts again.

A program that exits, crashes or disconnects while it holds the card gives it
back the same way. The connection stays open meanwhile, and the program keeps
its window. Other programs go on: their requests are answered, their drawing
and uploads are accepted and dropped (they redraw on the Exposes after
`WM_EV_LOST`), and `wm_shot` fails with `EBUSY`. No keys reach the window
manager while the card is lent, so its shortcuts (Ctrl+Alt+Backspace,
Alt+Tab) are the program's to handle.

### Return value

0, or -1 with `EPERM` (`win` is not the program's or doesn't have the focus),
`EBUSY` (the card is lent already, to this program too, or a screenshot is
running), `EINVAL` (off while the program doesn't hold the card) or `EIO` (the
window manager couldn't keep the card open; nothing changed).

## Others

```c fragment
typedef void (*wm_shot_sink)(void *ctx, const uint8_t *bytes, size_t len);
int wm_shot(uint8_t what, wm_shot_sink sink, void *ctx);
int wm_list(wm_client_info *c, int nc, int *clients, wm_window_info *w, int nw,
            int *windows);
```

`wm_shot` takes a screenshot (`what` is `WM_SHOT_SCREEN` or `WM_SHOT_WINDOW`) and
passes the picture, in the card's FVB format, to `sink` a piece at a time.
`EBUSY` when another program's shot is running, `ENOENT` when no window is
focused, `ENOTSUP` when the card is too old, `EIO` when the card sent no
picture. The [screenshot](../../user/apps/gui/screenshot.md) program uses it.
`wm_list` fills arrays with the window manager's clients and windows (for `wm
list` and tests).
