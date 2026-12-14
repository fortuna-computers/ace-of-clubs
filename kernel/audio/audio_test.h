// The built-in test source (test_source.c): a tone for checking the mixer by ear.
#pragma once

#include "audio.h"

// The source's fill function; audio_init() registers it.
bool audio_test_fill(int32_t *acc, size_t nframes);

// Play a 440 Hz square wave (+-2000) for 1 s: arms it and wakes the mixer.
void audio_test_arm(void);

// The synthesizer (synth.c). synth_add_source() registers it (audio_init, before
// the task starts), synth_init() lets the calls through once the task exists.
esp_err_t synth_add_source(void);
void synth_init(void);

// Play a C major scale (8 notes, 250 ms apart, from an esp_timer, owner 0), for
// kshell `audio synthtest`. ESP_ERR_INVALID_STATE without the mixer.
esp_err_t synth_demo_start(void);
