# game.h

The game library: a 320x240 game in a window, drawing calls that map one to
one to the graphics card's commands, images in card slots, keyboard and
mouse input, and a fixed-step loop. Used by each game as
`ACE_USES = game` (CMake `USES game`; or linked in with `$(ACE_GAME_ONLY)` and
`ACE_USES = wm`, or `$(ACE_GAME)`, all static; see the [overview](README.md)); the window manager must be running. See the
[overview](game-overview.md) for how it works.

There is **one game per process** and the library is not thread-safe (except the sound calls: see [Sound](audio.md)).
Functions that can fail return -1 and set `errno`; the library also writes
what failed to stderr, starting with `game:` (for example `game: image
/sd/x.fvb: not an FVB file`).

## Functions

- Opening: `game_open`, `game_close`
- The loop: `game_run`, `game_quit`, `game_set_fps`, `game_fps`,
  `game_ticks`
- Input: the `game_event` events, `game_key_down`
- Drawing: `game_clear`, `game_pixel`, `game_line`, `game_rect`,
  `game_circle`, `game_poly`, `game_text`, `game_image`, `game_image_ex`,
  `game_scroll`, `game_flush`
- Images: `game_image_load`, `game_image_upload`, `game_image_size`,
  `game_image_free`
- Sound: `game_beep`, `game_sfx_play`, `game_sfx_set`, `game_sfx_stop`,
  `game_audio_pause`, `game_music_mml`, `game_music_file`, `game_music_stop`, `game_music_level`,
  `game_music_playing`, `game_sound_load`, `game_sound_load_mem`,
  `game_sound_play`, `game_sound_free` (see [Sound](audio.md))

## Opening

### Synopsis

```c fragment
#define GAME_W 320
#define GAME_H 240

#define GAME_FULLSCREEN 1

int game_open(const char *title, unsigned flags);
bool game_is_fullscreen(void);
int game_fullscreen(bool on);
void game_set_toggle(bool on);
void game_close(void);
```

### Description

`game_open` connects to the window manager and opens the game's window: a
320x240 client part that can't be resized or maximized, titled `title`,
placed by the window manager, black (color 0) until drawn. `flags` is 0 or
`GAME_FULLSCREEN`.

With `GAME_FULLSCREEN` the game runs full screen: the card at 320x240, double
buffered, driven by the game itself (see [Full screen](game-overview.md#full-screen)).
With a window manager running, the game still opens its window, asks the
window manager to lend it the card, and the desktop freezes until the game
closes; with none running, the game opens the card directly.

`game_is_fullscreen` is true while the game runs full screen.

`game_fullscreen(on)` switches between the window and full screen while the
game runs, also from a callback. It returns when the switch is done. Images
and their handles survive; the frame being built is dropped, held keys get a
`GAME_EV_KEY_UP` and the game gets a `GAME_EV_EXPOSE` of the whole area, so
it redraws (see [Switching](game-overview.md#switching-between-window-and-full-screen)).
Asking for the state the game is in does nothing and returns 0. Failing
changes nothing and returns -1 with `errno`: `ENOENT` (leaving full screen
with no window manager to go back to: the game opened without one, or it is
gone), `EPERM` (the window doesn't have the focus), `EBUSY` (another program
holds the card), `ENOMEM` (the card refused 320x240 double buffered: the game
stays in its window).

**Ctrl+Enter** calls `game_fullscreen` for the player, and the game never
sees that key (nor its release). `game_set_toggle(false)` turns it off: the
key then reaches the game like any other. The default is on. A failed switch
is logged on stderr (`game: Ctrl+Enter: no window manager to go back to`).

While a game runs full screen, **Ctrl+Alt+Backspace** is the way out: the
library logs `game: Ctrl+Alt+Backspace: leaving` on stderr, calls
`game_close` (the card goes back to the window manager) and exits the program
with status 1. The game never sees that key.

`game_close` frees the game's images and their card slots, gives the card
back (full screen), destroys the window and disconnects. A game may open
again after it.

### Return value

`game_open`: 0, or -1 and `errno`: `EISCONN` (already open), or the window
manager's errors (`ENOENT`: it is not running, windowed only; `ENOSPC`: the
card has no free window; see [wm_client.h](../developer/gui/wm-client.md)).
`EINVAL`: an unknown flag. Full screen also fails with `ENODEV` (no card, or
a card whose protocol is older than 5, which has no frame events), `ENOMEM`
(the card has no memory for 320x240 double buffered) and the window
manager's `EPERM` or `EBUSY` (the window doesn't have the focus, or the card
is lent already).

## The loop

### Synopsis

```c fragment
typedef struct {
    void (*update)(void *user);
    void (*draw)(void *user);
    void (*event)(const game_event *ev, void *user);
} game_callbacks;

int game_run(const game_callbacks *cb, void *user);
void game_quit(void);
void game_set_fps(int fps);
int game_fps(void);
uint32_t game_ticks(void);
```

### Description

`game_run` runs the game until `game_quit` is called. Each turn of the loop
it delivers the events that came (`event`), runs the steps that are due
(`update`, once per 1/fps of a second), and, if at least one step ran, calls
`draw` and sends what it drew as one batch. Then it waits until the next
step is due. When it falls behind it runs at most 4 steps in a row and
drops the rest of the late time. Any callback may be NULL; with no `event`
callback, `GAME_EV_QUIT` (the close box) ends the loop and the other events
are ignored. `user` is passed to every callback.

`game_quit` makes `game_run` return after the current callback. `game_set_fps`
sets the steps per second, 1 to 60 (60 by default); another value is
ignored and logged. `game_fps` is the frames drawn in the last whole
second. `game_ticks` is the milliseconds since `game_open`, from the
monotonic clock.

Full screen, with the environment variable `GAME_STATS` set (any value, e.g.
`GAME_STATS=1` in sh), the library prints its frame statistics on stderr: when
`game_run` returns, the frames it gave up waiting for (100 ms with no "frame
shown" from the card) and the late events; at `game_close`, the swaps sent,
the "frame shown" events received, the swaps that got none, the card's
VSyncs between events (1 is 60 fps) and the time from a swap to its event.

### Return value

`game_run`: 0 after `game_quit`, or -1 and `errno`: `EPIPE` (the window
manager is gone), `EINVAL` (the game is not open, or `cb` is NULL), or a
drawing error.

### Example

A square that moves with the arrow keys; Esc or the close box quits.

```c
#include <game.h>

static int x = 150, y = 110;

static void update(void *user)
{
    (void)user;
    if (game_key_down(GAME_KEY_LEFT))  x -= 2;
    if (game_key_down(GAME_KEY_RIGHT)) x += 2;
    if (game_key_down(GAME_KEY_UP))    y -= 2;
    if (game_key_down(GAME_KEY_DOWN))  y += 2;
}

static void draw(void *user)
{
    (void)user;
    game_clear(1);
    game_rect(x, y, 20, 20, 14, true);
    game_text(4, 4, 0, 15, GAME_TRANSPARENT, "arrows move, Esc quits");
}

static void event(const game_event *ev, void *user)
{
    (void)user;
    if (ev->type == GAME_EV_QUIT
        || (ev->type == GAME_EV_KEY_DOWN && ev->key == GAME_KEY_ESCAPE))
        game_quit();
}

int main(void)
{
    if (game_open("square", 0) < 0)
        return 1;
    game_callbacks cb = { update, draw, event };
    int r = game_run(&cb, NULL);
    game_close();
    return r < 0 ? 1 : 0;
}
```

## Input

### Synopsis

```c fragment
typedef enum {
    GAME_EV_KEY_DOWN = 1, GAME_EV_KEY_UP, GAME_EV_MOUSE_DOWN,
    GAME_EV_MOUSE_UP, GAME_EV_MOUSE_MOVE, GAME_EV_WHEEL,
    GAME_EV_EXPOSE, GAME_EV_FOCUS, GAME_EV_QUIT
} game_event_type;

typedef struct {
    game_event_type type;
    uint8_t key;     // HID code (GAME_KEY_*)
    char ch[5];      // the key's character, UTF-8; "" for none
    uint8_t mods;    // GAME_MOD_SHIFT 1, CTRL 2, ALT 4, SUPER 8
    int x, y;        // mouse; EXPOSE: the area's corner
    int w, h;        // EXPOSE: the area's size
    int button;      // 0 left, 1 right, 2 middle; WHEEL: +1 up, -1 down
    bool focus;      // FOCUS: got (true) or lost (false)
} game_event;

bool game_key_down(uint8_t key);
void game_pointer(bool show);
```

### Description

The events `game_run` passes to the `event` callback:

| Event | When | Fields |
|---|---|---|
| `KEY_DOWN`, `KEY_UP` | a key pressed, released | `key`, `ch`, `mods` |
| `MOUSE_DOWN`, `MOUSE_UP` | a button | `button`, `x`, `y`, `mods` |
| `MOUSE_MOVE` | the pointer moved | `x`, `y`, `mods` |
| `WHEEL` | one notch | `button`, `x`, `y` |
| `EXPOSE` | an area to redraw | `x`, `y`, `w`, `h` |
| `FOCUS` | keyboard got or lost | `focus` |
| `QUIT` | the close box | |

Keys are USB HID codes; `<game.h>` names the common ones (`GAME_KEY_A` and
on for letters, `GAME_KEY_1` for digits, `GAME_KEY_SPACE`,
`GAME_KEY_ENTER`, `GAME_KEY_ESCAPE`, the arrows `GAME_KEY_LEFT` and so on,
`GAME_KEY_F1`). There is no key repeat. Mouse coordinates are in the
game's 320x240 area.

`game_key_down` tells whether a key is held now. When the window loses the
keyboard, every held key gets a `KEY_UP` event first, then `FOCUS`.

In full screen the mouse pointer is hidden by default; `game_pointer(true)`
shows it (a game played with the mouse), `game_pointer(false)` hides it again.
Mouse events still come while it is hidden. The choice is kept
across switches between a window and full screen and may be made before
`game_open`; in a window the pointer is the window manager's and stays shown.
`game_close` shows it again and restores the default (hidden), and so do the window
manager and the system when they take the card back from a game that ended
without closing.

After the card lost its images (kshell, for example) the library uploads
them again and sends one `EXPOSE` of the whole area.

## Drawing

### Synopsis

```c fragment
void game_clear(uint8_t color);
void game_pixel(int x, int y, uint8_t color);
void game_line(int x0, int y0, int x1, int y1, uint8_t color);
void game_rect(int x, int y, int w, int h, uint8_t color, bool filled);
void game_circle(int x, int y, int r, uint8_t color, bool filled);
void game_poly(const int *xy, int n, uint8_t color, bool filled);
void game_text(int x, int y, int font, uint8_t fg, uint8_t bg,
               const char *s);
void game_image(int x, int y, int img);
void game_image_ex(int x, int y, int img, int sx, int sy, int sw, int sh,
                   unsigned flags);
int game_scroll(int dx, int dy, uint8_t color);
int game_flush(void);
```

### Description

Each call adds one card command to the frame; `game_run` sends the frame
after `draw`. Drawing outside `draw` is allowed: it goes with the next
frame, or now with `game_flush`. Colors are 0-15. Coordinates are 16-bit
and the card clips to the game's area, so shapes may run off the edges.

- `game_clear`: the whole area in `color`.
- `game_line`: both ends drawn.
- `game_rect`: `(x, y)` is the top-left corner; nothing for a zero or
  negative size.
- `game_circle`: center and radius; radius 0 is one pixel.
- `game_poly`: `n` points as `x, y` pairs in `xy`; open lines, or a filled
  polygon (closed by itself; the card draws nothing past 256 points).
- `game_text`: one line of UTF-8 in font slot `font` (the card's built-in
  fonts 0-4: 0 is 7x14, 4 is 6x9); `bg` `GAME_TRANSPARENT` (255) leaves
  the background alone.
- `game_image`: image `img` with its top-left corner at `(x, y)`, skipping
  its transparent color. An unknown handle draws nothing (logged).
- `game_image_ex`: the part `sx, sy, sw, sh` of the image (the whole image
  when `sw` or `sh` is 0), flipped (`GAME_FLIP_H`, `GAME_FLIP_V`) and then
  turned clockwise (`GAME_ROT_90`, `GAME_ROT_180`, `GAME_ROT_270`).
- `game_scroll`: moves the area's contents by `(dx, dy)` (positive `dx`
  moves them left, positive `dy` up); the part that comes into view is
  filled with `color`. A vertical scroll is the fastest; an odd `dx` the
  slowest. In a window the card scrolls the hidden buffer, so the result
  shows with the frame's swap.

A frame larger than 256 KB is sent in pieces; the window manager makes
the game wait while it is behind.

### Return value

`game_scroll`: 0 (-1 and `errno` `ENOMEM` or `EMSGSIZE` as `game_flush`'s
errors, when the queued frame can't be sent). `game_flush`: 0, or -1
and `errno` (`EPIPE`: the window manager is gone); the queued commands are
dropped either way.

## Images

### Synopsis

```c fragment
int game_image_load(const char *path);
int game_image_upload(const void *fvb, size_t n);
int game_image_size(int img, int *w, int *h);
void game_image_free(int img);
```

### Description

`game_image_load` reads an FVB file (the graphics card's 16-color image
format, uncompressed or RLE) and uploads it to a card slot;
`game_image_upload` does the same with `n` bytes of an FVB file in memory
(copied). Both return a handle, a number from 1 chosen by the library (not
the card slot). The library keeps a copy of each file, to upload it again
when the card loses its slots.

`game_image_size` gives the image's width and height (either pointer may be
NULL). `game_image_free` frees the image, its slot and its copy; an unknown
handle is ignored. `game_close` frees every image.

### Return value

`game_image_load`, `game_image_upload`: the handle, or -1 and `errno`:
`ENOENT` (no such file), `EINVAL` (not an FVB file: bad magic, version,
size or format), `ENOSPC` (no free card slot), `ENOMEM` (no memory, here or
on the card). `game_image_size`: 0, or -1 and `errno` `EBADF` (unknown
handle).
