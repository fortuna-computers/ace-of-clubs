# Plan: task 9.0.3, client ↔ window-manager IPC

Planned 2026-12-07 with Andre. A fresh session develops it: read this file,
`.claude/modules/kernel/ipc.md` (message queues), `.claude/modules/apps/gui.md`,
the card's `~/prj/fortuna-graphics-card/doc/protocol.md` ("Events", "GUI
mode") and `doc/modules/gui.md` there (windows, frame/client parts, insets,
zones, focus, Expose); follow the steps; ask Andre before departing from them.
When done, delete this file in the same commit (decisions and open questions
go in the commit message, as usual) and mark 9.0.3 implemented in `TASKS.md`.

**Needs 9.0.1 built first** (`.claude/plans/gfx.md`: `ace_gpu_open`, the gpu
fd, whole writes, the events fd, the info event after kshell). If 9.0.1 is
not implemented yet, stop and tell Andre.

## Goal

GUI programs (clients) get windows, draw in them and receive their input,
**everything through the window manager (WM)**, a user program
(`programs/wm`). The WM is the only process that opens the graphics card;
it owns the card's global names (window ids, image and font slots), routes
events to the owning client and cleans up after a client that exits, crashes,
is killed or hangs. Clients talk to it over POSIX message queues (6.3) through
a small library compiled into each program. 9.0.3 delivers the IPC, a minimal
WM that 9.1 later grows, and the client-side documentation.

## Decisions taken (Andre's choices, 2026-12-07)

1. **Everything through the WM.** Only the WM opens the card (the
   `ACE_GPU_EVENTS` fd, also used for writing). Clients send drawing bytes to
   the WM, which forwards them. Why: the WM sees all events anyway, and it can
   control the card's resources (e.g. drop a killed client's images). Andre
   wants no message-size limit and no WM bottleneck: the cost per byte is one
   copy, and the ~150 KB/s SPI link stays the bottleneck.
2. **Message queues, not pipes.** Pipes can only be shared by inheritance
   (no `mkfifo`, no fd passing, no `AF_UNIX`), so a client started from a
   shell couldn't reach the WM. Drawing travels in queue messages; the
   **library splits** anything bigger than one message (8 KB) into
   continuation messages, so programs never see the limit.
3. **Connection:** the WM holds the well-known queue **`/wm`**. A client
   creates **`/wm.<pid>.out`** (client → WM: requests and drawing, in order,
   so a "create window" always comes before drawing on it) and
   **`/wm.<pid>.in`** (WM → client: replies and events), then sends `HELLO`
   on `/wm`. With 32 queues in the system: about 15 clients.
4. **Kernel: `POLLHUP` on message queues.** `poll()` on a queue fd adds
   `POLLHUP` while the caller's queue has **one holder** (everyone else has
   closed it). Every release nudges pollers. That's how the WM sees a dead
   client (its `.out`) and a client sees a dead or disconnecting WM (its
   `.in`). Generic, useful outside the GUI.
5. **Binary messages, card-style:** a type byte, then fixed little-endian
   fields, documented in tables like the card's protocol.md. Card events are
   forwarded in the card's own format.
6. **Real card numbers.** Clients see the card's real window ids and slot
   numbers; events pass through unchanged. The WM only checks ownership.
7. **The WM draws frames** (server-side decorations). Clients draw only the
   client part (part 0). They get WM-made events: geometry (moved/resized), focus in/out,
   close requested.
8. **Events forwarded: client part only.** Keys go to the owner of the
   focused window; mouse button/motion and Expose for part 0 go to the
   window's owner. Frame-part events, Configured, Resize requested and frame
   buttons stay with the WM. The WM may keep a key for itself before
   forwarding (9.1: Alt+Tab).
9. **Scope:** the IPC, plus `programs/wm` as a **minimal WM** (the same
   program 9.1 grows), plus the **client interface documentation**.
10. **Library: SDK source**, `sdk/wm/wm_client.{h,c}`, compiled into each
    program like `fortuna_client.c` (not in the kernel ABI).
11. **Hung client: disconnect.** The WM never blocks sending to a client. If
    a client's `.in` stays full for more than **2 s**, the WM treats it as
    hung: destroys its windows, frees its slots and closes its queues (the
    client then sees `POLLHUP`, and its library calls fail with
    `ECONNRESET`).
12. **After kshell:** the mode switch empties the card's window table, image
    slots and font slots 8–15. On the info event (mode = terminal), the WM
    goes back to GUI mode and **recreates every window** (same ids, geometry,
    stacking, focus, zones, frames), then sends each client **`LOST`**: the
    client re-uploads its images and fonts into its same slots (still owned).
    The card's Exposes on create make clients redraw. The WM keeps no image
    copies.
13. **Docs:** `doc/wm.md` is the client interface (protocol tables, library
    API, lifecycle, corner cases); `sdk/README.md` gets a short "GUI programs"
    section pointing to it. Design notes go in `.claude/modules/apps/gui.md`.
14. **Mouse motion is merged** when a client falls behind (added after the
    interview, 2026-12-07), as X11 compresses motion. Why: motion at ~100
    events/s would fill a busy client's `.in` in under a second, and the
    2 s hung rule would then disconnect a client that is only busy (e.g.
    loading a file). With merging, only keys, clicks, Exposes and WM events
    can fill the queue.
15. **Added after the interview (2026-12-07), Andre's picks:**
    - **Pointer grab on press**, as X11's implicit grab: from a mouse press
      in a window's client part until every button is released, all mouse
      events go to that window, in its client coordinates. Why: otherwise a
      drag (scrollbar, selection) breaks when the pointer leaves the window.
    - **Popups:** a popup bit in WINDOW_CREATE (the card's popup: no frame,
      above normal windows, raised but never focused) and a POPUP_OUTSIDE
      event. Why: 9.2's menus, dropdowns and tooltips.
    - **WM escape keys,** never forwarded: Ctrl+Alt+Backspace quits the WM
      (back to the terminal), Ctrl+Alt+W disconnects the focused window's
      client. Why: the safety net for a stuck app and for "trust in batches".
    - **LIST** request and **`wm list`**: the WM's clients and windows,
      printed. Why: transparency; board tests check cleanup with it.
    - Clipboard: not in 9.0.3; noted on 9.2's task.

## Behavior (Claude's choices, from the planning session)

### Batches: how drawing stays whole

- A client's drawing is a **batch**: whole `fc_*` commands for one window,
  any size up to **256 KB** (provisional cap, `EMSGSIZE` above; 640×480 at
  4 bpp raw pixels is 150 KB). The library sends it as one `DRAW` message, or
  as a first message carrying the **total length** plus continuation
  messages.
- The WM **assembles** each client's batch in a PSRAM buffer, then writes
  `fc_set_target(window, 0)` + the batch to the gpu fd in **one `write()`**.
  9.0.1 makes each write whole, so kshell's mode switch never cuts a
  command, and no other client's bytes land inside it.
- The WM receives other clients' messages while one batch is being
  assembled (one assembly buffer per client). A batch left incomplete (the
  client died, was disconnected, or sent a non-continuation message
  mid-batch) is **discarded whole**: the card never gets a partial command.
- The WM doesn't parse batch contents. Window opcodes or a mode switch inside
  a batch would reach the card: trust-based (see Left open).

### Messages (`sdk/wm/wm_proto.h`, shared by the library and the WM)

Layouts below are the plan's; the developer may adjust field order and sizes
while keeping the meaning, and records the final tables in `doc/wm.md`.
`req` is a 16-bit request number chosen by the library and echoed in the
reply, so replies can be told apart from events. All requests that create or
allocate something get a reply. The others are asynchronous; a failure comes
back as an `ERROR` event (like X11's errors).

On `/wm` (any client):

| Type | Message | Fields |
|---|---|---|
| 0x01 | HELLO | protocol version (u8), pid (u32) |

Client → WM, on `/wm.<pid>.out`:

| Type | Message | Fields | Reply |
|---|---|---|---|
| 0x10 | WINDOW_CREATE | req, x, y (i16; -32768 = WM places), client width, height (u16; 0,0 = default), background (u8, 255 none), flags (bit 0 motion events, bit 1 popup), title (UTF-8, up to 63 bytes) | REPLY: window id |
| 0x11 | WINDOW_DESTROY | window | — |
| 0x12 | WINDOW_CONFIGURE | window, x, y, client w, h (the WM decides; a GEOMETRY follows if the geometry changed) | — |
| 0x13 | WINDOW_TITLE | window, title | — |
| 0x14 | WINDOW_MOTION | window, on (u8) | — |
| 0x18 | DRAW | flags (bit 0: more follows), window, [first message only: total length u32], fc bytes | — |
| 0x20 | IMAGE_ALLOC | req | REPLY: slot (0–1023) |
| 0x21 | IMAGE_FREE | slot | — |
| 0x22 | FONT_ALLOC | req | REPLY: slot (8–15) |
| 0x23 | FONT_FREE | slot | — |
| 0x24 | UPLOAD | req (first message), flags (bit 0: more follows), slot, [first: total length u32], file bytes (FVB or FVF by slot kind) | REPLY: status |
| 0x30 | SYNC | req | REPLY, sent once everything before it reached the card and a card echo came back |
| 0x31 | LIST | req | LIST_CLIENT and LIST_WINDOW messages, then REPLY (value = number of items) |

WM → client, on `/wm.<pid>.in` (messages ≤ 64 bytes):

| Type | Message | Fields |
|---|---|---|
| 0x80 | WELCOME | protocol version, screen width, height, max windows (from the card's info) |
| 0x81 | REPLY | req, status (i16: 0 or an errno), value (u16: window id, slot) |
| 0x82 | ERROR | errno (i16), the failed message's type, its window/slot |
| 0x90 | CARD_EVENT | the card's event bytes, unchanged (keyboard, mouse button, mouse motion, Expose; client part) |
| 0x91 | GEOMETRY | window, client part's x, y on screen (i16), width, height: sent after create, and on every move or resize (popups are placed in screen coordinates, so a client needs its windows' positions) |
| 0x92 | FOCUS | window, in (u8: 1 gained, 0 lost) |
| 0x93 | CLOSE_REQUESTED | window |
| 0x94 | LOST | (none): images and fonts are gone, re-upload them |
| 0x95 | POPUP_OUTSIDE | popup window: a mouse press landed outside this client's popups (the press is not forwarded: clicking away from a menu only closes it) |
| 0x96 | LIST_CLIENT | pid, windows, image slots, font slots, `.in` fill, merged motions, dropped messages |
| 0x97 | LIST_WINDOW | window, owner pid, x, y, w, h, flags (popup, focused, motion), title (up to 40 bytes) |

- UPLOAD: the WM checks that the client owns the slot, assembles the file
  like a batch, sends an info query (`fc_info`) and waits for the answer
  (≤ 200 ms). If the largest free block is too small, it replies `ENOMEM`;
  otherwise it writes the card's upload command (0x10/0x11 + slot + size +
  file) in one `write()` and replies 0. If the slot is not empty, the WM
  first sends the delete (0x12/0x13).
- IMAGE_FREE/FONT_FREE and cleanup send the card's delete (0x12/0x13).
- Ownership failures (another client's window or slot, unknown id) → ERROR
  `EPERM`/`EINVAL`, nothing sent to the card.

### Library (`sdk/wm/wm_client.h`)

The shape is decided; the developer may adjust names and asks Andre before
changing the shape. One connection per process; not thread-safe (documented).

```c
int  wm_connect(void);     // 0, or -1/errno: ENOENT (no WM), EPROTO (version),
                           // EISCONN (already connected), ETIMEDOUT (1 s)
void wm_disconnect(void);  // closes and unlinks its queues; the WM cleans up
int  wm_fd(void);          // the .in queue, for poll() (POLLIN, POLLHUP)
const wm_info *wm_screen(void);   // from WELCOME

int  wm_window_create(const wm_window_spec *spec);  // window id, or -1/errno
int  wm_window_destroy(int win);
int  wm_window_configure(int win, int x, int y, int w, int h);
int  wm_window_title(int win, const char *title);
int  wm_window_motion(int win, bool on);

int  wm_draw(int win, const void *fc_bytes, size_t n);  // whole fc_* commands
int  wm_image_alloc(void);           // slot, or -1/errno (ENOSPC)
int  wm_image_free(int slot);
int  wm_font_alloc(void);
int  wm_font_free(int slot);
int  wm_upload(int slot, const void *file, size_t n);   // waits for the reply
int  wm_sync(void);                  // waits until the card has it all
// The WM's clients and windows (for `wm list` and tests); the arrays are
// filled up to their size, the return is the full counts, or -1/errno.
int  wm_list(wm_client_info *c, int nc, int *clients,
             wm_window_info *w, int nw, int *windows);

// The next event: 1 one event, 0 timeout (timeout_ms; -1 waits forever),
// -1/errno (ECONNRESET: the WM is gone or dropped us).
int  wm_event_next(wm_event *ev, int timeout_ms);
```

- `wm_event` is a tagged union: the WM events above, and for CARD_EVENT the
  card's event parsed with `fc_parser_feed` (an `FcEvent`).
- Calls that wait for a REPLY keep the events that arrive meanwhile in a
  small local FIFO (e.g. 32 events), which `wm_event_next` returns first.
- Sending blocks when `.out` is full: natural backpressure when a client
  draws faster than the link.
- Queue sizes: `.out` 16 × 8 KB (128 KB PSRAM per client), `.in` 64 × 64 B.
  The client creates both with `O_CREAT | O_EXCL` (a leftover with that name
  means a stale process: `EEXIST`) and unlinks the names once the WELCOME
  came (the queues live on while held, decision 6.3).
- `ace.mk` / `ace-program.cmake`: an `ACE_WM_CLIENT` variable (sources
  `wm_client.c`, `wm_proto.c`) a program adds, like `ACE_FORTUNA_CLIENT`;
  `-I $(ACE_SDK)/wm`.

### Minimal WM (`programs/wm`)

- Start: `wm` from sh (in the background: `wm &`). Opens
  `ace_gpu_open(ACE_GPU_EVENTS)`: `EBUSY` means another WM or a graphics
  program holds the card (the error names it). Creates `/wm` with
  `O_CREAT | O_EXCL` (exists: another WM, exit 1). Switches the card to GUI
  mode, sets the root background (a desktop color), info query for the
  screen size and max windows.
- Main loop: one `poll()` over the gpu events fd, `/wm`, every client's
  `.out` (`POLLIN`, `POLLHUP`), and the `.in` of clients waiting for room.
  The timeout is the nearest hung-client deadline. One message per ready
  client per round (fairness).
- HELLO: the WM opens the client's queues without `O_CREAT` (gone: the
  client already died; ignore) and always answers WELCOME with its own
  version. On a version mismatch it then closes the queues, and the
  library returns `EPROTO`.
- Windows: created with the card's placement (`-32768`) unless the client
  gave x, y. Frame: insets for a 1-px border plus a title bar of one font
  line (title text, a close box drawn as a small square = zone action
  0x80 + 0, button 0). One zone set for the title bar (move) and the edges
  and corners (resize). Close-box release inside → CLOSE_REQUESTED.
  Configured (a move by drag, or the card's placement) → the WM stores the
  geometry and sends GEOMETRY if it changed. Resize requested → accept as is: configure, then GEOMETRY.
  Focus changed → FOCUS lost/gained to the owners, and redraw both title bars
  (focused vs unfocused color).
- The WM keeps, per window: id, owner, geometry, title, motion flag; per
  client: pid, queues, windows, image and font slots, assembly buffer,
  full-since time. Ids: windows are handed out without immediate reuse (the
  card's advice: a counter over 1–65535, skipping ids in use); slots: the
  lowest free.
- **Motion merging** (decision 14). A message already in a queue can't be
  changed, so the WM merges *before* sending. When a client's `.in` holds
  48 or more of its 64 messages (`mq_getattr`'s `curmsgs`; provisional
  threshold), a mouse-motion event isn't sent. The WM keeps it as the
  client's **held motion**, one per client, which a newer motion replaces:
  newest window, part, position and buttons, with the **relative X/Y
  summed** so a program that follows the mouse's own movement (a game)
  loses no distance. A motion for another window replaces it too (the
  pointer left the old one). The held motion is sent as soon as the queue
  is back under the threshold, and **always before** any other event for
  that client, so order is kept (a click never overtakes the move that led
  to it). Merging is counted and shown by `wm -v`. The hung-client timer
  only starts when the queue is completely full, which with merging means
  non-motion events piled up.
- Cleanup (client gone, disconnected or WM exit): destroy its windows, delete
  its slots, discard its batch, close its queues. The WM runs until killed
  (no quit request in 9.0.3); when it ends, the gpu fd's last
  close puts the card back in terminal mode (9.0.1) and the clients see
  `POLLHUP`.
- **Pointer grab** (decision 15). A mouse press in the client part of
  window W starts a grab, which ends when no button is held (from the
  button bitmask in motion events, and from the releases). While it lasts,
  mouse button and motion events, wherever the pointer is (another window,
  a frame, the root), go to W's owner, converted to W's client
  coordinates: the event's part coordinates + that part's screen origin
  − W's client origin (the WM knows every window's geometry and insets).
  The card only sends motion for windows with motion events on, so if W
  has motion on, the WM turns it on (0x96) for every window for the grab
  and back off at its end. W destroyed during the grab: the grab ends.
  Presses on frames (move/resize zones) never start a grab: the card
  handles drags there itself.
- **Popups:** created with the card's popup flag (no insets, no frame, no
  zone set). A press anywhere outside the client's open popups while it has
  any → POPUP_OUTSIDE to the owner, one per open popup, and the press is
  not forwarded. Keys still go to the focused (normal) window: a menu reads
  its keys through its parent's window. Destroying the popup is the
  client's job.
- **Escape keys** (decision 15), checked on key presses before forwarding;
  the press and its release are both kept: Ctrl+Alt+Backspace (HID 0x2A)
  → the WM cleans up every client and exits (the card returns to terminal
  mode on the last gpu close); Ctrl+Alt+W → disconnect the client that owns
  the focused window (logged as "client <pid> closed by Ctrl+Alt+W").
- **`wm list`**: the `wm` program with the argument `list` connects as a
  client, sends LIST, prints one line per client and per window (its own
  connection marked) and exits. LIST answers in many small messages because
  `.in` messages are 64 bytes.
- kshell: the info event with mode = terminal → decision 12 (recreate, then
  LOST to every client).
- Logging (stderr, one line each): connects, disconnects and why, dropped or
  refused messages (with the client's pid and the message type), hung
  clients, card errors (`FC_EV_ERROR` count). `wm -v` also logs every
  message in readable form (transparency).
- Code split (parsimony): `wm.c` (loop, card), `wm_clients.c` (connections,
  assembly, cleanup), `wm_windows.c` (window table, frames, ids, slots).
  Plain-C parts (id/slot allocation, batch assembly, message pack/unpack)
  go in files with no syscalls, so they can be host-tested.

## Steps

1. Kernel: `POLLHUP` on message queues (`file_mq.c`'s `mq_poll` from the
   holder count; `ipc_mq_release` nudges pollers). `mqtest` checks: a
   two-process queue has no `POLLHUP`; after the other side closes or is
   killed, `POLLHUP` within 100 ms; `poll` woken by it. Update `ipc.md` and
   `files.md` ("Waiting on several files").
2. `sdk/wm/wm_proto.{h,c}` (message layouts, pack/unpack) with host tests.
   Find how `make test` collects host tests (`kernel/*/test/`) and add these
   the same way; if that needs a new mechanism, ask Andre.
3. `sdk/wm/wm_client.{h,c}`; the SDK make and CMake variables.
4. `programs/wm`: connection handling and cleanup, then windows and frames,
   batches, slots and uploads, SYNC, hung clients, kshell recovery. Register
   in `rom.cmake`.
5. `programs/tests/wmtest` (board checks, one per line like `mqtest`) and
   `programs/tests/wmdemo` (by eye); `test/board/wm.t` (`needs card`);
   register them.
6. Docs: `doc/wm.md` (Andre asked for it: the client interface),
   `sdk/README.md` pointer, `.claude/modules/apps/gui.md` (the design: the
   decisions above, the WM's state, open questions), `design.md` module index
   (`wm`, the SDK's `wm` library), `.claude/COVERAGE.md` for `wm.t`.

## Tests

Host: message pack/unpack round trips and bad lengths; batch assembly (one
message, several continuations, an over-cap total → refused, a
non-continuation mid-batch → the batch discarded); id allocation (no
immediate reuse, wraps, skips ids in use); slot allocation (lowest free,
full → ENOSPC, freed slots come back); motion merging (the merge rule is
plain C with the queue fill passed in: under the threshold every motion is
sent; at it, motions are held and replaced, relative X/Y summed, a motion
for another window replaces the held one; the held motion goes out before
the next non-motion event and when room returns). The board battery has no
mouse, so merging is checked on the host and by hand. Pointer grab (plain
C, events in and routed events out): a press starts it, motion over another
window and the root reaches the grab window in its client coordinates
(frame and root origins, insets), release with no buttons held ends it,
destroying the window ends it, a frame press starts none. Escape keys: the
two combinations are kept (press and release), the same keys without
Ctrl+Alt are forwarded.

Board, `wmtest` with `wm` running (card needed):
- no WM: `wm_connect` → `ENOENT`. A second `wm` refuses to start.
- connect → WELCOME with the screen size; a second `wm_connect` → `EISCONN`.
- window create → id; GEOMETRY/Expose events for it arrive; destroy.
- draw: 200 small batches, then `wm_sync` returns; a 150 KB batch (raw
  pixels, chunked by the library) then `wm_sync`; over 256 KB → `EMSGSIZE`.
- two `wmtest child` processes each draw 200 batches into their own windows
  at once: both syncs return, and the WM logged no card error.
- ownership: draw on another client's window → ERROR `EPERM`, and a sync
  after it still works; free or upload to another client's slot → `EPERM`.
- slots: allocate all 8 font slots; another client gets `ENOSPC`; kill the
  first, and the second now gets them (cleanup freed them).
- upload: an image to an owned slot → 0; draw it; free it.
- client killed mid-batch (`wmtest half`: sends the first message of a big
  batch, then exits): the WM discards it, another client's sync works.
- client death: kill a client with 2 windows and a slot; `wm list` before
  shows them, after shows neither (and the WM logs "client <pid> gone").
- `wm list`: a client with a window titled "abc" is listed with its pid,
  geometry and title.
- popups: create a popup → GEOMETRY, no frame (its geometry is the client
  part's); a popup with motion and keys: keys still go to the focused
  normal window.
- hung client (`wmtest hang`: creates a window, sends 100 SYNCs without
  reading): disconnected within ~3 s, then its `wm_event_next` →
  `ECONNRESET`.
- pointer grab, popup outside clicks and escape keys need a real mouse and
  keyboard: host tests (below) and by hand.
- WM killed: a connected client's `wm_event_next` → `ECONNRESET`; the card
  is back in terminal mode (sh's prompt seen).

By hand (Andre, `wmdemo`): two windows, click to focus (title colors
change), keys and mouse shown in the focused window, drag and resize by the
frame, the close box ends `wmdemo`'s window; enter kshell and `exit`: the
windows come back and redraw, and `wmdemo` re-uploads its image after LOST.
Pointer grab: in `wmdemo`, press in a window, drag out over another window
and the desktop, release: the window shows the motion all the way and the
release. Popups: `wmdemo` opens a menu popup on right-click; clicking
outside closes it without clicking what's under it. Escape keys: Ctrl+Alt+W
closes `wmdemo`'s windows; Ctrl+Alt+Backspace returns to sh.
Motion merging: `wmdemo slow` turns motion on and sleeps 5 s between event
reads. Waving the mouse over it for 10 s doesn't disconnect it, and
`wm -v` shows merged motions. A click during the sleep still arrives after
the move that led to it.

## Left open (record in OPEN_QUESTIONS when developed)

- **Trust in batches:** the WM doesn't parse drawing bytes, so a client can
  draw on other windows (by its own `set_target`), switch modes or send
  window commands. A validating parser in the WM could come later (needs the
  command lengths, i.e. a command parser in `fortuna_client`).
- **Expose vs full queues:** the hung-client rule disconnects rather than
  drops, so Exposes aren't lost at the client. 9.0.1's kernel event ring
  still drops the oldest events when full (its own open question).
- Provisional numbers: batch cap 256 KB, `.out` 16 × 8 KB, `.in` 64 × 64 B,
  hung timeout 2 s, motion merge threshold 48 of 64, ~15 clients (32 queues
  in the system).
- Lua clients: bindings later (5.2); `string.pack` can speak the protocol
  meanwhile.
- Who starts the WM at boot, launching apps, Alt+Tab, desktop: 9.1 / 9.6.
