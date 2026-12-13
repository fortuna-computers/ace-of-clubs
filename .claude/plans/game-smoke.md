# Plan: card protocol 5 smoke test (9.17c)

## Goal

Try the card's new game features from our side before anything is built on them: the vendored client library goes to protocol 6, and a test program drives graphics-mode double buffering with "frame shown" events, and a GUI-mode window with its own back buffer, swap and scroll, logging what comes back. Then **stop and report to Andre** (the "new firmware first" rule): d, e and f are built only after he has seen the numbers.

Prerequisite: the card on the bench runs protocol 5 or later. On 2026-12-13 the Pico could not be flashed (card repo `doc/STATUS.md`, "Pico not running"); if the info query says < 5, stop after step 2 and tell Andre.

## Decisions

Settled: `modules/apps/game.md`, DECISIONS "Game library: full screen, card features, Lua (9.17b-g)" (Smoke test first). Protocol: card `~/prj/fortuna-graphics-card/doc/protocol.md` (0x9B-0x9D, "Frame events", "Scroll in GUI mode"), figures in its `doc/performance.md`.

- Program `programs/tests/gamesmoke/gamesmoke.c`, in `/sys/tests`, run from sh with no WM (it opens the card itself with `ace_gpu_open(ACE_GPU_EVENTS)`, like `programs/tests/gfxdemo/`). Uses `fortuna_client` directly, not `sdk/game`.
- Output: one line per phase, `gamesmoke: <phase>: ...`, and a last line `gamesmoke: N passed, M failed` (board-test style), so a later `.t` file can run it. Exit 0 only if all passed.

## Steps

1. `sdk/fortuna_client/update.sh` (protocol 4 -> 6; `SOURCE` records the card commit). Build everything (`make`, `make test`). Check what changed in `fortuna_client.h` that our code uses (`git diff sdk/fortuna_client/`): event struct changes, new event types (11 frame shown, the double-click flag). Check the WM with protocol 6's move-zone double click: a left double click on a title bar now arrives as an `FC_EV_MOUSE_BUTTON` on the frame part (card `protocol.md`, "Double click"); confirm `mouse()` in `programs/wm/wm.c` ignores frame-part buttons it doesn't expect (or drop them there, logged at debug), and that a double click on a title bar does nothing bad (by hand). The kernel now trusts the card's SPI clock (`kernel/gfx/gfx.c:339` compares the versions): check the boot log shows the 1200 kHz clock.
2. gamesmoke phase `info`: protocol version, device capabilities bit 5 (double-buffered windows), free slot memory and largest block. Version < 5 or bit 5 clear: print why, exit 1.
3. Phase `full`: mode switch to double buffer 320x240 (`fc_mode_switch(FC_MODE_DOUBLE, FC_RESOLUTION_320X240)`), info query to confirm the mode; `fc_frame_events(0, true)`; 120 frames, each clear + 20 16x16 sprite sub-regions (upload one 32x16 FVB built in code, 2 frames) + `fc_swap`; read events while sending; record each `FC_EV_FRAME_SHOWN`'s VSync count. Checks: 120 frame events arrive (timeout 5 s); VSync counts increase; print the fps (frames / elapsed), the number of gaps > 1 VSync (missed VSyncs), the min/avg/max time from a swap's write to its frame event. Then frame events off, a second run of 60 swaps: no frame event arrives.
4. Phase `scroll`: graphics mode `fc_scroll(0, 1, 0)` 60 times, timed.
5. Phase `gui`: mode switch to GUI mode (the WM's resolution: the info query's current default, 640x480), create one window with a 320x240 client area at an even x (insets 0, `fc_create_window`-style calls as `programs/wm/wm_windows.c` uses), set target client, `fc_double_buffer(id, true)`: one Expose of the whole client area arrives (check its rectangle). Frame events on for the window; 120 frames of clear + 20 sprites + `fc_swap_window(id)`; same measurements as phase 3. Then move the window to an odd x and repeat 60 frames (expect slower swaps, still no missed frames at 20 sprites). Then `fc_scroll` into the back buffer 30 times + swap: no Expose arrives. Then a second window over half of the first, destroyed again: no Expose for the double-buffered client area (the card repaints it from the front buffer). `fc_double_buffer(id, false)`; destroy.
6. Phase `memory`: with the GUI window, check the info's free memory dropped by about 2 x 38400 bytes after 0x9B on, and came back after off.
7. Leave: close the fd (terminal mode comes back).
8. `programs/tests/gamesmoke` into the build (`kernel/main/rom.cmake`, like `program_sources_gfxdemo`).
9. Run it on the board (sh, no WM: `kernel/tools/kshell-drive.sh "/sys/tests/gamesmoke"`), copy the output into the commit message and into `modules/apps/game.md`'s Open (replace the fps line with the measured figures). Commit. **Then stop and report to Andre**: the figures, anything the card did differently from `protocol.md` (if so, write the card bug report as a prompt in the conversation).
10. TASKS.md: 9.17c done; delete this plan in the same commit. No `.t` file yet (the board battery has no card-free fallback for this; see Open).

## Tests

- The program is the test (steps 2-6). `make` and `make test` pass after the vendor update.
- By hand: title-bar double click under the WM after the update (step 1).

## Open

- Whether gamesmoke joins the board battery (`gfx.t` style, `% needs card`): decide with Andre after the report.
