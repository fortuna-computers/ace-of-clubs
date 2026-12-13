# 12.3b Screenshots: WM request, `screenshot`, `screenshot.py`

## Goal
Take a screenshot of the card's screen (or of the focused window) from the PC, for the
documentation: `kernel/tools/screenshot.py out.png` types `screenshot` into sh over the
UART, the window manager gets the picture from the card as FVB, `screenshot` prints it
as base64, and the script saves it twice: the FVB as received (for the Help app later) and a PNG
converted from it (for GitHub).

## Needs
**12.3a, the card change** (Andre pastes the prompt into a card session; summary in
`TASK_NOTES.md` 12.3). Don't start until the card project has it: check its
`doc/protocol.md` for the screenshot commands and that `client/fortuna_client.h` has
their builders and the chunk event. Then refresh the vendored client with
`sdk/fortuna_client/update.sh`.

## Decisions
`modules/apps/gui.md` "Screenshots (12.3)". Exact names to use here:
- WM request `WM_SHOT` (next free client-to-WM number after `WM_CLIP_GET`, 0x36 if free):
  one byte of what (0 = whole screen, 1 = focused window, frame included). The WM
  answers with `WM_SHOT_DATA` messages (the next free WM-to-client number), each carrying
  one card chunk unchanged, then a `REPLY` (0 = ok, or an errno: `ENOENT` no focused
  window, `ENOTSUP` the card lacks the command, `EBUSY` another shot is running).
  `WM_PROTO_VERSION` 7 → 8. Client side: `wm_shot(conn, what, callback, ctx)` in
  `wm_client.h`, calling `callback(ctx, bytes, len)` per chunk; returns 0 or the error.
- Copy the pattern of `CLIP_GET` (a stream of data messages, then a REPLY) in
  `wm_clients.c` and `wm_client.c`.
- Base64 markers: `-----BEGIN FVB-----` and `-----END FVB-----`, 76 characters per
  line (standard base64, `=` padding).

## Steps
1. **Vendored client:** run `sdk/fortuna_client/update.sh`, then build everything; fix
   only what the new client version needs (if the card's protocol version changed,
   update any check of it).
2. **WM** (`programs/wm/`):
   - Handle `WM_SHOT` in `wm_clients.c`. Whole screen: rectangle all zeros. Focused
     window: its frame rectangle (geometry in `wm_windows.c`). Send the card's start
     command, then ask for chunks one at a time. Forward each chunk event's FVB bytes as
     one `WM_SHOT_DATA` to the client. After the chunk flagged last, send `REPLY 0`.
   - One shot at a time (`EBUSY`). Other card events (keys, mouse) that arrive between
     chunks are handled as usual.
   - If the client goes away mid-shot, keep asking until the last chunk and drop the
     data, so the card's state stays clean.
   - Add the new files or functions to `gui.md`'s Code map (DEVELOP's doc exception).
3. **Program** `programs/screenshot/screenshot.c`:
   - Usage `screenshot [-w] [-d SECONDS] [-o FILE]`. `-w` asks for the focused window,
     `-d` sleeps first, `-o` writes the raw `.fvb` to FILE.
   - Without `-o`, it prints the BEGIN marker, base64 lines and the END marker to stdout.
   - Errors go to stderr with exit 1: no WM ("screenshot: needs the window manager"),
     and the WM's errno with `strerror`.
   - Built with `$(ACE_WM_CLIENT)` like the other WM clients.
4. **PC script** `kernel/tools/screenshot.py` (Python 3, standard library only, plus
   pyserial like the board runner; reuse `test/board/` code for opening the UART without
   resetting the board where you can, by importing it rather than copying it):
   - Usage `screenshot.py [-w] [-d N] [--port PORT] out.png`. Always writes two files:
     `out.png` and `out.fvb` (same name, the bytes exactly as the card sent them).
   - Types `screenshot [-w] [-d N]` into sh, reads up to the END marker (timeout 60 s),
     and decodes the base64.
   - Writes the FVB, decodes it (header, raw or RLE: the card's
     `doc/modules/images.md` § FVB) and writes an 8-bit palette PNG with `zlib` and
     `struct`.
   - Keeps the 16-color palette as a table in the script, copied from the card's
     `tools/fvb-convert/fortuna.pal`, with a comment naming that file.
   - Use the UART like the battery's runner does (echo check on the typed line).
5. **Host tests:**
   - `kernel/tools/test_screenshot.py`, run by `make test`: decodes a hand-made FVB
     (raw and RLE), writes the PNG, reads the PNG back with `zlib`, and checks the size,
     the palette and the pixels; also checks the base64 extraction from a sample
     transcript with noise around the markers.
   - The WM's chunk forwarding in a host test if it can be split out as plain C (like
     `wm_clip.c`); otherwise skip it.
   - `test_wm_proto.c`: pack and unpack `WM_SHOT` and `WM_SHOT_DATA`.
6. **Docs:** a `doc/` page for `screenshot` if 12.2c's folder exists by then (otherwise
   12.2c writes it); `screenshot.py` usage in `kernel/tools/` comments.

## Tests
- `make test` passes, with the new tests.
- By hand, on the board in the WM session (`TEST.lock` while using it): open `uidemo`,
  `screenshot.py /tmp/x.png`, then `screenshot.py -w /tmp/w.png` with uidemo focused.
  Check that each wrote a `.png` and a `.fvb`, and that `fvb-convert` from the card
  project reads the `.fvb` back if it has a decode mode. Check both PNGs against the monitor (size, colors, no pointer). Record it for COVERAGE
  "Checks by hand" in the commit message.
- Board battery: nothing new (it runs without the WM). Run `BOARD_TEST_ARGS="wm"` once,
  since the WM changed.

## Open
- Shots in terminal mode (the card leaves them out for now).
- Running the shots from board tests to compare GUI rendering: later, if wanted.
