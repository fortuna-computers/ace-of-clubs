// The game library's internals, shared between its files (task 9.17a).
#pragma once

#include "game.h"
#include "game_backend.h"

// ---- game_clock.c: the fixed step and the fps count (pure) ----

#define GCLOCK_MAX_STEPS 4      // steps run at most per iteration; the rest is dropped

typedef struct {
    int64_t step_us;            // 1e6 / fps
    int64_t acc_us;             // time not yet run as steps
    int64_t last_us;            // when gclock_advance last ran
} gclock;

void gclock_init(gclock *c, int fps, int64_t now_us);   // the first step is due at once
void gclock_set_fps(gclock *c, int fps);
int gclock_advance(gclock *c, int64_t now_us);          // steps to run now, 0..GCLOCK_MAX_STEPS
int64_t gclock_wait_us(const gclock *c);                // until the next step is due (after advance)

typedef struct {
    int64_t sec_start_us;       // start of the second being counted
    int count;                  // frames in it so far
    int last;                   // frames in the last whole second
} gfps;

void gfps_init(gfps *f, int64_t now_us);
void gfps_frame(gfps *f, int64_t now_us);
int gfps_get(gfps *f, int64_t now_us);

// Frame pacing on the card's "frame shown" events (full screen; 9.17f2 reuses
// it for windows): at most GPACE_MAX_IN_FLIGHT frames sent and not yet shown.
// A frame whose event doesn't come within GPACE_TIMEOUT_US (minimized, LOST)
// is given up, so the loop never stalls. Pure.
#define GPACE_MAX_IN_FLIGHT 1
#define GPACE_TIMEOUT_US 100000

typedef struct {
    int in_flight;
    int64_t sent_us;            // when the last frame was sent
    unsigned misses;            // frames given up on, in all
    unsigned late;              // "frame shown" events with nothing in flight (after a give-up)
} gpace;

void gpace_init(gpace *p);
bool gpace_ready(gpace *p, int64_t now_us);         // may a frame be sent now?
void gpace_sent(gpace *p, int64_t now_us);
void gpace_shown(gpace *p);                         // a "frame shown" arrived
void gpace_reset(gpace *p);                         // nothing in flight (LOST)
int64_t gpace_wait_us(const gpace *p, int64_t now_us);   // until a frame is given up; -1 if none in flight

// ---- game_input.c: wm/card events to game_event, key state ----

typedef void (*gin_emit)(const game_event *ev, void *ctx);

void gin_reset(void);                                   // no key held
// Translate one WM event into zero or more game events (a focus loss also
// releases every held key). LOST is game_main.c's, not handled here.
void gin_translate(const wm_event *ev, gin_emit emit, void *ctx);
// Every held key released: one KEY_UP each.
void gin_release_all(gin_emit emit, void *ctx);
bool gin_key_down(uint8_t key);
// Ctrl+Alt+Backspace pressed: full screen's escape hatch (not delivered as an event).
bool gin_is_escape(const wm_event *ev);
// Ctrl+Enter pressed (and no other modifier): the window / full screen switch (9.17e2).
bool gin_is_toggle(const wm_event *ev);
bool gin_is_enter_up(const wm_event *ev);   // Enter released (whatever the modifiers)

// ---- game_draw.c: the frame's command buffer ----

int gdraw_flush(void);                                  // send what is queued (0 when empty)
void gdraw_reset(void);                                 // drop what is queued, free the buffer

// ---- game_image.c: handles, slots and the PSRAM copies ----

int gimg_slot(int img);                                 // the card slot behind a handle, or -1
int gimg_reupload(void);                                // after LOST: every live image again
void gimg_free_all(void);                               // game_close
// Window <-> full screen (9.17e2): the card backend is selected / the window
// backend is selected. Handles stay; slots change (the WM's slots are kept
// while full screen, the card's are dropped at each leave). 0, or -1 when a
// card slot or an upload failed (logged; the rest was done).
int gimg_to_card(bool keep_other);
int gimg_to_window(void);

// ---- game_audio.c, game_sfx.c: the audio thread and the synth effects (9.17h1) ----

void gaudio_open(void);                 // game_open: starts the thread (when the backend runs one)
void gaudio_close(void);                // game_close: joins it, releases every sound
void gaudio_lock(void);
void gaudio_unlock(void);
bool gaudio_is_open(void);
void gaudio_step(int64_t now_us);       // the thread's body, with the lock held; the host tests call it
void gsfx_reset(void);
void gsfx_step(int64_t now_us);         // slides and ends, lock held
void gsfx_release_all(void);            // lock held
void gmusic_reset(void);                // game_open (game_music.c, 9.17h2)
void gmusic_step(int64_t now_us);       // the tune's notes, lock held
void gmusic_pause(bool on);             // lock held
void gmusic_release_all(void);          // stops the music, lock held
void gmusic_decode(void);               // the thread, lock NOT held: reads the music file's next block (9.17h4)
void gmusic_mix(int32_t *acc, int nframes);   // lock held: adds the music file's block to the mix

// ---- game_sound.c, game_mix.c: loaded sounds and the PCM stream (9.17h3) ----

#define GSOUND_BLOCK 256                // frames mixed per stream write
void gsound_reset(void);                // game_open
void gsound_release_all(void);          // game_close: frees every sound, closes the stream
bool gsound_streaming(void);            // the stream is open (lock held)
int gsound_open_stream(void);           // opens the PCM stream if closed: 0, or -1 and errno (takes the lock)
void gsound_pause(bool on);             // lock held
void gsound_mix(int16_t *out);          // GSOUND_BLOCK stereo frames of the voices (silence when paused), lock held
void gaudio_cycle(void);                // one turn of the thread's loop (the host tests call it)
