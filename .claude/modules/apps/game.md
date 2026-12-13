# Game library (`sdk/game/`, task 9.17)

A thin C layer over the graphics card's protocol for games: drawing calls map one-to-one to card commands, and the library puts the 320x240 game in a window (through the WM) or full screen (the card itself), and runs the loop, input and image slots. Behavior and API: `doc/game/` (written by DEVELOP, starting with 9.17a). See [gui.md](gui.md) for the WM it talks to in a window.

- A static library compiled into each program (`ACE_GAME`), like `sdk/ui`; not a shared `.so`, not in the kernel ABI.
- Keep the Code map below current when a task adds or splits files (DEVELOP adds its files to the map).

## Code map

Created by 9.17a.

## Decisions

- **2026-12-13, Game library (9.17).** A library for games, `sdk/game/`, `game.h`, prefix `game_`, static like `sdk/ui` (opt-in `ACE_GAME`), on `sdk/wm` in a window (not `sdk/ui`: no widgets in game windows). Andre's choices:
  - **Commands, not pixels.** The SPI link carries ~150 KB/s (1.2 MHz), ~2.5 KB per frame at 60 fps, so nothing is drawn on the ESP32: the API is the card protocol with the window handled for you. Drawing calls map one-to-one to card opcodes (`game_clear/pixel/line/rect/circle/poly/text/image/image_ex/scroll`); images are card slots (a sprite sheet is `game_image_ex` with a sub-region); no SDL textures, renderer or surfaces. Not an SDL-compatible subset (RGBA, lockable textures and scaling would be half-supported).
  - **Always 320x240.** Full screen sets the card to 320x240 with a double buffer (mode 0x22); in a window, a fixed 320x240 client part (`WM_WINDOW_FIXED`, 1:1, a quarter of the desktop). No 640x480 mode.
  - **Full screen: the WM hands the card over** (an exception to DECISIONS "Window-manager IPC (9.0.3)", only the WM opens the card). The game asks the WM (new request), the WM gives up the card's events fd and stops drawing, the game opens its own gpu fd and switches mode; when the game leaves full screen, exits or dies, the WM takes the card back, switches to GUI mode and recreates the windows (the kshell path: clients get `LOST`). Other clients freeze meanwhile (drawing dropped, no events). A mode switch empties every image slot (card `protocol.md`, Upload), so the library keeps each image's bytes in PSRAM and re-uploads them after a switch or `LOST`. Escape hatch: the library handles Ctrl+Alt+Backspace in full screen (leave and exit); a hung game is killed from the UART `sh` or kshell.
  - **Ctrl+Enter** toggles window/full screen by default; a game can turn it off (`game_set_toggle(false)`) or ask in code (`game_fullscreen(bool)`).
  - **60 fps target** (the default): a fixed-step update (`game_run`), drawing may skip frames; `game_ticks()` in ms; full screen paces on the swap.
  - **Input:** an event queue (key down/up with HID codes, mouse) plus key state (`game_key_down`); focus loss releases held keys. No dirty-rectangle tracking in a window: the game redraws what changed.
  - **Card changes** asked for (Andre will paste the prompt into a card session; protocol 5): a per-window back buffer and swap, a "frame shown" event after a swap, scroll (0x2E) in GUI mode, plus frame-budget measurements. The windowed core doesn't wait: it is built single-buffered on today's protocol, and 9.17f adopts the card features.
  - **Lua:** a LÖVE-style binding `game.so` (`game.load/update(dt)/draw`, `game.graphics.*`, `game.keyboard.isDown`; not named `love`: a subset) and a runner `/sys/game main.lua` (9.17g).
  - **Docs:** a fourth top-level part `doc/game/` (game developer), beside user, developer and internals.
  - **Out:** tile maps and collision helpers (later if games need them), audio (after milestone 11), custom fonts (built-in font slots 0-7 only at first).
  - Subtasks: a windowed core (`game-core.md`), b tutorial, c full-screen smoke test, d WM handover, e full-screen backend + Ctrl+Enter, f card features, g Lua binding; plans for b-g are written when they come up (c and f depend on the card's answers).

## Open

- The real frame budget (card clear time, blits per frame at 60 fps): the card session's measurements and 9.17c.
