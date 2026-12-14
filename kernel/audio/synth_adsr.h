// The envelope type shared by the public audio.h and the synthesizer core
// (synth_core.h). Pure C, so host tests can include it.
#pragma once

#include <stdint.h>

// Attack, decay and release in milliseconds (0..10000, 0 = jump); sustain is
// the level held after the decay, 0..100 % of the note's level. Same layout as
// the program-side ace_adsr_t.
typedef struct {
    uint16_t attack_ms, decay_ms, release_ms;
    uint8_t  sustain;
} synth_adsr_t;
