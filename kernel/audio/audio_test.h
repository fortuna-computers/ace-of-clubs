// The built-in test source (test_source.c): a tone for checking the mixer by ear.
#pragma once

#include "audio.h"

// The source's fill function; audio_init() registers it.
bool audio_test_fill(int32_t *acc, size_t nframes);

// Play a 440 Hz square wave (+-2000) for 1 s: arms it and wakes the mixer.
void audio_test_arm(void);
