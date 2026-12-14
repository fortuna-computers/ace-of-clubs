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

// ---- game_input.c: wm/card events to game_event, key state ----

typedef void (*gin_emit)(const game_event *ev, void *ctx);

void gin_reset(void);                                   // no key held
// Translate one WM event into zero or more game events (a focus loss also
// releases every held key). LOST is game_main.c's, not handled here.
void gin_translate(const wm_event *ev, gin_emit emit, void *ctx);
bool gin_key_down(uint8_t key);

// ---- game_draw.c: the frame's command buffer ----

int gdraw_flush(void);                                  // send what is queued (0 when empty)
void gdraw_reset(void);                                 // drop what is queued, free the buffer

// ---- game_image.c: handles, slots and the PSRAM copies ----

int gimg_slot(int img);                                 // the card slot behind a handle, or -1
int gimg_reupload(void);                                // after LOST: every live image again
void gimg_free_all(void);                               // game_close
