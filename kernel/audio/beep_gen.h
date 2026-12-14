// The beep's sample generator: pure C with no FreeRTOS or ESP-IDF headers, so
// it is tested on the host (audio/test/test_beep.c). Policy (the request flag,
// the pin) is in beep.c.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BEEP_HZ     880
#define BEEP_FRAMES 4410   // 100 ms at 44.1 kHz
#define BEEP_FADE   220    // 5 ms linear fade in and out
#define BEEP_AMP    8000

typedef struct {
    uint32_t pos;     // frames played; BEEP_FRAMES means silent
    uint32_t phase;   // 32-bit phase accumulator, kept across restarts
} beep_gen_t;

// Build the sine table; call once before beep_gen_fill.
void beep_gen_init_table(void);

// Silent generator (pos = BEEP_FRAMES, phase 0).
void beep_gen_init(beep_gen_t *g);

// Start (or start over) the beep: pos = 0, the fade-in begins.
void beep_gen_start(beep_gen_t *g);

// Add up to nframes of interleaved L,R samples to acc. Returns false when the
// generator was silent (nothing added); the block that ends the beep returns
// true, the next one false.
bool beep_gen_fill(beep_gen_t *g, int32_t *acc, size_t nframes);
