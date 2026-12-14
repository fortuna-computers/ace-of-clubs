// The mixer's arithmetic: summing the sources, the volume ramp and the
// limiter. Pure C with no FreeRTOS or ESP-IDF headers, so it is tested on the
// host (audio/test/test_mix.c). Policy (which task, which volume) is in mixer.c.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MIX_UNITY 65536u   // gain 1.0 in Q16

// What a source's fill function looks like (same as audio_fill_fn).
typedef bool (*mix_fill_fn)(int32_t *acc, size_t nframes);

typedef struct {
    uint32_t gain_q16;   // the volume gain the last block ended on
    uint32_t lim_q16;    // the limiter's gain the last block ended on
} mix_state_t;

// Volume 50, limiter at 1.0.
void mix_init(mix_state_t *s);

// Gain (Q16) of a volume 0..100: (v/100) squared.
uint32_t mix_volume_gain(int v);

// "0".."100" with an optional trailing newline; -1 for anything else.
int mix_parse_volume(const char *s);

// Zero acc (2 * nframes values), call every fill, and report whether any of
// them is still active. Every fill is called, also after one said true.
bool mix_sources(const mix_fill_fn *fills, size_t nfills, int32_t *acc, size_t nframes);

// Turn nframes of summed samples (interleaved L,R) into 16-bit output: ramp the
// volume from the last block's gain to target_gain_q16, then limit the peak
// and clamp to +-32767. acc is used as scratch. Returns true if the limiter
// held the gain below 1.0 during this block.
bool mix_block(mix_state_t *s, int32_t *acc, int16_t *out, size_t nframes,
               uint32_t target_gain_q16);
