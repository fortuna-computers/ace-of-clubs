# CHIP-8 emulator (`chip8`)

Task 14.27. CHIP-8, SUPER-CHIP and XO-CHIP, written by us, as the window program
`/sys/wm/chip8` on the game library ([game.md](game.md)), with ROMs in `/sys/chip8/`.
Behavior: `doc/user/apps/gui/chip8.md` (written by 14.27c, finished by 14.27d).

## Code map

Created by 14.27b; 14.27c and d add their files. ROMs: `programs/chip8/` (14.27a, `SOURCES.md`).

- `programs/wm/chip8/chip8_cpu.h/.c`: the core, pure C (`ch8` state, `ch8_init/load/set_keys/step/frame`, quirk bits). The screen is always stored 128x64 with lores drawn as 2x2 blocks.
- `programs/wm/chip8/chip8.c` (14.27c): options, ROM loading, `-t` headless mode, the `game_run` callbacks (keys, buzzer, status line). Built with `program_uses_chip8 game` in `kernel/main/rom.cmake`.
- `programs/wm/chip8/chip8_screen.h/.c`: pure screen diff (`ch8s_layout_for`, `ch8s_diff` over the last two frames, rectangles by callback; `ch8s_persist`, 18.10.2: the shown screen is the OR of this and the previous frame). `chip8_keys.h/.c`: HID code to keypad key.
- `programs/wm/chip8/chip8_index.h/.c` (14.27d): the folder index `chip8.txt` parser, quirk-list parser, folder scan (pure, `test_chip8_index`). `chip8_pick.h/.c`: the ROM list (state, drawing with `game_text`, keys); `chip8.c` `configure()` merges command line, index line and extension.
- `programs/wm/chip8/test/test_chip8_screen.c`: host test of both (`test_chip8_screen`); board test `test/board/chip8.t`.
- `programs/wm/chip8/test/test_chip8.c`: host test (`test_chip8` in `test/host.mk`); `test/snap/<rom>-<mode>.txt` are the test-suite screens (a missing one is written and the run fails: check it by eye).

## Decisions

- **2026-12-19, CHIP-8 emulator (14.27).** Andre's choices:
  - **Drawing: only what changed, as rectangles.** The front end keeps the last frame it
    drew, and after each 60 Hz frame sends one filled `game_rect` per horizontal run of
    changed pixels of one color. `game.h` is not changed. Why: the card has no scaled blit,
    a raw 320x160 frame (0x2B) is ~25 KB against a ~2.5 KB frame budget, and XOR sprites
    change few pixels; a full-screen change (clear, scroll) costs a few KB and may drop
    that frame to ~30 fps. Rejected: a `game_pixels` raw call in `game.h` (an interface
    change, and the pixels would still go pre-scaled, so bigger).
  - **Variant from a flag, default from the extension.** `-m chip8|schip|xochip`;
    without it `.ch8` → chip8, `.sc8` → schip, `.xo8` → xochip (another extension:
    chip8). Each mode sets its quirks and speed; `-q` and `-s` override. No ROM
    database. Why: no new dependency; the shipped ROMs carry the right extension.
    Rejected: the community chip-8-database (vendored JSON by SHA-1, license to check).
  - **ROMs shipped:** 5 classic games (no license, shared for decades as public domain; a
    README says where they come from), 5 modern homebrew games with clear licenses
    (CHIP-8, SUPER-CHIP and XO-CHIP), and Timendus's chip8-test-suite, in
    `/sys/chip8/` (tests in `/sys/chip8/tests/`). Collected first (14.27a), then Andre
    gives an OK.
  - **Defaults sheet (Andre: ok):**
    1. C program `programs/wm/chip8/` → `/sys/wm/chip8`; a pure core (`chip8_cpu.c`:
       memory, registers, display planes, quirks, one step; no `game.h`) apart from the
       front end on the game library.
    2. `chip8 [-m MODE] [-s IPF] [-q QUIRKS] [ROM]`; with no ROM, a picker of
       `/sys/chip8/` drawn with `game_text` (arrows, Enter).
    3. Instructions per 60 Hz frame: chip8 15, schip 30, xochip 1000. Timers and the
       display step at 60 Hz on `game_run`'s fixed step.
    4. Quirk sets per mode as Timendus's quirks test expects: chip8 = COSMAC VIP,
       schip = SCHIP 1.1 "modern", xochip = Octo.
    5. Layout: chip8 mode 64x32 at x5 (320x160); schip and xochip modes lores at x4
       and hires at x2 (both 256x128, centered), so a resolution switch keeps the size;
       a status line (ROM, mode, IPF) at the bottom.
    6. Colors: off black, on white; XO-CHIP planes 2 and 3 in the card colors nearest
       Octo's defaults.
    7. Keypad by position (HID codes): 1 2 3 4 / Q W E R / A S D F / Z X C V =
       1 2 3 C / 4 5 6 D / 7 8 9 E / A 0 B F.
    8. Keys: Esc back to the picker (quits when the ROM came on the command line); F5
       reset; F6/F7 halve/double IPF; F8 pause; Ctrl+Enter full screen (the library's).
    9. Sound: the buzzer is a held square `game_sfx` at 440 Hz while ST > 0; XO-CHIP's
       pattern is approximated by one held square wave (OPEN_QUESTIONS "CHIP-8 (14.27)").
    10. Tests: host tests run the test-suite ROMs headless and compare the screen with
        ASCII snapshots; on the board `chip8.t` uses `-t FRAMES` (headless: run, print
        the screen as text, exit). Playing is a hand check.
    11. Start menu `[Emulators]` entry "CHIP-8" (the picker; gui.md "Start menu
        `[Emulators]`"); Files opens `.ch8 .sc8 .xo8` in chip8 (`open_util`).
  - **Subtasks:** a ROMs and licenses ([chip8-roms.md](../../plans/chip8-roms.md)), b the
    core ([chip8-core.md](../../plans/chip8-core.md)), c the front end
    ([chip8-front.md](../../plans/chip8-front.md)), d picker and integration
    ([chip8-picker.md](../../plans/chip8-picker.md)).
- **2026-12-20, Key help and flicker (18.10).** (Andre, planning interview.) F1 pauses the game and
  shows an overlay with the CHIP-8 keypad drawn over the PC keys. Flicker: the window is
  double-buffered and drawn once per 60 Hz frame; CHIP-8's own sprite flicker (erase and redraw) is
  softened by showing a pixel lit in this frame or the one before.

## Open

- See OPEN_QUESTIONS "CHIP-8 (14.27)".
