// The game library (task 9.17): a thin layer over the graphics card's
// protocol for games. A game gets a 320x240 area (a window, through the
// window manager), draws with calls that map one-to-one to card commands,
// keeps images in card slots, reads keys and the mouse, and runs a
// fixed-step loop (60 fps by default). doc/game/ is the full description;
// doc/game/game-h.md documents every call.
//
// Static, compiled into each program (ACE_GAME in the SDK's ace.mk /
// ace-program.cmake). One game per process; not thread-safe. Calls that can
// fail return -1 and set errno; the library also logs what failed to stderr
// ("game: ...").
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <ace/audio.h>

#define GAME_W 320
#define GAME_H 240

// Open the game: connects to the WM and creates a fixed 320x240 window titled
// title (auto-placed, mouse motion on, background 0). With GAME_FULLSCREEN
// the game runs full screen instead: the card at 320x240, double-buffered,
// borrowed from the WM (or opened directly when no WM runs). 0, or -1 and
// errno (the WM's: ENOENT no WM (windowed only); EISCONN already open;
// full screen: ENODEV no card, or too old for frame events; ENOMEM the card
// has no memory for 320x240 double-buffered; EPERM/EBUSY from the WM's
// lending).
#define GAME_FULLSCREEN 1
int game_open(const char *title, unsigned flags);
bool game_is_fullscreen(void);  // running full screen now
// Switch between the window and full screen while running (also from a
// callback; the frame being built is dropped). Images and handles survive;
// the game gets the held keys' KEY_UPs and an EXPOSE of the whole area. 0
// (also when already in that state), or -1 and errno: ENOENT leaving with no
// WM to go back to; EPERM the window doesn't have the focus; EBUSY another
// program holds the card; ENOMEM the card refused 320x240 double. On failure
// nothing changed.
int game_fullscreen(bool on);
// Ctrl+Enter switches (default on). Off: it reaches the game as a normal key.
void game_set_toggle(bool on);
void game_close(void);          // frees slots, destroys the window (or gives the card back), disconnects

typedef enum { GAME_EV_KEY_DOWN = 1, GAME_EV_KEY_UP, GAME_EV_MOUSE_DOWN,
               GAME_EV_MOUSE_UP, GAME_EV_MOUSE_MOVE, GAME_EV_WHEEL,
               GAME_EV_EXPOSE, GAME_EV_FOCUS, GAME_EV_QUIT } game_event_type;

#define GAME_MOD_SHIFT 1        // game_event.mods: the card's modifier bits
#define GAME_MOD_CTRL 2
#define GAME_MOD_ALT 4
#define GAME_MOD_SUPER 8

typedef struct {
    game_event_type type;
    uint8_t key;        // HID code (GAME_KEY_*)
    char ch[5];         // the key's character, UTF-8, "" for none (KEY_DOWN/UP)
    uint8_t mods;       // GAME_MOD_*
    int x, y;           // mouse, in game coordinates; EXPOSE: the area's corner
    int w, h;           // EXPOSE: the area's size
    int button;         // 0 left, 1 right, 2 middle; WHEEL: +1 up, -1 down
    bool focus;         // FOCUS: got (true) or lost (false)
} game_event;

// USB HID key codes of the keys games use most (game_event.key,
// game_key_down). Letters: GAME_KEY_A + n; digits 1-9: GAME_KEY_1 + n - 1.
#define GAME_KEY_A 0x04
#define GAME_KEY_1 0x1E
#define GAME_KEY_0 0x27
#define GAME_KEY_ENTER 0x28
#define GAME_KEY_ESCAPE 0x29
#define GAME_KEY_BACKSPACE 0x2A
#define GAME_KEY_TAB 0x2B
#define GAME_KEY_SPACE 0x2C
#define GAME_KEY_F1 0x3A        // F1-F12: GAME_KEY_F1 + n - 1
#define GAME_KEY_RIGHT 0x4F
#define GAME_KEY_LEFT 0x50
#define GAME_KEY_DOWN 0x51
#define GAME_KEY_UP 0x52
#define GAME_KEY_LCTRL 0xE0
#define GAME_KEY_LSHIFT 0xE1
#define GAME_KEY_LALT 0xE2
#define GAME_KEY_RCTRL 0xE4
#define GAME_KEY_RSHIFT 0xE5
#define GAME_KEY_RALT 0xE6

typedef struct {
    void (*update)(void *user);                    // one fixed step (1/fps s)
    void (*draw)(void *user);                      // draw a frame; the library sends it after
    void (*event)(const game_event *ev, void *user); // NULL: QUIT ends the loop, the rest ignored
} game_callbacks;

// Run the loop until game_quit, or QUIT with no event callback: 0, or -1
// and errno (EPIPE: the WM is gone; EINVAL: not open or cb NULL).
int game_run(const game_callbacks *cb, void *user);
void game_quit(void);
void game_set_fps(int fps);     // 1-60, default 60; a value outside is ignored and logged
int game_fps(void);             // frames drawn in the last whole second
uint32_t game_ticks(void);      // ms since game_open (CLOCK_MONOTONIC)
bool game_key_down(uint8_t key); // held now
void game_pointer(bool show);    // full screen: the mouse pointer shown (default) or hidden; a window ignores it

// Drawing: queued into the frame, sent after draw() (or by game_flush).
// Colors 0-15. Nothing is clipped here: the card clips to the game's area.
#define GAME_TRANSPARENT 255
void game_clear(uint8_t color);
void game_pixel(int x, int y, uint8_t color);
void game_line(int x0, int y0, int x1, int y1, uint8_t color);
void game_rect(int x, int y, int w, int h, uint8_t color, bool filled);
void game_circle(int x, int y, int r, uint8_t color, bool filled);
void game_poly(const int *xy, int n, uint8_t color, bool filled); // n points, xy pairs
void game_text(int x, int y, int font, uint8_t fg, uint8_t bg, const char *s); // bg GAME_TRANSPARENT
void game_image(int x, int y, int img);
#define GAME_FLIP_H 1
#define GAME_FLIP_V 2
#define GAME_ROT_90 4
#define GAME_ROT_180 8
#define GAME_ROT_270 12
void game_image_ex(int x, int y, int img, int sx, int sy, int sw, int sh, unsigned flags); // sw or sh 0: whole image
int game_scroll(int dx, int dy, uint8_t color); // scrolls the area (see doc/game/game-h.md)
int game_flush(void);           // send what is queued now (0, or -1/errno)

// Images: FVB files (the card's format) in card slots; the library keeps a
// copy and uploads it again after LOST. The handle is the library's own
// number (from 1), not the card slot.
int game_image_load(const char *path);          // handle, or -1/errno (ENOENT, EINVAL bad FVB header, ENOSPC, ENOMEM)
int game_image_upload(const void *fvb, size_t n); // same, from memory (copied)
int game_image_size(int img, int *w, int *h);   // from the FVB header; -1/EBADF unknown handle
void game_image_free(int img);

// ---- Sound (doc/game/audio.md) ----
// Sound calls are safe from the game's callbacks; the library's audio thread
// (started by game_open) steps what needs time. Before game_open or after
// game_close they return -1/EBADF (void calls do nothing).
int  game_beep(void);                              // ace_beep: 0 or -1/errno

typedef struct {
    uint8_t  wave;        // ACE_SYNTH_SQUARE/SINE/TRIANGLE/NOISE
    uint8_t  level;       // 0-100
    uint16_t hz, hz_end;  // 20-20000; slide hz -> hz_end over ms (exponential); hz_end 0 = no slide
    uint16_t ms;          // length before release; 0 = held until game_sfx_stop (hz_end ignored)
    ace_adsr_t env;       // all zero = the synth's default (ace_synth_play with NULL)
} game_sfx;
// A synth effect (priority HIGH). A handle >= 0, or -1 and errno: EINVAL (a
// field out of range; logged "game: sfx: ..."), EBUSY (all 16 slots in use),
// ENODEV (no audio), EBADF (not open).
int  game_sfx_play(const game_sfx *s);
void game_sfx_set(int h, uint32_t hz, int level);  // a playing sfx: new pitch and level, ends its slide; stale handle ignored
void game_sfx_stop(int h);                         // release; stale handle ignored
void game_audio_pause(bool on);                    // on: every sfx released, the music's notes released and its clock frozen

// Music: an MML tune of up to 4 voices on the synth (dialect: doc/game/audio.md).
// Replaces any music. 0, or -1 and errno: EINVAL (bad text; logged "game: mml:
// voice V col C: ..."), ENOMEM, EBADF (not open).
int  game_music_mml(const char *mml, bool loop);
void game_music_stop(void);                        // releases the notes
void game_music_level(int level);                  // 0-100 (default 100), scales the tune's v for later notes; out of range clamped
bool game_music_playing(void);                     // false after a non-looping tune or file ends

// A WAV, MP3 or MOD file as the music, decoded a block at a time by the audio
// thread and mixed into the PCM stream with the sounds (an MP3 decodes on the
// thread's 32 KB stack). Replaces any music (tune or file). 0, or -1 and errno:
// ENOENT, EINVAL (not WAV/MP3/MOD, or a rate above 175 kHz), EBUSY (no PCM stream
// free), ENODEV (no audio), EBADF (not open). A read error later is logged
// ("game: music: PATH: ...") and stops the music.
int  game_music_file(const char *path, bool loop);

// Samples: a WAV, MP3 or MOD file decoded whole into memory (any rate, mono or
// stereo; at most 32 loaded at once, 8 playing at once). All sounds and the
// music files share one PCM stream, opened at the first load. An MP3 decodes
// on the caller's stack: the program needs a 32 KB one.
// A handle >= 0, or -1 and errno: ENOENT, EINVAL (not WAV/MP3/MOD), ENOMEM, ENOSPC
// (32 loaded), EBUSY (no PCM stream free; a MOD plays only one at a time), ENODEV (no audio), EBADF (not open).
int  game_sound_load(const char *path);
int  game_sound_load_mem(const void *buf, size_t n);   // the same from memory (not kept)
// Start the sound at level 0-100: 0, or -1 and errno (EBADF unknown handle or
// not open, EINVAL level). The oldest voice is stolen when 8 play.
int  game_sound_play(int snd, int level);
void game_sound_free(int snd);                          // stops its voices; unknown handle ignored
