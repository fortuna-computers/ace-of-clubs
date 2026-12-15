// The game library's mixer (task 9.17h3): pure, no threads, no kernel calls.
// A voice reads a 16-bit mono or stereo buffer at its own rate and adds it,
// resampled to 44.1 kHz stereo by linear interpolation, into a 32-bit
// accumulator; gmix_clip turns the accumulator into the stream's 16-bit
// frames. Music files (9.17h4) reuse gmix_voice over their decoded blocks.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define GMIX_RATE 44100

typedef struct {
    const int16_t *pcm;     // frames * channels samples; not owned
    uint32_t frames;
    int channels;           // 1 or 2
    uint64_t pos;           // 32.32 fixed point, in source frames
    uint64_t step;          // source frames per output frame, 32.32
    int level;              // 0-100
} gmix_voice;

void gmix_voice_start(gmix_voice *v, const int16_t *pcm, uint32_t frames, int channels,
                      uint32_t rate, int level);
// Adds nframes output frames (stereo pairs) into acc. False once the voice
// has played its last frame (the part of the block after it adds nothing).
bool gmix_voice_add(gmix_voice *v, int32_t *acc, int nframes);
// acc (nframes stereo pairs) to 16-bit frames, clamped.
void gmix_clip(int16_t *out, const int32_t *acc, int nframes);
