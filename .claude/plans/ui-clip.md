# Plan: task 9.2.13, clipboard

A text clipboard kept by the window manager, the library calls over it
(`wm_clip_*` in `sdk/wm`, `ui_clip_*` in `sdk/ui`), a `wm clip` command, and
cut/copy/paste in the text field and the text area (keys, a built-in
right-click menu, and an editing message programs can send from their own
Edit menu). **Needs 9.2.5 (text field, built) and 9.2.11 (text area: plan
`ui-area.md`; develop it first).** Read first: DECISIONS "Widget library
(9.2)", "Window-manager IPC (9.0.3)", "Clipboard (9.2.13)"; `doc/wm.md` "The
protocol"; `sdk/wm/wm_proto.h`; `sdk/wm/wm_client.c` (`send_chunks`,
`wait_reply`, `wm_upload`, `wm_theme_get`); `programs/wm/wm_clients.c`
(`send_bytes`, the backlog, the flush loop, WM_UPLOAD's batch);
`sdk/ui/ui_context.c` (`ui__menu_done`); `sdk/ui/ui_field.c`, `ui_area.c`.

## Decisions taken (Andre, 2026-12-07)

1. **WM → client: chunked over `.in`.** `.in` messages are 64 bytes; the
   text comes back as a stream of `CLIP_DATA` messages, then a REPLY. No new
   queue, no bigger `.in`.
2. **Limit 64 KB** (65536 bytes), kept in the WM (PSRAM). Bigger: `EFBIG`.
3. **API, two layers** (below): `wm_clip_set/get` (bytes plus a type byte;
   only type 0 = UTF-8 text is accepted now, others `EINVAL`), and
   `ui_clip_set_text/ui_clip_text` (text only). `ui_clip_text` returns `""`
   for an empty clipboard; NULL only on error. `n = 0` clears. The text
   outlives the program that copied it (no ownership). The WM refuses
   invalid UTF-8 for type 0 (`EILSEQ`). No change broadcast.
4. **Keys:** Ctrl+C / Ctrl+X / Ctrl+V and Ctrl+Ins / Shift+Del / Shift+Ins.
5. **Modes:** password field: copy and cut do nothing, paste works.
   Read-only area: copy works, cut and paste do nothing. Copy/cut with no
   selection: nothing (the clipboard is kept).
6. **Paste:** field: each line break (`\r\n`, `\n`, `\r`) becomes one space,
   other control characters (< 0x20, 0x7F) dropped. Area: `\r\n` and `\r`
   become `\n` (the `\r` dropping helper of 9.2.11, applied after turning a
   lone `\r` into `\n`), `\t` kept, other controls dropped. Past the max
   length: insert what fits, cut at a whole code point. A paste replaces
   the selection, is one `UI_CHANGED`, cursor after the pasted text.
7. **Right-click menu** in the field and the area: Cut / Copy / Paste /
   separator / Select All, through `ui_popup_menu`; Cut/Copy disabled with
   no selection (and in password mode), Cut/Paste disabled when read-only.
   Paste is not greyed when the clipboard is empty (no query when opening).
   A program that set its own `UI_CONTEXT` callback on the widget gets that
   instead (provisional, OPEN_QUESTIONS).
8. **`wm clip`:** `wm clip` prints the clipboard to stdout (no newline
   added); `wm clip set [WORDS...]` copies the words joined by spaces, or
   stdin when none; `wm clip clear`.
9. **Editing message:** `UI_MSG_EDIT` + `ui_widget_edit(w, cmd)` (Cut, Copy,
   Paste, Select All); keys and the built-in menu go through it. And
   `UI_MSG_MENU`: a picked popup-menu item goes to the widget's proc first;
   `UI_MENU` reaches the callbacks only when the proc returns 0.

Chosen while planning (Claude, small): message numbers and layouts below;
protocol version +1; one stream per client at a time (a second CLIP_GET while
one streams: `EBUSY`); the clipboard buffer is reference-counted so a
CLIP_SET during a stream doesn't change what that stream sends; a new
`ui_window_focused(win)` getter, so an Edit menu can find its target.

## Protocol (`sdk/wm/wm_proto.h`, `doc/wm.md` tables)

Bump `WM_PROTO_VERSION` by one (6, or 7 if 9.2.12 bumped it first).

| Type | Message | Fields | Answer |
|---|---|---|---|
| 0x34 | CLIP_SET (client→WM) | chunked as UPLOAD: flags, id = the type byte (u16, < 256), req, [first: total length (u32)], bytes | REPLY: status (0, EFBIG, EINVAL, EILSEQ) |
| 0x35 | CLIP_GET (client→WM) | req | CLIP_DATA × k, then REPLY: status 0, value = type |
| 0x9D | CLIP_DATA (WM→client) | req (u16), bytes to the message's end (≤ 61) | |

- CLIP_SET with total 0 clears (one message, no data). Check the total
  against 65536 on the **first** chunk (EFBIG at once, the rest discarded
  like any refused batch), then type, then UTF-8 on the whole.
- The clipboard is replaced only when the whole batch arrived and passed.
- An empty clipboard: CLIP_GET gets only the REPLY (type 0).
- `wm_msg_name` learns the three names; `wm_pack/unpack` round-trip tests.

## WM side (`programs/wm/wm_clip.c`, new; declarations in `wm.h`)

- State: `clip_buf { refs; type; len; bytes[] }` (malloc, PSRAM),
  `wm_clip_now` (NULL = empty). Set: build a new buf, drop the old ref.
- Streaming never blocks the WM (it never waits on a client): each client
  gets `clip_out { buf *, offset, req }`. CLIP_GET takes a ref and starts
  it; the flush loop in `wm_clients.c`, when the client's backlog is empty,
  sends CLIP_DATA messages while `mq_send` succeeds, then the REPLY once
  `offset == len`, and drops the ref. A full `.in` leaves the rest for the
  next round; the existing hung rule applies (full for 2 s: disconnect).
  Other events to that client go through the backlog meanwhile: they may
  interleave with CLIP_DATA, which the client handles (below).
- Disconnect drops the stream's ref. A WM restart loses the clipboard;
  kshell (LOST) doesn't touch it.
- `wm list` / LIST unchanged. Log at debug level: set (type, len, pid) and
  get (pid, len).

## Client library (`sdk/wm/wm_client.{h,c}`)

```c
// Replace the WM's clipboard with n bytes of the given type (0: UTF-8
// text; the only one now). n 0 clears it. 0, or -1 and errno (EFBIG: over
// WM_CLIP_MAX = 65536; EINVAL: another type; EILSEQ: not UTF-8).
int wm_clip_set(uint8_t type, const void *data, size_t n);
// The clipboard: malloc'd, n bytes plus a NUL; the caller frees. Empty:
// a 1-byte buffer "" with *n 0 and *type 0. NULL and errno on error.
void *wm_clip_get(uint8_t *type, size_t *n);
```

- `wm_clip_set` = `send_chunks(WM_CLIP_SET, type, req, ...)` + `wait_reply`.
- `wm_clip_get`: send CLIP_GET, then a wait loop like `wait_reply` that also
  appends CLIP_DATA with the matching req into a growing buffer (cap 65536:
  more is a protocol error, `EPROTO`, logged) and queues other events as
  `wait_reply` does. Read `wait_reply` first: if it can take a hook for
  CLIP_DATA, extend it rather than copying the loop.

## `wm clip` (`programs/wm/wm.c`, beside `wm list`)

`wm clip` → `fwrite` the bytes; `wm clip set` → words joined by one space,
or stdin read to EOF (more than 65536 bytes: stop reading, error EFBIG);
`wm clip clear`. No WM: the usual connect error. Errors: `wm clip: <what>:
strerror`, exit 1. Update the usage line and the header comment.

## Widget library (`sdk/ui/`)

New `ui_clip.c`:
```c
// The window manager's clipboard as text (task 9.2.13).
int ui_clip_set_text(const char *utf8, size_t n);   // 0 or -1/errno
char *ui_clip_text(void);   // malloc'd UTF-8, "" when empty or not text; NULL/errno on error
```
Over the backend (`ui_backend.h` gains `clip_set`/`clip_get`;
`ui_backend_wm.c` calls `wm_clip_*`; the fake backend keeps a buffer and can
be told to fail). A non-text type reads as `""`.

`ui.h` additions:
```c
typedef enum { UI_EDIT_CUT, UI_EDIT_COPY, UI_EDIT_PASTE, UI_EDIT_SELECT_ALL } ui_edit_cmd;
UI_MSG_EDIT,   // ui_edit_cmd *: 1 done, 0 not applicable (no selection, read-only, password)
UI_MSG_MENU,   // int *: an item of a popup menu this widget opened was picked;
               // ui_default_proc emits UI_MENU (so procs that return 0 change nothing)
int ui_widget_edit(ui_widget *w, ui_edit_cmd cmd);  // sends UI_MSG_EDIT: 1, 0, or -1/errno
ui_widget *ui_window_focused(ui_window *win);       // the focused widget, NULL: none
```
- `ui__menu_done`: send `UI_MSG_MENU` to the widget instead of `ui_emit(UI_MENU)`
  directly; `ui_default_proc` handles `UI_MSG_MENU` by `ui_emit(UI_MENU)`.
  `UI_MENU_CLOSED` stays as it is. Update the popup-menu comment in `ui.h`.
- Field and area: one `edit_cmd(w, cmd)` each (cut = copy + delete
  selection; paste = `ui_clip_text`, filter (decision 6), replace the
  selection, one `UI_CHANGED`). A clipboard error: logged by the library
  (`ui__fail`), the widget unchanged, return -1.
- Keys (KEY_DOWN, before the plain-key cases): Ctrl+C, Ctrl+Ins → COPY;
  Ctrl+X, Shift+Del → CUT; Ctrl+V, Shift+Ins → PASTE (match the HID codes
  with exactly those mods; `UI_MSG_CHAR` must not then insert 'c'/'v').
  Shift+Del must not reach the plain Delete code.
- `UI_MSG_CONTEXT` in field and area: `if (ui_emit(w, UI_CONTEXT, arg) == 1)
  return 1;` else focus the widget, build the 5 items (ids 1-4 by command)
  with the disabled flags of decision 7, `ui_popup_menu` at the given point;
  `UI_MSG_MENU` with those ids → `edit_cmd`.
- Shared filtering and menu building go in `ui_clip.c` as `ui__clip_*`
  helpers (internal header), so field and area don't duplicate them.

## Steps

1. Protocol: types, chunk reuse for CLIP_SET, CLIP_DATA, version; tests in
   `sdk/wm/test/test_wm_proto.c`.
2. WM: `wm_clip.c`, wiring in `wm_clients.c` (request, flush loop,
   disconnect); host test `programs/wm/test/test_wm_clip.c` for the store
   (set/replace/clear, EFBIG/EINVAL/EILSEQ, refs kept across a replace).
3. `wm_clip_set/get` in `sdk/wm`; `wm clip` in `programs/wm/wm.c`.
4. `ui_clip.c`, backend hooks, fake backend; `UI_MSG_EDIT`, `UI_MSG_MENU`,
   `ui_widget_edit`, `ui_window_focused`.
5. Field, then area: keys, edit commands, context menu.
6. `uidemo`: an Edit menu (Cut/Copy/Paste/Select All) on the window acting
   on `ui_window_focused`; `uitest clip` mode (below).
7. Docs in the same commit: `doc/wm.md` (protocol rows, a short
   "Clipboard" section, `wm clip`), `ui.h` comments, Code maps: add
   `wm_clip.c` to `.claude/modules/apps/gui.md` and `ui_clip.c` to
   `.claude/modules/apps/ui.md` (new `ui_*.c`: touch `kernel/main/rom.cmake`
   to reconfigure). Delete this plan file.

## Tests

Host (`make test`), fake backend:
- Field: select "bc" in "abcd", Ctrl+C → clipboard "bc", text unchanged;
  Ctrl+X → "ad", one UI_CHANGED; Ctrl+V at the end → "adbc", cursor at end.
  Same with Ctrl+Ins / Shift+Del / Shift+Ins. Shift+Del with no selection
  does nothing (not a Delete).
- Copy with no selection: clipboard unchanged, returns 0.
- Paste replaces a selection. Paste of "a\r\nb\nc\rd\te\x01" into a field
  → "a b c de" (`\t` and 0x01 are controls: dropped). Into an area →
  "a\nb\nc\nd\te".
- Max length 5 bytes, text "abc", paste "dé" (é = 2 bytes) → "abcd" (é
  doesn't fit whole); paste "dé" into "ab" → "abdé" (5 bytes, fits).
- Password field: copy and cut return 0, clipboard unchanged; paste works.
- Read-only area: copy works; cut, paste return 0, text unchanged.
- Empty clipboard paste: nothing changes, no UI_CHANGED.
- Clipboard error (fake fails): paste returns -1, text unchanged, a logged line.
- Ctrl+C/V don't insert 'c'/'v' (no UI_MSG_CHAR insert).
- Context menu: right press on a field sends a MENU_POPUP with the 5 items
  and the right disabled flags (no selection: Cut/Copy disabled; read-only
  area: Cut/Paste disabled); the fake answering id 3 pastes. With a
  program `UI_CONTEXT` callback set: the callback runs, no built-in menu.
- `UI_MSG_MENU`: a program's `ui_popup_menu` on a plain widget still gets
  `UI_MENU` then `UI_MENU_CLOSED` (no regression of 9.2.9 tests).
- `ui_widget_edit` on a label: 0. `ui_window_focused`: NULL, then the field.
- WM store tests (step 2) and proto round trips (step 1).

Board (`test/board/wm.t`, run with `BOARD_TEST_ARGS="wm ui"`):
- `wm clip set hello world` then `wm clip` → `hello world`.
- `printf 'a\nb\n' | wm clip set` then `wm clip | wc -l` → 2.
- `wm clip clear` then `wm clip | wc -c` → 0.
- 64 KB round trip: a 65536-byte file (`yes 0123456789abcde | head -c 65536`
  or what sbase offers) → `wm clip set < f`, `wm clip | cmp - f` (or `wc -c`
  → 65536); 65537 bytes → error EFBIG, exit 1, clipboard unchanged.
- Invalid UTF-8 (`printf '\377'`) → EILSEQ.
- `uitest clip`: `ui_clip_set_text` of 3000 bytes, `ui_clip_text` back
  equal; empty after clear is `""`; prints `ok`. (Field keys can't be
  injected on the board: host tests cover them.)
- Manual (`uidemo`, Andre): Ctrl+C/V between a field and an area, between
  two programs, right-click menu, Edit menu, `wm clip` from `sh` after a
  copy in `uidemo`.

## Open

- Program `UI_CONTEXT` callback wins over the built-in menu (OPEN_QUESTIONS
  "Clipboard: context menu precedence").
- Other clipboard types (images, file lists): the type byte is reserved.
- Primary selection (X11 middle-click), change notifications, Paste greyed
  when empty: not built.
- Undo of a cut/paste: no undo in the widgets yet.
