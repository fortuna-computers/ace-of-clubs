// The synthesizer's core: 16 channels, oscillators, envelopes, allocation by
// priority. Pure C with no FreeRTOS or ESP-IDF headers, so it is tested on the
// host (audio/test/test_synth.c). Locking and the mixer registration are in
// synth.c. Behavior: DECISIONS "Synthesizer as built (11.3b)" in
// .claude/modules/kernel/audio.md. Calls return a value >= 0 or -errno.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "synth_adsr.h"

#define SYNTH_CHANNELS    16
#define SYNTH_RATE        44100
#define SYNTH_AMP         8000    // level 100, before the master volume
#define SYNTH_FADE        44      // frames (~1 ms) a stolen channel fades its old voice
#define SYNTH_HZ_MIN      20
#define SYNTH_HZ_MAX      20000
#define SYNTH_TIME_MAX    10000   // ms, each of attack, decay, release
#define SYNTH_GEN_MAX     0x7FFFFFF

enum { SYNTH_SQUARE, SYNTH_SINE, SYNTH_TRIANGLE, SYNTH_NOISE };
enum { SYNTH_LOW, SYNTH_HIGH };
enum { SYNTH_FREE, SYNTH_ATTACK, SYNTH_DECAY, SYNTH_SUSTAIN, SYNTH_RELEASE };

typedef struct {
    uint8_t  stage;          // SYNTH_FREE .. SYNTH_RELEASE
    uint8_t  wave, prio;
    int      owner;          // kept after the note ends
    uint32_t gen;            // 1..SYNTH_GEN_MAX, bumped each time the channel is taken
    uint32_t start;          // order of taking, for "oldest"
    uint32_t phase, inc;
    uint16_t lfsr;
    int16_t  noise;          // held noise sample
    int32_t  amp, amp_target;   // Q8 of the output amplitude (level 100 = SYNTH_AMP << 8)
    int32_t  env;            // Q16, 0..65536
    int32_t  step;           // envelope step of the current stage, per frame
    int32_t  sustain;        // Q16
    uint32_t decay_n, release_n;   // frames
    int32_t  last_out;       // last sample produced, for a steal's fade
    int32_t  fade_from;
    int      fade_left;
} synth_chan_t;

typedef struct {
    synth_chan_t ch[SYNTH_CHANNELS];
    uint32_t counter;        // next start number
} synth_core_t;

void synth_core_init(synth_core_t *c);

// Table of the sine; call once before the first fill.
void synth_core_init_table(void);

int synth_core_play(synth_core_t *c, int owner, int prio, int wave, const synth_adsr_t *env,
                    uint32_t hz, int level);
int synth_core_set(synth_core_t *c, int owner, int handle, uint32_t hz, int level);
int synth_core_release(synth_core_t *c, int owner, int handle);
void synth_core_release_owner(synth_core_t *c, int owner);
int synth_core_busy(const synth_core_t *c);

// Add nframes of interleaved L,R samples into acc. False when no channel was in
// use at the start (nothing added).
bool synth_core_fill(synth_core_t *c, int32_t *acc, size_t nframes);
