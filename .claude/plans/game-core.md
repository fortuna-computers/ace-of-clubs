# Plan: game library, windowed core (9.17a)

## Goal

A first, working `sdk/game/`: a game opens a 320x240 window, draws with calls that map one-to-one to card commands, loads images into card slots, reads keys and the mouse, and runs a 60 fps fixed-step loop. Window only (full screen is 9.17c-e), single-buffered on today's card protocol (the card's per-window back buffer is 9.17f). Plus `gamedemo` (by hand), `gametest` (board), host tests, the new `doc/game/` part, and the module file's Code map.

## Decisions

Settled: `modules/apps/game.md`, DECISIONS "Game library (9.17)". What the code needs beyond it:

- Files (all `sdk/game/`): `game.h` (public API, the reference), `game_internal.h` (shared internals, one line per file), `game_backend.h` (the library's only contact with the outside: window, draw bytes, image slot alloc/upload/free, next event with a timeout, close; 9.17e adds a second backend for full screen), `game_backend_wm.c` (over `<wm_client.h>`), `game_main.c` (open/close, `game_run`, quit), `game_draw.c` (the frame's command buffer and the draw calls), `game_image.c` (images, the PSRAM copies, re-upload, FVB header), `game_input.c` (wm/card events to `game_event`, key state), `game_clock.c` (ticks, fixed-step math, fps count). Host tests in `sdk/game/test/` with a fake backend (as `sdk/ui/test/fake_backend.c`).
- Build: `ACE_GAME` = `sdk/game/game_*.c` + `ACE_WM_CLIENT`, in `sdk/ace.mk`, `sdk/ace-program.cmake` (next to `ACE_UI`, `sdk/ace-program.cmake:64`) and `kernel/main/rom.cmake` (`program_sources_gamedemo`, `program_sources_gametest`, like `kernel/main/rom.cmake:58`). The CMake glob is read at configure time.
- API (`game.h`), exact:

```c
#define GAME_W 320
#define GAME_H 240

// Open the game's window: connects to the WM, creates a fixed 320x240 window
// titled title (auto-placed, mouse motion on, background 0). 0, or -1 and errno
// (the WM's: ENOENT no WM...; EISCONN already open). flags: 0 (reserved; 9.17e adds GAME_FULLSCREEN).
int game_open(const char *title, unsigned flags);
void game_close(void);          // frees slots, destroys the window, disconnects

typedef enum { GAME_EV_KEY_DOWN = 1, GAME_EV_KEY_UP, GAME_EV_MOUSE_DOWN,
               GAME_EV_MOUSE_UP, GAME_EV_MOUSE_MOVE, GAME_EV_WHEEL,
               GAME_EV_EXPOSE, GAME_EV_FOCUS, GAME_EV_QUIT } game_event_type;
typedef struct {
    game_event_type type;
    uint8_t key;        // HID code (KEY_*)
    char ch[5];         // the key's character, UTF-8, "" for none (KEY_DOWN/UP)
    uint8_t mods;       // GAME_MOD_SHIFT 1, CTRL 2, ALT 4, SUPER 8 (the card's bits)
    int x, y;           // mouse, in game coordinates; EXPOSE: the area's corner
    int w, h;           // EXPOSE: the area's size
    int button;         // 0 left, 1 right, 2 middle; WHEEL: +1 up, -1 down
    bool focus;         // FOCUS: got (true) or lost (false)
} game_event;

typedef struct {
    void (*update)(void *user);                    // one fixed step (1/fps s)
    void (*draw)(void *user);                      // draw a frame; the library sends it after
    void (*event)(const game_event *ev, void *user); // NULL: QUIT ends the loop, the rest ignored
} game_callbacks;

int game_run(const game_callbacks *cb, void *user); // until game_quit or QUIT with no event cb; 0 or -1/errno (WM gone: EPIPE)
void game_quit(void);
void game_set_fps(int fps);     // 1-60, default 60; a value outside is ignored and logged
int game_fps(void);             // frames drawn in the last whole second
uint32_t game_ticks(void);      // ms since game_open (CLOCK_MONOTONIC)
bool game_key_down(uint8_t key); // held now

// Drawing: queued into the frame, sent after draw() (or by game_flush). Colors 0-15.
void game_clear(uint8_t color);
void game_pixel(int x, int y, uint8_t color);
void game_line(int x0, int y0, int x1, int y1, uint8_t color);
void game_rect(int x, int y, int w, int h, uint8_t color, bool filled);
void game_circle(int x, int y, int r, uint8_t color, bool filled);
void game_poly(const int *xy, int n, uint8_t color, bool filled); // n points, xy pairs
void game_text(int x, int y, int font, uint8_t fg, uint8_t bg, const char *s); // bg GAME_TRANSPARENT 255
void game_image(int x, int y, int img);
#define GAME_FLIP_H 1
#define GAME_FLIP_V 2
#define GAME_ROT_90 4      // ROT_180 8, ROT_270 12 (the card's bits 2-3)
void game_image_ex(int x, int y, int img, int sx, int sy, int sw, int sh, unsigned flags); // sw or sh 0: whole image
int game_scroll(int dx, int dy, uint8_t color); // window: -1/ENOTSUP until the card scrolls in GUI mode (9.17f)
int game_flush(void);           // send what is queued now (0, or -1/errno)

// Images: FVB files (the card's format) in card slots; the library keeps a copy
// and uploads it again after LOST. The handle is the library's own number
// (from 1), not the card slot: the slot behind it changes in full screen (9.17e).
int game_image_load(const char *path);          // handle, or -1/errno (ENOENT, EINVAL bad FVB header, ENOSPC, ENOMEM)
int game_image_upload(const void *fvb, size_t n); // same, from memory (copied)
int game_image_size(int img, int *w, int *h);   // from the FVB header; -1/EBADF unknown handle
void game_image_free(int img);
```

- Drawing outside draw(): allowed (queued, sent by game_flush or the next frame). Draw calls clip nothing themselves (the card clips); coordinates are passed as `int16_t`.
- The frame buffer is a growing PSRAM byte buffer; past `WM_BATCH_MAX` (`sdk/wm/wm_proto.h:31`, 256 KB) it is flushed mid-frame. `wm_draw` blocks while the WM is behind: that is the window's only back-pressure.
- Loop (`game_clock.c`, pure, host-tested): step = 1e6/fps µs; each iteration adds elapsed time to an accumulator, runs `update` while it holds a step, at most 4 steps (the rest dropped: no spiral of death), then `draw` + send if at least one step ran, then waits for events until the next step is due (`wm_event_next(ev, timeout)`, `sdk/wm/wm_client.h:228`). Events are delivered between steps, before update.
- Input: the card sends no key repeat outside terminal mode (card `doc/modules/input.md`, "Key repeat"), so one DOWN/UP per key. Key state is a 256-bit set; on focus loss every held key gets a KEY_UP event and is cleared. Close box (`WM_EV_CLOSE_REQUESTED`) is `GAME_EV_QUIT`. `WM_EV_LOST`: re-upload every image (same slots; handles map to slots in `game_image.c`, the draw calls write the slot), then an EXPOSE of the whole area. Card Expose events pass through as `GAME_EV_EXPOSE` (games that clear every frame can ignore them).
- Logging: library errors to stderr with `game:` and what failed (e.g. `game: image /sd/x.fvb: bad FVB header`).

## Steps

1. `sdk/game/` files as above; `ACE_GAME` in the three build files.
2. Host tests (`sdk/game/test/test_game.c` + `fake_backend.c`, wired into `make test` like `kernel/Makefile:292`): clock math, event translation and key state, the command buffer (bytes equal `fc_*`'s), images and re-upload on LOST.
3. `programs/tests/gamedemo/` (by hand): a sprite built in code (a 16x16 FVB, 4 frames), N bouncing sprites (`gamedemo [-n N]`, default 20), drawn with `game_image_ex` sub-regions and flips; arrows move a player sprite; the fps in a corner (`game_fps`); Esc or the close box quits.
4. `programs/tests/gametest/` (board, prints `gametest: N passed, M failed`): starts `/sys/wm` itself like `uitest` (`test/board/ui.t`); checks game_open (window 320x240, fixed, in `wm_list`), a frame of each draw call accepted (no WM_EV_ERROR), image upload/size/free, slot freed after game_close, `game_run` with fps 60 for 2 s: `game_fps()` > 0 and update called 120 ± 10 times, game_quit ends it; game_scroll gives ENOTSUP.
5. `test/board/game.t` running gametest (`% needs card`, like `ui.t`); add it to `test/board/README.md`'s table and `.claude/COVERAGE.md`.
6. Docs (new part): `doc/game/README.md` (what the part covers, page list), `doc/game/overview.md` (commands not pixels, the ~2.5 KB/frame budget at 60 fps, window vs full screen, slots and LOST, the loop), `doc/game/game-h.md` (the `game.h` reference, every function with errors and limits); `doc/README.md`: the fourth part in the intro and the tree; `doc/developer/README.md` points to it. Follow `.claude/DOCUMENTATION.md`. A screenshot of gamedemo if the WM is running (`kernel/tools/screenshot.py`).
7. `.claude/modules/apps/game.md`: the Code map (file -> one line); `design.md`'s module row already exists.
8. TASKS.md: 9.17a done; delete this plan in the same commit.

## Tests

- Host: 60 fps step is 16666 µs; 3 steps' time → 3 updates; 10 steps' time → 4 updates (rest dropped); no time → no draw; fps 0 or 61 ignored. Key: DOWN sets, UP clears, focus loss emits UPs for held keys only; a mouse event's coordinates pass through; a modifier byte maps. Buffer: `game_rect` bytes equal `fc_rect`'s; a frame past WM_BATCH_MAX flushes in two batches; `game_image_ex` with sw 0 sends no sub-region bit. Images: a bad magic is EINVAL with nothing allocated; LOST re-uploads every live image into its slot and not freed ones; `game_image` writes the handle's slot, not the handle; `game_image_size` reads the header.
- Board: `game.t` (step 4); `gamedemo` by hand (smoothness, fps shown, flicker as expected without a back buffer).

## Open

- The fps a window reaches (WM copy + link): measured by gametest's log and `gamedemo`; recorded in the module file's Open.
