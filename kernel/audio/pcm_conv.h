// PCM format conversion: any rate 8000..48000 Hz, 8-bit unsigned or 16-bit
// signed little-endian, mono or stereo, to 44.1 kHz stereo 16-bit. Pure C with
// no FreeRTOS or ESP-IDF headers, so it is tested on the host
// (audio/test/test_pcm.c). The stream slots and the mixer source are in pcm.c.
// Behavior: DECISIONS "PCM streams as built (11.3c)" in .claude/modules/kernel/audio.md.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PCM_RATE_MIN 8000
#define PCM_RATE_MAX 48000

typedef struct {
    uint32_t step_q16;    // input frames per output frame, Q16 (rate * 65536 / 44100)
    uint32_t phase_q16;   // position of the next output frame between prev and the next input frame
    int16_t  prev[2];     // the last input frame converted (L,R); silence at the start
    int      bits, channels;
    uint8_t  part[4];     // a partial input frame carried to the next call
    int      part_len;
} pcm_conv_t;

// false for a rate outside 8000..48000, bits not 8 or 16, channels not 1 or 2.
bool pcm_conv_init(pcm_conv_t *c, uint32_t rate, int bits, int channels);

// Converts input bytes into at most out_max output frames (L,R int16).
// Returns the output frames made; *used = the input bytes consumed: whole
// input frames, plus a trailing partial frame, which is carried. Stops before
// an input frame whose output would not fit; *used then points at it.
size_t pcm_conv_run(pcm_conv_t *c, const uint8_t *in, size_t len, size_t *used,
                    int16_t *out, size_t out_max);
